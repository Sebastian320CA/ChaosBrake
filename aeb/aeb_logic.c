/**
 * aeb_logic.c
 *
 * TTC = distance / closing speed. The obstacle is assumed static,
 * so the closing speed is the vehicle's own speed.
 */
#include "aeb_logic.h"

cb_aeb_decision_t cb_aeb_decide(int32_t speed_mmps,
                                int32_t distance_mm,
                                uint32_t sensor_ok)
{
    cb_aeb_decision_t d = { CB_AEB_CLEAR, CB_AEB_TTC_NONE };

    if (!sensor_ok) {                 /* unreliable data is never "all clear" */
        d.state = CB_AEB_FAULT;
        return d;
    }
    if (speed_mmps <= 0) {            /* stopped or reversing */
        return d;
    }
    if (distance_mm <= 0) {           /* already in contact */
        d.ttc_us = 0;
        d.state  = CB_AEB_BRAKE;
        return d;
    }

    /* mm / (mm/s) = s; x 1,000,000 = us. 64-bit math avoids overflow. */
    uint64_t ttc = ((uint64_t)distance_mm * 1000000ULL) / (uint64_t)speed_mmps;
    d.ttc_us = (ttc > CB_AEB_TTC_NONE) ? CB_AEB_TTC_NONE : (uint32_t)ttc;

    if (d.ttc_us <= CB_AEB_TTC_BRAKE_US) {
        d.state = CB_AEB_BRAKE;
    } else if (d.ttc_us <= CB_AEB_TTC_WARN_US) {
        d.state = CB_AEB_WARN;
    }
    return d;
}
