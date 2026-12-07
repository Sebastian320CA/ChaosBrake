#ifndef CHAOSBRAKE_AEB_LOGIC_H
#define CHAOSBRAKE_AEB_LOGIC_H

#include <stdint.h>
#include "protocol.h"      


#define CB_AEB_TTC_WARN_US   2500000u
#define CB_AEB_TTC_BRAKE_US  1500000u
#define CB_AEB_TTC_NONE      0xFFFFFFFFu

typedef struct {
    cb_aeb_state_t state;
    uint32_t       ttc_us;
} cb_aeb_decision_t;

cb_aeb_decision_t cb_aeb_decide(int32_t speed_mmps,
                                int32_t distance_mm,
                                uint32_t sensor_ok);

#endif /* CHAOSBRAKE_AEB_LOGIC_H */
