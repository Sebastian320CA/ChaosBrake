/**
 * aeb_logic.h
 *
 * Decision del frenado autonomo de emergencia (AEB).
 * Funcion pura: misma entrada, misma salida. Sin IPC, sin log, sin QNX.
 */
#ifndef CHAOSBRAKE_AEB_LOGIC_H
#define CHAOSBRAKE_AEB_LOGIC_H

#include <stdint.h>

/* Umbrales de tiempo a colision (TTC), en microsegundos. */
#define CB_AEB_TTC_WARN_US 2500000u
#define CB_AEB_TTC_BRAKE_US 1500000u
#define CB_AEB_TTC_NONE 0xFFFFFFFFu

typedef enum
{
    CB_AEB_CLEAR = 0,
    CB_AEB_WARN = 1,
    CB_AEB_BRAKE = 2,
    CB_AEB_FAULT = 3
} cb_aeb_state_t;

typedef struct
{
    cb_aeb_state_t state;
    uint32_t ttc_us;
} cb_aeb_decision_t;

cb_aeb_decision_t cb_aeb_decide(int32_t speed_mmps,
                                int32_t distance_mm,
                                uint32_t sensor_ok);

#endif /* CHAOSBRAKE_AEB_LOGIC_H */
