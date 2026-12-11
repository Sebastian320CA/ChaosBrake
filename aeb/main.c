/**
 * aeb/main.c
 *
 * AEB process: receives sensor readings, decides, replies, and measures latency.
 * Runs at a fixed real-time priority. Nothing on the critical path does I/O.
 */
#include <errno.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>

#include "aeb_logic.h"
#include "ipc.h"
#include "log.h"
#include "names.h"
#include "protocol.h"
#include "timing.h"

#define AEB_PRIORITY   50      /* fixed real-time priority          */
#define STATS_EVERY_N  100u    /* print a latency summary every N   */

typedef struct {
    uint32_t count;
    uint32_t min_us;
    uint32_t max_us;
    uint64_t sum_us;
} lat_stats_t;

static void stats_add(lat_stats_t *s, uint32_t us)
{
    if (s->count == 0 || us < s->min_us) {
        s->min_us = us;
    }
    if (us > s->max_us) {
        s->max_us = us;
    }
    s->sum_us += us;
    s->count++;
}

static const char *state_name(cb_aeb_state_t s)
{
    switch (s) {
    case CB_AEB_CLEAR: return "CLEAR";
    case CB_AEB_WARN:  return "WARN";
    case CB_AEB_BRAKE: return "BRAKE";
    case CB_AEB_FAULT: return "FAULT";
    default:           return "?";
    }
}

static void set_realtime_priority(void)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = AEB_PRIORITY;

    if (sched_setscheduler(0, SCHED_FIFO, &sp) == -1) {
        CB_LOGW("could not set SCHED_FIFO priority %d: %s",
                AEB_PRIORITY, strerror(errno));
    }
}

int main(void)
{
    cb_log_init("aeb", CB_LOG_INFO);
    set_realtime_priority();

    cb_server_t *srv = cb_server_create(CB_NAME_AEB);
    if (srv == NULL) {
        CB_LOGE("could not register '%s': %s", CB_NAME_AEB, strerror(errno));
        return EXIT_FAILURE;
    }
    CB_LOGI("AEB ready as '%s' (%llu cycles/s)", CB_NAME_AEB,
            (unsigned long long)cb_cycles_per_sec());

    /* The buffer must hold a pulse (16 bytes) and a sensor message. */
    union {
        struct _pulse    pulse;
        cb_sensor_msg_t  sensor;
    } buf;

    lat_stats_t    stats = {0};
    cb_aeb_state_t last_state = CB_AEB_CLEAR;
    int            brake_latched = 0;   /* 1 = brake held until the car stops */

    for (;;) {
        cb_rx_t rx;

        if (cb_server_receive(srv, &buf, sizeof buf, &rx) == -1) {
            if (errno == EINTR) {
                continue;
            }
            CB_LOGE("receive failed: %s", strerror(errno));
            break;
        }
        if (rx.kind != CB_RX_MSG) {
            continue;
        }

        if (buf.sensor.hdr.type != CB_MSG_SENSOR) {
            cb_aeb_reply_t bad = { .result = -1 };
            cb_server_reply(rx.rcvid, &bad, sizeof bad);
            continue;
        }

        /* ---------- critical path: no I/O, no logging ---------- */
        const cb_sensor_msg_t *m = &buf.sensor;

        cb_aeb_decision_t d = cb_aeb_decide(m->speed_mmps, m->distance_mm,
                                            m->sensor_ok);

        /* Once braking is ordered, hold it until the vehicle stops. */
        if (d.state == CB_AEB_BRAKE) {
            brake_latched = 1;
        } else if (brake_latched) {
            if (m->speed_mmps <= 0) {
                brake_latched = 0;          /* stopped: release */
            } else {
                d.state = CB_AEB_BRAKE;     /* still moving: keep braking */
            }
        }

        uint64_t t_done = cb_cycles_now();
        uint64_t cycles = (t_done >= m->t_sent_cycles)
                        ? (t_done - m->t_sent_cycles) : 0;

        cb_aeb_reply_t reply = {
            .result     = 0,
            .state      = (uint32_t)d.state,
            .ttc_us     = d.ttc_us,
            .latency_us = (uint32_t)cb_cycles_to_us(cycles)
        };
        cb_server_reply(rx.rcvid, &reply, sizeof reply);
        /* ---------- end of critical path ---------- */

        stats_add(&stats, reply.latency_us);

        if (d.state != last_state) {
            if (d.ttc_us == CB_AEB_TTC_NONE) {
                CB_LOGW("state %s -> %s (TTC n/a)",
                        state_name(last_state), state_name(d.state));
            } else {
                CB_LOGW("state %s -> %s (TTC=%u us)",
                        state_name(last_state), state_name(d.state), d.ttc_us);
            }
            last_state = d.state;
        }
        if (stats.count % STATS_EVERY_N == 0) {
            CB_LOGI("n=%u latency us: min=%u avg=%llu max=%u",
                    stats.count, stats.min_us,
                    (unsigned long long)(stats.sum_us / stats.count),
                    stats.max_us);
        }
    }

    cb_server_destroy(srv);
    return EXIT_FAILURE;
}
