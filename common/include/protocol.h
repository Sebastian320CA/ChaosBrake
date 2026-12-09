/**
structs de mensajes
*/

#ifndef CHAOSBRAKE_PROTOCOL_H
#define CHAOSBRAKE_PROTOCOL_H

#include <stdint.h>

/**
 * Message base for ChaosBrake protocol messages
 */
#define CB_MSG_BASE_ 0x200

typedef enum
{
    CB_MSG_SENSOR = CB_MSG_BASE_ + 1,   /*Sim -> AEB: Velocidad y distancia en el sistema*/
    CB_MSG_HEARTBEAT = CB_MSG_BASE_ + 2, /* Proceso-> Guardian: Estandar de que esta con vida.*/
    CB_MSG_TELEM_SAMPLE = CB_MSG_BASE_ + 3,  /* Sim -> Telemetry: muestra   */
    CB_MSG_TELEM_EVENT  = CB_MSG_BASE_ + 4   /* Guardian -> Telemetry: evento */

} CB_MSG_TYPE_t;

typedef enum
{
    CB_PROC_SIM = 1,
    CB_PROC_AEB = 2,
    CB_PROC_TELEMETRY = 3
} cb_proc_id_t;


typedef enum {
    CB_AEB_CLEAR = 0,   /* sin riesgo */
    CB_AEB_WARN  = 1,   /* aviso al conductor */
    CB_AEB_BRAKE = 2,   /* frenado de emergencia */
    CB_AEB_FAULT = 3    /* sensor no fiable */
} cb_aeb_state_t;


/*Enum, header*/
typedef struct
{
    uint16_t type;
    uint16_t reserved;
    uint32_t seq;
} cb_hdr_t;

/*AEB*/
typedef struct
{
    cb_hdr_t hdr;
    int32_t speed_mmps;     /*Velocidad en mm/s*/
    int32_t distance_mm;    /*Distancia en mm*/
    uint64_t t_sent_cycles; /*Tiempo de envio en ciclos de reloj*/
    uint32_t sensor_ok;     /*Sensor ok, 1: ok, 0: error*/
    uint32_t reserved;
} cb_sensor_msg_t;

/*Process*/
typedef struct
{
    cb_hdr_t hdr;
    uint32_t proc_id; /*Id del proceso que envia el mensaje*/
    uint32_t reserved;
} cb_heartbeat_msg_t;

/*Answer*/
typedef struct
{
    int32_t result;
    uint32_t reserved;
} cb_reply_t;

/* AEB -> Sim: resultado de la decision */
typedef struct
{
    int32_t result;
    uint32_t state;
    uint32_t ttc_us;
    uint32_t latency_us;
} cb_aeb_reply_t;

/* Sim -> Telemetry: una muestra por tick */
typedef struct {
    cb_hdr_t hdr;
    int32_t  speed_mmps;
    int32_t  distance_mm;
    uint32_t state;        /* cb_aeb_state_t */
    uint32_t ttc_us;       /* UINT32_MAX = no calculable */
    uint32_t latency_us;
    uint32_t link_ok;      /* 1 = el AEB respondio en este tick */
} cb_telem_sample_t;

typedef enum {
    CB_EV_AEB_DIED      = 1,   /* value = numero de senal */
    CB_EV_AEB_RECOVERED = 2    /* value = us de recuperacion */
} cb_event_kind_t;

/* Guardian -> Telemetry */
typedef struct {
    cb_hdr_t hdr;
    uint32_t kind;         /* cb_event_kind_t */
    int32_t  value;
} cb_telem_event_t;


/*If the compiller change the size*/
_Static_assert(sizeof(cb_hdr_t) == 8, "cb_hdr_t");
_Static_assert(sizeof(cb_sensor_msg_t) == 32, "cb_sensor_msg_t");
_Static_assert(sizeof(cb_heartbeat_msg_t) == 16, "cb_heartbeat_msg_t");
_Static_assert(sizeof(cb_reply_t) == 8, "cb_reply_t");
_Static_assert(sizeof(cb_aeb_reply_t) == 16, "cb_aeb_reply_t");
_Static_assert(sizeof(cb_telem_sample_t) == 32, "cb_telem_sample_t");
_Static_assert(sizeof(cb_telem_event_t)  == 16, "cb_telem_event_t");


#endif // CHAOSBRAKE_PROTOCOL_H
