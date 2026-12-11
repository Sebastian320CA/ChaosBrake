/**
 * protocol.h
 *
 * Message formats exchanged between ChaosBrake processes.
 * All messages are C structs sent with QNX native message passing
 * (MsgSend / MsgReceive / MsgReply) between processes on the same target.
 */
#ifndef CHAOSBRAKE_PROTOCOL_H
#define CHAOSBRAKE_PROTOCOL_H

#include <stdint.h>

/* QNX uses message types 0x100-0x1FF (_IO_BASE.._IO_MAX) for its own I/O
 * messages, for example the _IO_CONNECT sent by name_open().
 * ChaosBrake message types start at 0x200 so they never collide. */
#define CB_MSG_BASE 0x200

typedef enum {
    CB_MSG_SENSOR       = CB_MSG_BASE + 1,  /* sim -> aeb: speed and distance      */
    CB_MSG_HEARTBEAT    = CB_MSG_BASE + 2,  /* process -> guardian: reserved       */
    CB_MSG_TELEM_SAMPLE = CB_MSG_BASE + 3,  /* sim -> telemetry: one sample/tick   */
    CB_MSG_TELEM_EVENT  = CB_MSG_BASE + 4   /* guardian -> telemetry: fault event  */
} cb_msg_type_t;

typedef enum {
    CB_PROC_SIM       = 1,
    CB_PROC_AEB       = 2,
    CB_PROC_TELEMETRY = 3
} cb_proc_id_t;

/* State decided by the AEB (carried in cb_aeb_reply_t.state). */
typedef enum {
    CB_AEB_CLEAR = 0,   /* no risk                  */
    CB_AEB_WARN  = 1,   /* warn the driver          */
    CB_AEB_BRAKE = 2,   /* emergency braking        */
    CB_AEB_FAULT = 3    /* sensor data not reliable */
} cb_aeb_state_t;

/* Common header: always the first field of every message. */
typedef struct {
    uint16_t type;      /* a cb_msg_type_t value      */
    uint16_t reserved;  /* padding, always 0          */
    uint32_t seq;       /* sender's sequence number   */
} cb_hdr_t;

/* sim -> aeb */
typedef struct {
    cb_hdr_t hdr;
    int32_t  speed_mmps;      /* own speed, mm/s                      */
    int32_t  distance_mm;     /* distance to the obstacle, mm         */
    uint64_t t_sent_cycles;   /* ClockCycles() when the message left  */
    uint32_t sensor_ok;       /* 1 = valid reading, 0 = sensor fault  */
    uint32_t reserved;
} cb_sensor_msg_t;

/* process -> guardian (reserved for freeze detection) */
typedef struct {
    cb_hdr_t hdr;
    uint32_t proc_id;         /* a cb_proc_id_t value */
    uint32_t reserved;
} cb_heartbeat_msg_t;

/* Generic reply */
typedef struct {
    int32_t  result;          /* 0 = OK, non-zero = error */
    uint32_t reserved;
} cb_reply_t;

/* aeb -> sim: result of the decision */
typedef struct {
    int32_t  result;          /* 0 = OK, non-zero = error                          */
    uint32_t state;           /* a cb_aeb_state_t value                            */
    uint32_t ttc_us;          /* time to collision, us                             */
    uint32_t latency_us;      /* from the sim's timestamp to the end of decision  */
} cb_aeb_reply_t;

/* sim -> telemetry: one sample per tick */
typedef struct {
    cb_hdr_t hdr;
    int32_t  speed_mmps;
    int32_t  distance_mm;
    uint32_t state;           /* a cb_aeb_state_t value                */
    uint32_t ttc_us;          /* UINT32_MAX = not computable           */
    uint32_t latency_us;
    uint32_t link_ok;         /* 1 = the AEB replied during this tick  */
} cb_telem_sample_t;

typedef enum {
    CB_EV_AEB_DIED      = 1,  /* value = signal number          */
    CB_EV_AEB_RECOVERED = 2   /* value = recovery time in us    */
} cb_event_kind_t;

/* guardian -> telemetry */
typedef struct {
    cb_hdr_t hdr;
    uint32_t kind;            /* a cb_event_kind_t value */
    int32_t  value;
} cb_telem_event_t;

/* Fail the build if the compiler ever changes a message size. */
_Static_assert(sizeof(cb_hdr_t)           == 8,  "cb_hdr_t");
_Static_assert(sizeof(cb_sensor_msg_t)    == 32, "cb_sensor_msg_t");
_Static_assert(sizeof(cb_heartbeat_msg_t) == 16, "cb_heartbeat_msg_t");
_Static_assert(sizeof(cb_reply_t)         == 8,  "cb_reply_t");
_Static_assert(sizeof(cb_aeb_reply_t)     == 16, "cb_aeb_reply_t");
_Static_assert(sizeof(cb_telem_sample_t)  == 32, "cb_telem_sample_t");
_Static_assert(sizeof(cb_telem_event_t)   == 16, "cb_telem_event_t");

#endif /* CHAOSBRAKE_PROTOCOL_H */
