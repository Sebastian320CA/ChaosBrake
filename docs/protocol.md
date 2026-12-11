# Message protocol

All messages between ChaosBrake processes are C structs sent with QNX
`MsgSend` / `MsgReceive` / `MsgReply`. They are defined in
`common/include/protocol.h`. Server names are in `common/include/names.h`.

## Message types

QNX uses types `0x100`-`0x1FF` for its own I/O messages (for example `_IO_CONNECT`,
sent by `name_open`). ChaosBrake types start at `0x200` so they never collide.

| Type | Value | From -> To | Request | Reply |
|---|---|---|---|---|
| `CB_MSG_SENSOR` | `0x201` | sim -> aeb | `cb_sensor_msg_t` | `cb_aeb_reply_t` |
| `CB_MSG_HEARTBEAT` | `0x202` | reserved | `cb_heartbeat_msg_t` | `cb_reply_t` |
| `CB_MSG_TELEM_SAMPLE` | `0x203` | sim -> telemetry | `cb_telem_sample_t` | `cb_reply_t` |
| `CB_MSG_TELEM_EVENT` | `0x204` | guardian -> telemetry | `cb_telem_event_t` | `cb_reply_t` |

`CB_MSG_HEARTBEAT` is defined but not used yet; it is reserved for freeze detection.

## Layout

Every message starts with the same 8-byte header, so a server can read the type
before interpreting the rest.

```
cb_hdr_t            (8 bytes)   uint16 type, uint16 reserved, uint32 seq

cb_sensor_msg_t     (32 bytes)  hdr, int32 speed_mmps, int32 distance_mm,
                                uint64 t_sent_cycles, uint32 sensor_ok, uint32 reserved
cb_aeb_reply_t      (16 bytes)  int32 result, uint32 state, uint32 ttc_us, uint32 latency_us
cb_telem_sample_t   (32 bytes)  hdr, int32 speed_mmps, int32 distance_mm, uint32 state,
                                uint32 ttc_us, uint32 latency_us, uint32 link_ok
cb_telem_event_t    (16 bytes)  hdr, uint32 kind, int32 value
cb_reply_t          (8 bytes)   int32 result, uint32 reserved
```

Fixed-width types and explicit `reserved` fields avoid hidden padding. Each size is
checked at compile time with `_Static_assert`.

## Values

| Field | Values |
|---|---|
| `state` | 0 CLEAR, 1 WARN, 2 BRAKE, 3 FAULT |
| `ttc_us` | time to collision in us; `0xFFFFFFFF` means not computable |
| `latency_us` | from the sim's `ClockCycles()` timestamp to the end of the AEB decision |
| `kind` | 1 AEB died (`value` = signal number), 2 AEB recovered (`value` = recovery time in us) |

## Server names

| Name | Server |
|---|---|
| `cb_aeb` | AEB |
| `cb_guardian` | Guardian (receives its own death-notification pulses) |
| `cb_telemetry` | Telemetry |

Registered names appear under `/dev/name/local/` on the target.

## Telemetry over UDP

`telemetry` forwards each message as one JSON datagram to the host (default
`169.254.19.1:5005`):

```json
{"t":"sample","seq":120,"speed":13889,"dist":63216,"state":0,"ttc":4551442,"lat":27,"link":1}
{"t":"event","kind":"aeb_died","value":9}
{"t":"event","kind":"aeb_recovered","value":2681}
```

The dashboard validates every field and ignores malformed datagrams.
