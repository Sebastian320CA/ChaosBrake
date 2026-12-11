/**
 * names.h
 *
 * Names under which ChaosBrake servers register with QNX.
 * Used by name_attach() (server side) and name_open() (client side).
 * Registered names appear under /dev/name/local/ on the target.
 */
#ifndef CHAOSBRAKE_NAMES_H
#define CHAOSBRAKE_NAMES_H

#define CB_NAME_AEB        "cb_aeb"
#define CB_NAME_GUARDIAN   "cb_guardian"
#define CB_NAME_SIM        "cb_sim"
#define CB_NAME_TELEMETRY  "cb_telemetry"

#endif /* CHAOSBRAKE_NAMES_H */
