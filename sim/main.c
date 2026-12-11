/**
 * sim/main.c
 *
 * Simulator: a vehicle approaches a static obstacle. It sends sensor readings
 * to the AEB at 100 Hz, applies the brake when the AEB orders it (closed loop)
 * and measures the AEB latency. Reconnects automatically if the AEB dies.
 *
 * Usage: sim [runs]
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ipc.h"
#include "log.h"
#include "names.h"
#include "protocol.h"
#include "timing.h"

#define SENSOR_PERIOD_MS   10
#define START_DISTANCE_MM  80000.0     /* 80 m      */
#define START_SPEED_MMPS   13889.0     /* 50 km/h   */
#define BRAKE_DECEL_MMPS2  8000.0      /* 8 m/s^2   */
#define DEFAULT_RUNS       5
#define MAX_SAMPLES        20000

typedef struct {
    uint32_t samples[MAX_SAMPLES];
    size_t   count;
    uint32_t errors;
    uint32_t seq;
} lat_t;

typedef struct {
    int    collided;
    double brake_distance_mm;   /* distance when braking started */
    double final_distance_mm;   /* distance to the obstacle at stop */
} run_result_t;

static lat_t g_lat;

static void lat_add(lat_t *l, uint32_t us)
{
    if (l->count < MAX_SAMPLES) {
        l->samples[l->count++] = us;
    }
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a;
    uint32_t y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

static void timespec_add_ms(struct timespec *t, long ms)
{
    t->tv_nsec += ms * 1000000L;
    while (t->tv_nsec >= 1000000000L) {
        t->tv_nsec -= 1000000000L;
        t->tv_sec++;
    }
}

static int      g_tel_coid  = -1;
static uint32_t g_tel_retry = 0;

/* Sends one sample to telemetry. If telemetry is not running,
 * retries the connection once per second (every 100 ticks). */
static void telem_send(const cb_telem_sample_t *s)
{
    if (g_tel_coid == -1) {
        if (g_tel_retry++ % 100 != 0) {
            return;
        }
        g_tel_coid = cb_client_open(CB_NAME_TELEMETRY);
        if (g_tel_coid == -1) {
            return;
        }
    }
    cb_reply_t r;
    if (cb_client_send(g_tel_coid, s, sizeof *s, &r, sizeof r) == -1) {
        cb_client_close(g_tel_coid);
        g_tel_coid = -1;
    }
}

static run_result_t run_scenario(int *coid, lat_t *lat)
{
    const double dt = SENSOR_PERIOD_MS / 1000.0;
    double dist  = START_DISTANCE_MM;
    double speed = START_SPEED_MMPS;
    int braking  = 0;
    run_result_t r = {0};

    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);

    while (speed > 0.0 && dist > 0.0) {
        /* Fixed period: sleep until an absolute time, so the period does not drift. */
        timespec_add_ms(&next, SENSOR_PERIOD_MS);
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);

        cb_telem_sample_t ts;
        memset(&ts, 0, sizeof ts);
        ts.hdr.type    = CB_MSG_TELEM_SAMPLE;
        ts.hdr.seq     = lat->seq;
        ts.speed_mmps  = (int32_t)speed;
        ts.distance_mm = (int32_t)dist;
        ts.ttc_us      = UINT32_MAX;

        if (*coid == -1) {
            *coid = cb_client_open(CB_NAME_AEB);
        }

        if (*coid != -1) {
            cb_sensor_msg_t m;
            cb_aeb_reply_t  rep;
            memset(&m, 0, sizeof m);
            memset(&rep, 0, sizeof rep);

            m.hdr.type      = CB_MSG_SENSOR;
            m.hdr.seq       = lat->seq++;
            m.speed_mmps    = (int32_t)speed;
            m.distance_mm   = (int32_t)dist;
            m.sensor_ok     = 1;
            m.t_sent_cycles = cb_cycles_now();

            if (cb_client_send(*coid, &m, sizeof m, &rep, sizeof rep) == 0 &&
                rep.result == 0) {
                lat_add(lat, rep.latency_us);
                ts.state      = rep.state;
                ts.ttc_us     = rep.ttc_us;
                ts.latency_us = rep.latency_us;
                ts.link_ok    = 1;
                if (rep.state == CB_AEB_BRAKE && !braking) {
                    braking = 1;                 /* the actuator keeps braking */
                    r.brake_distance_mm = dist;
                }
            } else {
                lat->errors++;                   /* AEB gone: reconnect next tick */
                cb_client_close(*coid);
                *coid = -1;
            }
        } else {
            lat->errors++;
        }

        telem_send(&ts);   /* after talking to the AEB, never before */

        /* Vehicle physics. */
        dist -= speed * dt;
        if (braking) {
            speed -= BRAKE_DECEL_MMPS2 * dt;
            if (speed < 0.0) {
                speed = 0.0;
            }
        }
    }

    /* Vehicle stopped: tell the AEB (releases the brake latch) and telemetry. */
    cb_telem_sample_t ts;
    memset(&ts, 0, sizeof ts);
    ts.hdr.type    = CB_MSG_TELEM_SAMPLE;
    ts.hdr.seq     = lat->seq;
    ts.distance_mm = (int32_t)dist;
    ts.ttc_us      = UINT32_MAX;

    if (*coid != -1) {
        cb_sensor_msg_t m;
        cb_aeb_reply_t  rep;
        memset(&m, 0, sizeof m);
        memset(&rep, 0, sizeof rep);

        m.hdr.type      = CB_MSG_SENSOR;
        m.hdr.seq       = lat->seq++;
        m.speed_mmps    = 0;
        m.distance_mm   = (int32_t)dist;
        m.sensor_ok     = 1;
        m.t_sent_cycles = cb_cycles_now();
        if (cb_client_send(*coid, &m, sizeof m, &rep, sizeof rep) == 0) {
            ts.state   = rep.state;
            ts.link_ok = 1;
        }
    }
    telem_send(&ts);

    r.collided          = (dist <= 0.0);
    r.final_distance_mm = dist;
    return r;
}

static void print_summary(lat_t *l)
{
    CB_LOGI("samples=%zu errors=%u", l->count, l->errors);
    if (l->count == 0) {
        return;
    }
    qsort(l->samples, l->count, sizeof l->samples[0], cmp_u32);
    CB_LOGI("latency us: min=%u p50=%u p99=%u max=%u",
            l->samples[0],
            l->samples[l->count / 2],
            l->samples[(l->count * 99) / 100],
            l->samples[l->count - 1]);
}

int main(int argc, char **argv)
{
    cb_log_init("sim", CB_LOG_INFO);

    int runs = (argc > 1) ? atoi(argv[1]) : DEFAULT_RUNS;
    if (runs < 1) {
        runs = 1;
    }

    int coid = cb_client_open(CB_NAME_AEB);
    if (coid == -1) {
        CB_LOGW("AEB not available yet, will retry");
    }

    for (int i = 0; i < runs; i++) {
        run_result_t r = run_scenario(&coid, &g_lat);
        if (r.collided) {
            CB_LOGE("run %d: COLLISION", i + 1);
        } else {
            CB_LOGI("run %d: stopped %.1f m from the obstacle "
                    "(braking started at %.1f m)",
                    i + 1, r.final_distance_mm / 1000.0,
                    r.brake_distance_mm / 1000.0);
        }
    }

    print_summary(&g_lat);
    cb_client_close(coid);
    return 0;
}
