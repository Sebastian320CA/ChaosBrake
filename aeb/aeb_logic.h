/**
 * aeb_logic.h
 *
 * Automatic Emergency Braking (AEB) decision.
 * Pure function: same input, same output. No IPC, no logging, no QNX calls.
 */
#ifndef CHAOSBRAKE_AEB_LOGIC_H
#define CHAOSBRAKE_AEB_LOGIC_H

#include <stdint.h>
#include "protocol.h"          /* cb_aeb_state_t */

/* Time-to-collision (TTC) thresholds, in microseconds. */
#define CB_AEB_TTC_WARN_US   2500000u     /* 2.5 s: warn                    */
#define CB_AEB_TTC_BRAKE_US  1500000u     /* 1.5 s: brake                   */
#define CB_AEB_TTC_NONE      0xFFFFFFFFu  /* no risk or not computable      */

typedef struct {
    cb_aeb_state_t state;
    uint32_t       ttc_us;   /* time to collision, or CB_AEB_TTC_NONE */
} cb_aeb_decision_t;

cb_aeb_decision_t cb_aeb_decide(int32_t speed_mmps,
                                int32_t distance_mm,
                                uint32_t sensor_ok);

#endif /* CHAOSBRAKE_AEB_LOGIC_H */
