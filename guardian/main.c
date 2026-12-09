/**
 * guardian/main.c
 *
 * Guardian, lanza el AEB detecta su muerte y lo reinicia y mide la recuperación.
 */

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ipc.h"
#include "log.h"
#include "names.h"
#include "protocol.h"
#include "timing.h"

#define GUARDIAN_PRIORITY 55
#define DEFAULT_AEB_PATH "/tmp/aeb"
#define PULSE_CHILD_DIED (_PULSE_CODE_MINAVAIL + 1)
#define READY_TIMEOUT_US 2000000ULL
#define FAST_DEATH_US 200000ULL
#define MAX_FAST_DEATHS 5

extern char **environ;

static const char *g_aeb_path = DEFAULT_AEB_PATH;
static int g_self_coid = -1;

/* Hilo que espera la muerte del hijo y avisa al hilo principal con un pulso. */
static void *watcher_thread(void *arg)
{
    pid_t pid = (pid_t)(intptr_t)arg;
    int status = 0;

    while (waitpid(pid, &status, 0) == -1 && errno == EINTR)
    {
    }
    MsgSendPulse(g_self_coid, SIGEV_PULSE_PRIO_INHERIT, PULSE_CHILD_DIED, status);
    return NULL;
}

static pid_t start_aeb(void)
{
    char *argv[] = {(char *)g_aeb_path, NULL};
    pid_t pid;

    int rc = posix_spawn(&pid, g_aeb_path, NULL, NULL, argv, environ);
    if (rc != 0)
    {
        CB_LOGE("no se pudo lanzar %s: %s", g_aeb_path, strerror(rc));
        return -1;
    }

    pthread_attr_t attr;
    pthread_t th;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, watcher_thread, (void *)(intptr_t)pid) != 0)
    {
        CB_LOGE("no se pudo crear el hilo vigilante");
    }
    pthread_attr_destroy(&attr);
    return pid;
}

static int wait_aeb_ready(uint64_t timeout_us)
{
    uint64_t t0 = cb_cycles_now();

    while (cb_cycles_to_us(cb_cycles_now() - t0) < timeout_us)
    {
        int c = cb_client_open(CB_NAME_AEB);
        if (c != -1)
        {
            cb_client_close(c);
            return 0;
        }
        usleep(500);
    }
    return -1;
}

static void describe_exit(int status, char *out, size_t n)
{
    if (WIFSIGNALED(status))
    {
        snprintf(out, n, "senal %d", WTERMSIG(status));
    }
    else if (WIFEXITED(status))
    {
        snprintf(out, n, "codigo de salida %d", WEXITSTATUS(status));
    }
    else
    {
        snprintf(out, n, "estado 0x%x", status);
    }
}

static void set_realtime_priority(void)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = GUARDIAN_PRIORITY;
    if (sched_setscheduler(0, SCHED_FIFO, &sp) == -1)
    {
        CB_LOGW("no se pudo fijar SCHED_FIFO prioridad %d: %s",
                GUARDIAN_PRIORITY, strerror(errno));
    }
}

/* Informa un evento a la telemetria. Si no esta disponible, se ignora. */
static void telem_event(uint32_t kind, int32_t value)
{
    int c = cb_client_open(CB_NAME_TELEMETRY);
    if (c == -1)
    {
        return;
    }
    cb_telem_event_t e;
    memset(&e, 0, sizeof e);
    e.hdr.type = CB_MSG_TELEM_EVENT;
    e.kind = kind;
    e.value = value;

    cb_reply_t r;
    cb_client_send(c, &e, sizeof e, &r, sizeof r);
    cb_client_close(c);
}

int main(int argc, char **argv)
{
    cb_log_init("guardian", CB_LOG_INFO);
    if (argc > 1)
    {
        g_aeb_path = argv[1];
    }
    set_realtime_priority();

    int probe = cb_client_open(CB_NAME_AEB);
    if (probe != -1)
    {
        cb_client_close(probe);
        CB_LOGE("ya hay un AEB corriendo ('%s'). Cierralo antes: slay aeb",
                CB_NAME_AEB);
        return EXIT_FAILURE;
    }

    cb_server_t *srv = cb_server_create(CB_NAME_GUARDIAN);
    if (srv == NULL)
    {
        CB_LOGE("no se pudo registrar '%s': %s", CB_NAME_GUARDIAN, strerror(errno));
        return EXIT_FAILURE;
    }
    g_self_coid = cb_client_open(CB_NAME_GUARDIAN);
    if (g_self_coid == -1)
    {
        CB_LOGE("no se pudo conectar al propio canal: %s", strerror(errno));
        return EXIT_FAILURE;
    }

    if (start_aeb() == -1 || wait_aeb_ready(READY_TIMEOUT_US) != 0)
    {
        CB_LOGE("el AEB no arranco");
        return EXIT_FAILURE;
    }
    CB_LOGI("Guardian listo, vigilando %s", g_aeb_path);

    union
    {
        struct _pulse pulse;
        cb_heartbeat_msg_t hb;
    } buf;

    uint64_t spawn_cycles = cb_cycles_now();
    uint32_t restarts = 0;
    uint32_t fast_deaths = 0;

    for (;;)
    {

        if (start_aeb() == -1 || wait_aeb_ready(READY_TIMEOUT_US) != 0)
        {
            CB_LOGE("el AEB no arranco");
            return EXIT_FAILURE;
        }
        CB_LOGI("Guardian listo, vigilando %s", g_aeb_path);

        cb_rx_t rx;

        if (cb_server_receive(srv, &buf, sizeof buf, &rx) == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }
            CB_LOGE("receive fallo: %s", strerror(errno));
            break;
        }

        if (rx.kind == CB_RX_MSG)
        {
            cb_reply_t r = {.result = -1};
            cb_server_reply(rx.rcvid, &r, sizeof r);
            continue;
        }
        if (rx.kind != CB_RX_PULSE || rx.pulse_code != PULSE_CHILD_DIED)
        {
            continue;
        }

        /* ---- el AEB murio ---- */
        uint64_t t_detect = cb_cycles_now();
        char cause[48];
        describe_exit(rx.pulse_value, cause, sizeof cause);
        CB_LOGW("AEB murio (%s) -> MODO SEGURO", cause);

        uint64_t uptime_us = cb_cycles_to_us(t_detect - spawn_cycles);
        if (uptime_us < FAST_DEATH_US)
        {
            if (++fast_deaths >= MAX_FAST_DEATHS)
            {
                CB_LOGE("el AEB falla al arrancar %u veces seguidas, me rindo",
                        fast_deaths);
                break;
            }
        }
        else
        {
            fast_deaths = 0;
        }

        if (start_aeb() == -1)
        {
            break;
        }
        spawn_cycles = cb_cycles_now();

        if (wait_aeb_ready(READY_TIMEOUT_US) == 0)
        {
            uint64_t rec_us = cb_cycles_to_us(cb_cycles_now() - t_detect);
            restarts++;
            CB_LOGI("AEB recuperado en %llu us (reinicio #%u)",
                    (unsigned long long)rec_us, restarts);

            /* Telemetria: despues de recuperar, nunca antes. */
            int sig = WIFSIGNALED(rx.pulse_value) ? WTERMSIG(rx.pulse_value) : 0;
            telem_event(CB_EV_AEB_DIED, sig);
            telem_event(CB_EV_AEB_RECOVERED, (int32_t)rec_us);
        }
        else
        {
            CB_LOGE("el AEB no volvio a registrarse");
        }
    }

    cb_server_destroy(srv);
    return EXIT_FAILURE;

    cb_server_destroy(srv);
    return EXIT_FAILURE;
}