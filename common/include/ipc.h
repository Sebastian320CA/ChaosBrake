/**
 * ipc.h
 *
 * Thin wrapper over QNX native message passing:
 * name_attach / name_open / MsgReceive / MsgReply / MsgSend.
 */
#ifndef CHAOSBRAKE_IPC_H
#define CHAOSBRAKE_IPC_H

#include <stddef.h>
#include <stdint.h>

/* ---------- Server ---------- */

typedef struct cb_server cb_server_t;   /* opaque: hides name_attach_t */

typedef enum {
    CB_RX_NONE  = 0,   /* nothing for the caller (system message, already handled) */
    CB_RX_MSG   = 1,   /* user message: answer it with cb_server_reply()           */
    CB_RX_PULSE = 2    /* pulse: see pulse_code and pulse_value                    */
} cb_rx_kind_t;

typedef struct {
    cb_rx_kind_t kind;
    int          rcvid;        /* valid when kind == CB_RX_MSG   */
    int          pulse_code;   /* valid when kind == CB_RX_PULSE */
    int          pulse_value;  /* valid when kind == CB_RX_PULSE */
} cb_rx_t;

/* Registers the name and creates the channel. Returns NULL on failure (errno set). */
cb_server_t *cb_server_create(const char *name);

/* Releases the name and the channel. */
void cb_server_destroy(cb_server_t *srv);

/* Waits for a message or pulse. 'size' must hold at least one pulse (16 bytes).
 * Returns 0 on success (check rx->kind), -1 on error. */
int cb_server_receive(cb_server_t *srv, void *buf, size_t size, cb_rx_t *rx);

/* Replies to a received message. Returns 0 on success, -1 on error. */
int cb_server_reply(int rcvid, const void *reply, size_t len);

/* ---------- Client ---------- */

/* Connects to a server by name. Returns a connection id, or -1. */
int cb_client_open(const char *name);

/* Closes the connection. */
void cb_client_close(int coid);

/* Sends and waits for the reply (blocking). Returns 0 on success, -1 on error. */
int cb_client_send(int coid, const void *msg, size_t msg_len,
                   void *reply, size_t reply_len);

#endif /* CHAOSBRAKE_IPC_H */
