/**
 * sim/main.c
 *
 * Simulador: un coche se acerca a un obstaculo fijo. Envia lecturas al AEB
 * a 100 Hz, aplica el frenado cuando el AEB lo ordena y mide latencias.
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

#define SENSOR_PERIOD_MS 10
#define START_DISTANCE_MM 80000.0 /* 80 m */
#define START_SPEED_MMPS 13889.0  /* 50 km/h */
#define BRAKE_DECEL_MMPS2 8000.0  /* 8 m/s^2 */
#define DEFAULT_RUNS 5
#define MAX_SAMPLES 20000

typedef struct
{
    uint32_t samples[MAX_SAMPLES];
    size_t count;
    uint32_t errors;
    uint32_t seq;
} lat_t;

typedef struct
{
    int collided;
    double brake_distance_mm; /* distancia a la que empezo el frenado */
    double final_distance_mm; /* distancia al obstaculo al detenerse */
} run_result_t;

static lat_t g_lat;

static void lat_add(lat_t *l, uint32_t us)
{
    if (l->count < MAX_SAMPLES)
    {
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
    while (t->tv_nsec >= 1000000000L)
    {
        t->tv_nsec -= 1000000000L;
        t->tv_sec++;
    }
}

static run_result_t run_scenario(int *coid, lat_t *lat)
{
    const double dt = SENSOR_PERIOD_MS / 1000.0;
    double dist = START_DISTANCE_MM;
    double speed = START_SPEED_MMPS;
    int braking = 0;
    run_result_t r = {0};

    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);

    while (speed > 0.0 && dist > 0.0)
    {
        /* Periodo fijo: se espera hasta un instante absoluto, sin deriva. */
        timespec_add_ms(&next, SENSOR_PERIOD_MS);
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);

        if (*coid == -1)
        {
            *coid = cb_client_open(CB_NAME_AEB);
        }

        if (*coid != -1)
        {
            cb_sensor_msg_t m;
            cb_aeb_reply_t rep;
            memset(&m, 0, sizeof m);
            memset(&rep, 0, sizeof rep);

            m.hdr.type = CB_MSG_SENSOR;
            m.hdr.seq = lat->seq++;
            m.speed_mmps = (int32_t)speed;
            m.distance_mm = (int32_t)dist;
            m.sensor_ok = 1;
            m.t_sent_cycles = cb_cycles_now();

            if (cb_client_send(*coid, &m, sizeof m, &rep, sizeof rep) == 0 &&
                rep.result == 0)
            {
                lat_add(lat, rep.latency_us);
                if (rep.state == CB_AEB_BRAKE && !braking)
                {
                    braking = 1; /* el actuador ya no suelta */
                    r.brake_distance_mm = dist;
                }
            }
            else
            {
                lat->errors++; /* AEB caido: reconectar */
                cb_client_close(*coid);
                *coid = -1;
            }
        }
        else
        {
            lat->errors++;
        }

        /* Fisica del coche. */
        dist -= speed * dt;
        if (braking)
        {
            speed -= BRAKE_DECEL_MMPS2 * dt;
            if (speed < 0.0)
            {
                speed = 0.0;
            }
        }
    }

    /* Avisar al AEB de que el coche se detuvo (libera el freno). */
    if (*coid != -1)
    {
        cb_sensor_msg_t m;
        cb_aeb_reply_t rep;
        memset(&m, 0, sizeof m);
        memset(&rep, 0, sizeof rep);

        m.hdr.type = CB_MSG_SENSOR;
        m.hdr.seq = lat->seq++;
        m.speed_mmps = 0;
        m.distance_mm = (int32_t)dist;
        m.sensor_ok = 1;
        m.t_sent_cycles = cb_cycles_now();
        cb_client_send(*coid, &m, sizeof m, &rep, sizeof rep);
    }

    r.collided = (dist <= 0.0);
    r.final_distance_mm = dist;
    return r;
}

static void print_summary(lat_t *l)
{
    CB_LOGI("muestras=%zu errores=%u", l->count, l->errors);
    if (l->count == 0)
    {
        return;
    }
    qsort(l->samples, l->count, sizeof l->samples[0], cmp_u32);
    CB_LOGI("latencia us: min=%u p50=%u p99=%u max=%u",
            l->samples[0],
            l->samples[l->count / 2],
            l->samples[(l->count * 99) / 100],
            l->samples[l->count - 1]);
}

int main(int argc, char **argv)
{
    cb_log_init("sim", CB_LOG_INFO);

    int runs = (argc > 1) ? atoi(argv[1]) : DEFAULT_RUNS;
    if (runs < 1)
    {
        runs = 1;
    }

    int coid = cb_client_open(CB_NAME_AEB);
    if (coid == -1)
    {
        CB_LOGW("AEB no disponible todavia, se reintentara");
    }

    for (int i = 0; i < runs; i++)
    {
        run_result_t r = run_scenario(&coid, &g_lat);
        if (r.collided)
        {
            CB_LOGE("corrida %d: COLISION", i + 1);
        }
        else
        {
            CB_LOGI("corrida %d: detenido a %.1f m del obstaculo "
                    "(freno iniciado a %.1f m)",
                    i + 1, r.final_distance_mm / 1000.0,
                    r.brake_distance_mm / 1000.0);
        }
    }

    print_summary(&g_lat);
    cb_client_close(coid);
    return 0;
}
