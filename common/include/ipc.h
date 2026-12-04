#ifndef CHAOSBRAKE_IPC_H
#define CHAOSBRAKE_IPC_H

#include <stddef.h>
#include <stdint.h>

/*Server*/

typedef struct cb_server cb_server_t; 

typedef enum{
    CB_RX_NONE = 0,
    CB_RX_MSG = 1,
    CB_RX_PULSE = 2
}cb_rx_kind_t;

typedef struct{
    cb_rx_kind_t kind;
    int rcvid;
    int pulse_code;
    int pulse_value;
}cb_rx_t;

cb_server_t *cb_server_create(const char *name);

void cb_server_destroy(cb_server_t *svr);

int cb_server_receive(cb_server_t *srv, void *buf, size_t size, cb_rx_t *rx);

int cb_server_reply(int rcvid, const void *reply, size_t len);

int cb_client_open(const char *name);

void cb_client_close(int coid);

int cb_client_send(int coid, const void *msg, size_t msg_len, void *reply, size_t reply_len);


#endif //CHAOSBRAKE_IPC_H