# Architecture

ChaosBrake is split into small processes that communicate only through QNX native
message passing. Each process has its own address space, so a crash in one cannot
corrupt another.

## Processes

| Process | Priority | Registers as | Talks to |
|---|---|---|---|
| `guardian` | `SCHED_FIFO` 55 | `cb_guardian` | spawns `aeb`, sends events to `telemetry` |
| `aeb` | `SCHED_FIFO` 50 | `cb_aeb` | replies to `sim` only |
| `sim` | default | (client only) | `aeb`, `telemetry` |
| `telemetry` | default | `cb_telemetry` | receives from `sim` and `guardian`, sends UDP to the host |
| `dashboard/app.py` | default (Python) | UDP 5005, HTTP 127.0.0.1:8080 | browser on the same machine |

The Guardian has a higher priority than the AEB so it can always act, even if the
AEB misbehaves. It sleeps almost all the time, so it does not take CPU from the AEB.

## Data flow per sensor tick (every 10 ms)

1. `sim` builds a sensor message (speed, distance, `ClockCycles()` timestamp) and
   calls `MsgSend` to `cb_aeb`. The call blocks until the AEB replies.
2. `aeb` computes the time-to-collision with `cb_aeb_decide()`, applies the brake
   latch, measures the latency and replies with the decision.
3. Only after replying does `aeb` update statistics and write logs.
4. `sim` applies the physics (brakes at 8 m/s^2 once ordered) and sends a sample to
   `telemetry`.
5. `telemetry` replies first, then formats JSON and sends it over UDP to the
   dashboard: `127.0.0.1` when the dashboard runs on the QNX target (as in the
   demo), or the host's address when it runs on a Linux host.

## Design rules

- **No I/O on the critical path.** Logging and network I/O have variable latency.
  The AEB decides and replies before it logs anything.
- **Pure decision logic.** `aeb/aeb_logic.c` has no IPC, no logging and no QNX
  calls. It is unit-tested on the host (`tests/test_aeb.c`).
- **Integer units.** Distances in mm, speeds in mm/s, times in us. No floating
  point in the decision.
- **The AEB does not know telemetry exists.** Observability can never delay or
  break the braking path. The simulator reports the AEB result to telemetry.
- **Clients reconnect by name.** When `MsgSend` fails, `sim` closes the connection
  and calls `name_open` again on the next tick. A restarted AEB is found within
  one tick.
- **Brake latch.** Once BRAKE is decided, it is held until the reported speed is 0,
  even if the TTC rises because the car is slowing down.

## Supervision

1. `guardian` starts the AEB with `posix_spawn`.
2. A detached watcher thread blocks in `waitpid` on the AEB.
3. When the AEB exits, the thread sends a pulse (`MsgSendPulse`) with the exit
   status to the Guardian's own channel.
4. The Guardian's main loop receives the pulse, logs the cause, restarts the AEB and
   waits until `cb_aeb` accepts connections again. That interval is the reported
   recovery time.
5. If the AEB dies within 200 ms of starting five times in a row, the Guardian
   stops trying instead of restarting forever.

## Source layout

```
common/   shared headers and code: protocol, names, IPC wrappers, timing, logging
aeb/      decision logic and the AEB process
sim/      vehicle and sensor simulator
guardian/ supervisor
telemetry/ QNX-to-UDP bridge
dashboard/ host web dashboard: app.py (server) and static/ (HTML, CSS, JS)
scripts/  build, deploy, run and fault campaign
tests/    host unit test for the decision logic
results/  fault campaign output
```
