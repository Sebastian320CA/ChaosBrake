/**
 * guardian/main.c
 *
 * Guardian: launches the AEB, is notified the instant it dies, restarts it
 * and measures the recovery time. Reports each event to telemetry.
 *
 * Usage: guardian [path-to-aeb]      (default /tmp/aeb)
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

#define GUARDIAN_PRIORITY  55                 /* above the AEB (50) */
#define DEFAULT_AEB_PATH   "/tmp/aeb"
#define PULSE_CHILD_DIED   (_PULSE_CODE_MINAVAIL + 1)
#define READY_TIMEOUT_US   2000000ULL         /* max wait for a restart     */
#define FAST_DEATH_US      200000ULL          /* death < 200 ms = start bug */
#define MAX_FAST_DEATHS    5

extern char **environ;

static const char *g_aeb_path  = DEFAULT_AEB_PATH;
static int         g_self_coid = -1;   /* connection to our own channel */

/* Waits for the child to die and notifies the main thread with a pulse. */
static void *watcher_thread(void *arg)
{
    pid_t pid = (pid_t)(intptr_t)arg;
    int status = 0;

    while (waitpid(pid, &status, 0) == -1 && errno == EINTR) {
        /* interrupted by a signal: retry */
    }
    MsgSendPulse(g_self_coid, SIGEV_PULSE_PRIO_INHERIT, PULSE_CHILD_DIED, status);
    return NULL;
}

static pid_t start_aeb(void)
{
    char *argv[] = { (char *)g_aeb_path, NULL };
    pid_t pid;

    int rc = posix_spawn(&pid, g_aeb_path, NULL, NULL, argv, environ);
    if (rc != 0) {
        CB_LOGE("could not spawn %s: %s", g_aeb_path, strerror(rc));
        return -1;
    }

    pthread_attr_t attr;
    pthread_t th;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, watcher_thread, (void *)(intptr_t)pid) != 0) {
        CB_LOGE("could not create the watcher thread");
    }
    pthread_attr_destroy(&attr);
    return pid;
}

/* Waits until the AEB registers its name again. */
static int wait_aeb_ready(uint64_t timeout_us)
{
    uint64_t t0 = cb_cycles_now();

    while (cb_cycles_to_us(cb_cycles_now() - t0) < timeout_us) {
        int c = cb_client_open(CB_NAME_AEB);
        if (c != -1) {
            cb_client_close(c);
            return 0;
        }
        usleep(500);
    }
    return -1;
}

static void describe_exit(int status, char *out, size_t n)
{
    if (WIFSIGNALED(status)) {
        snprintf(out, n, "signal %d", WTERMSIG(status));
    } else if (WIFEXITED(status)) {
        snprintf(out, n, "exit code %d", WEXITSTATUS(status));
    } else {
        snprintf(out, n, "status 0x%x", status);
    }
}

static void set_realtime_priority(void)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = GUARDIAN_PRIORITY;
    if (sched_setscheduler(0, SCHED_FIFO, &sp) == -1) {
        CB_LOGW("could not set SCHED_FIFO priority %d: %s",
                GUARDIAN_PRIORITY, strerror(errno));
    }
}

/* Reports an event to telemetry. Ignored if telemetry is not running. */
static void telem_event(uint32_t kind, int32_t value)
{
    int c = cb_client_open(CB_NAME_TELEMETRY);
    if (c == -1) {
        return;
    }
    cb_telem_event_t e;
    memset(&e, 0, sizeof e);
    e.hdr.type = CB_MSG_TELEM_EVENT;
    e.kind     = kind;
    e.value    = value;

    cb_reply_t r;
    cb_client_send(c, &e, sizeof e, &r, sizeof r);
    cb_client_close(c);
}

int main(int argc, char **argv)
{
    cb_log_init("guardian", CB_LOG_INFO);
    if (argc > 1) {
        g_aeb_path = argv[1];
    }
    set_realtime_priority();

    /* Do not start a second AEB if one is already running. */
    int probe = cb_client_open(CB_NAME_AEB);
    if (probe != -1) {
        cb_client_close(probe);
        CB_LOGE("an AEB is already running ('%s'); stop it first",
                CB_NAME_AEB);
        return EXIT_FAILURE;
    }

    cb_server_t *srv = cb_server_create(CB_NAME_GUARDIAN);
    if (srv == NULL) {
        CB_LOGE("could not register '%s': %s", CB_NAME_GUARDIAN, strerror(errno));
        return EXIT_FAILURE;
    }
    g_self_coid = cb_client_open(CB_NAME_GUARDIAN);
    if (g_self_coid == -1) {
        CB_LOGE("could not connect to own channel: %s", strerror(errno));
        return EXIT_FAILURE;
    }

    if (start_aeb() == -1 || wait_aeb_ready(READY_TIMEOUT_US) != 0) {
        CB_LOGE("the AEB did not start");
        return EXIT_FAILURE;
    }
    CB_LOGI("Guardian ready, supervising %s", g_aeb_path);

    union {
        struct _pulse        pulse;
        cb_heartbeat_msg_t   hb;
    } buf;

    uint64_t spawn_cycles = cb_cycles_now();
    uint32_t restarts = 0;
    uint32_t fast_deaths = 0;

    for (;;) {
        cb_rx_t rx;

        if (cb_server_receive(srv, &buf, sizeof buf, &rx) == -1) {
            if (errno == EINTR) {
                continue;
            }
            CB_LOGE("receive failed: %s", strerror(errno));
            break;
        }

        if (rx.kind == CB_RX_MSG) {            /* no messages are handled yet */
            cb_reply_t r = { .result = -1 };
            cb_server_reply(rx.rcvid, &r, sizeof r);
            continue;
        }
        if (rx.kind != CB_RX_PULSE || rx.pulse_code != PULSE_CHILD_DIED) {
            continue;
        }

        /* ---- the AEB died ---- */
        uint64_t t_detect = cb_cycles_now();
        char cause[48];
        describe_exit(rx.pulse_value, cause, sizeof cause);
        CB_LOGW("AEB died (%s) -> SAFE MODE", cause);

        uint64_t uptime_us = cb_cycles_to_us(t_detect - spawn_cycles);
        if (uptime_us < FAST_DEATH_US) {
            if (++fast_deaths >= MAX_FAST_DEATHS) {
                CB_LOGE("the AEB failed to start %u times in a row, giving up",
                        fast_deaths);
                break;
            }
        } else {
            fast_deaths = 0;
        }

        if (start_aeb() == -1) {
            break;
        }
        spawn_cycles = cb_cycles_now();

        if (wait_aeb_ready(READY_TIMEOUT_US) == 0) {
            uint64_t rec_us = cb_cycles_to_us(cb_cycles_now() - t_detect);
            restarts++;
            CB_LOGI("AEB recovered in %llu us (restart #%u)",
                    (unsigned long long)rec_us, restarts);

            /* Telemetry: after recovering, never before. */
            int sig = WIFSIGNALED(rx.pulse_value) ? WTERMSIG(rx.pulse_value) : 0;
            telem_event(CB_EV_AEB_DIED, sig);
            telem_event(CB_EV_AEB_RECOVERED, (int32_t)rec_us);
        } else {
            CB_LOGE("the AEB did not register again");
        }
    }

    cb_server_destroy(srv);
    return EXIT_FAILURE;
}
