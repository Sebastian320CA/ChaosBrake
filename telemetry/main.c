/**
 * telemetry/main.c
 *
 * Receives samples (from sim) and events (from guardian) over QNX messages and
 * forwards each one as a JSON datagram over UDP to the host dashboard.
 * Replies first, then does network I/O, so senders are never delayed.
 *
 * Usage: telemetry [host_ip] [port]      (default 169.254.19.1 5005)
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/socket.h>

#include "ipc.h"
#include "log.h"
#include "names.h"
#include "protocol.h"

#define DEFAULT_HOST "169.254.19.1"   /* host address on the bridge (br0) */
#define DEFAULT_PORT 5005

static const char *event_name(uint32_t kind)
{
    switch (kind) {
    case CB_EV_AEB_DIED:      return "aeb_died";
    case CB_EV_AEB_RECOVERED: return "aeb_recovered";
    default:                  return "unknown";
    }
}

int main(int argc, char **argv)
{
    const char *host = (argc > 1) ? argv[1] : DEFAULT_HOST;
    int port = (argc > 2) ? atoi(argv[2]) : DEFAULT_PORT;

    cb_log_init("telemetry", CB_LOG_INFO);

    if (port <= 0 || port > 65535) {
        CB_LOGE("invalid port: %d", port);
        return EXIT_FAILURE;
    }

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof dst);
    dst.sin_family = AF_INET;
    dst.sin_port   = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &dst.sin_addr) != 1) {
        CB_LOGE("invalid IP address: %s", host);
        return EXIT_FAILURE;
    }

    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock == -1) {
        CB_LOGE("socket failed: %s", strerror(errno));
        return EXIT_FAILURE;
    }

    cb_server_t *srv = cb_server_create(CB_NAME_TELEMETRY);
    if (srv == NULL) {
        CB_LOGE("could not register '%s': %s", CB_NAME_TELEMETRY, strerror(errno));
        return EXIT_FAILURE;
    }
    CB_LOGI("Telemetry ready, sending to %s:%d", host, port);

    union {
        struct _pulse      pulse;
        cb_telem_sample_t  s;
        cb_telem_event_t   e;
    } buf;

    uint32_t send_errors = 0;

    for (;;) {
        cb_rx_t rx;
        if (cb_server_receive(srv, &buf, sizeof buf, &rx) == -1) {
            if (errno == EINTR) {
                continue;
            }
            CB_LOGE("receive failed: %s", strerror(errno));
            break;
        }
        if (rx.kind != CB_RX_MSG) {
            continue;
        }

        cb_reply_t reply = { .result = 0 };
        char json[192];
        int n = -1;

        if (buf.s.hdr.type == CB_MSG_TELEM_SAMPLE) {
            const cb_telem_sample_t *s = &buf.s;
            n = snprintf(json, sizeof json,
                "{\"t\":\"sample\",\"seq\":%u,\"speed\":%d,\"dist\":%d,"
                "\"state\":%u,\"ttc\":%u,\"lat\":%u,\"link\":%u}",
                s->hdr.seq, s->speed_mmps, s->distance_mm,
                s->state, s->ttc_us, s->latency_us, s->link_ok);
        } else if (buf.e.hdr.type == CB_MSG_TELEM_EVENT) {
            n = snprintf(json, sizeof json,
                "{\"t\":\"event\",\"kind\":\"%s\",\"value\":%d}",
                event_name(buf.e.kind), buf.e.value);
        } else {
            reply.result = -1;
        }

        /* Release the sender first; network I/O comes after. */
        cb_server_reply(rx.rcvid, &reply, sizeof reply);

        if (n > 0 && n < (int)sizeof json) {
            if (sendto(sock, json, (size_t)n, 0,
                       (struct sockaddr *)&dst, sizeof dst) == -1) {
                if (send_errors++ == 0) {
                    CB_LOGW("sendto failed: %s", strerror(errno));
                }
            }
        }
    }

    cb_server_destroy(srv);
    return EXIT_FAILURE;
}
