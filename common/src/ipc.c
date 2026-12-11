/**
 * ipc.c
 *
 * Wrappers around QNX message passing used by every ChaosBrake process.
 */
#include "ipc.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <sys/dispatch.h>   /* name_attach, name_open */
#include <sys/neutrino.h>   /* MsgReceive, MsgSend, MsgReply */

struct cb_server {
    name_attach_t *att;
};

cb_server_t *cb_server_create(const char *name)
{
    cb_server_t *srv = calloc(1, sizeof *srv);
    if (srv == NULL) {
        return NULL;
    }
    srv->att = name_attach(NULL, name, 0);
    if (srv->att == NULL) {
        free(srv);
        return NULL;
    }
    return srv;
}

void cb_server_destroy(cb_server_t *srv)
{
    if (srv == NULL) {
        return;
    }
    name_detach(srv->att, 0);
    free(srv);
}

int cb_server_receive(cb_server_t *srv, void *buf, size_t size, cb_rx_t *rx)
{
    if (srv == NULL || buf == NULL || rx == NULL ||
        size < sizeof(struct _pulse)) {
        errno = EINVAL;
        return -1;
    }

    memset(rx, 0, sizeof *rx);

    struct _msg_info info;
    int rcvid = MsgReceive(srv->att->chid, buf, size, &info);
    if (rcvid == -1) {
        return -1;
    }

    /* rcvid == 0: a pulse arrived, not a message. */
    if (rcvid == 0) {
        const struct _pulse *p = buf;
        if (p->code == _PULSE_CODE_DISCONNECT) {
            ConnectDetach(p->scoid);        /* a client went away */
            rx->kind = CB_RX_NONE;
        } else {
            rx->kind        = CB_RX_PULSE;
            rx->pulse_code  = p->code;
            rx->pulse_value = p->value.sival_int;
        }
        return 0;
    }

    /* A message: read its type (first 2 bytes). */
    uint16_t type = 0;
    if (info.msglen >= (int)sizeof type) {
        memcpy(&type, buf, sizeof type);
    }

    if (type == _IO_CONNECT) {                      /* sent by name_open() */
        MsgReply(rcvid, EOK, NULL, 0);
        rx->kind = CB_RX_NONE;
    } else if (type >= _IO_BASE && type <= _IO_MAX) {   /* other QNX I/O message */
        MsgError(rcvid, ENOSYS);
        rx->kind = CB_RX_NONE;
    } else {                                        /* one of ours */
        rx->kind  = CB_RX_MSG;
        rx->rcvid = rcvid;
    }
    return 0;
}

int cb_server_reply(int rcvid, const void *reply, size_t len)
{
    return MsgReply(rcvid, EOK, reply, len) == -1 ? -1 : 0;
}

int cb_client_open(const char *name)
{
    return name_open(name, 0);
}

void cb_client_close(int coid)
{
    if (coid != -1) {
        name_close(coid);
    }
}

int cb_client_send(int coid, const void *msg, size_t msg_len,
                   void *reply, size_t reply_len)
{
    return MsgSend(coid, msg, msg_len, reply, reply_len) == -1 ? -1 : 0;
}
