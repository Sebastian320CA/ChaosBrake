# Fault model

This document lists the faults ChaosBrake injects, how each one is detected and
handled, and which faults are not covered.

## Injected faults

| Fault | How it is injected | Detection | Response |
|---|---|---|---|
| AEB killed with `SIGKILL` | `kill -9` (`run_campaign.sh`, `run_all.sh --fault`) | Guardian watcher thread returns from `waitpid`, sends a pulse | Guardian restarts the AEB; `sim` reconnects on the next tick |
| AEB terminated with `SIGTERM` | `slay` / `kill` | same | same |
| AEB unreachable | consequence of the above | `MsgSend` fails in `sim` | `sim` counts an error, closes the connection and retries `name_open` every tick |

## Faults handled by the logic but not injected in the demo

| Fault | Handling |
|---|---|
| Sensor reports invalid data (`sensor_ok = 0`) | `cb_aeb_decide()` returns FAULT, never CLEAR. If the brake is latched, the AEB keeps braking. Covered by `tests/test_aeb.c`. |
| Telemetry or dashboard down | `sim` and `guardian` ignore telemetry errors; braking is not affected. |

## Measured behaviour

| Scenario | Result |
|---|---|
| 100 x `kill -9`, Guardian running | 100 / 100 recoveries; p50 2.6 ms, p99 4.0 ms, max 4.1 ms |
| `kill -9` at t = 4 s, Guardian running | car stops 8.7 m from the obstacle; 1 sensor reading lost |
| `kill -9` at t = 4 s, no Guardian | collision; 175 sensor readings lost |

Recovery time is measured from the moment the Guardian receives the death
notification until the new AEB accepts connections. QNX 8.0 on QEMU/KVM.

## Safe state

While the AEB is down, the simulated actuator keeps the last command it received.
If braking had already been ordered, the car keeps braking. The Guardian logs
"safe mode" and reports the event to telemetry.

## Not covered

- **Frozen AEB.** A process stopped with `SIGSTOP` or stuck in a loop is still alive,
  so `waitpid` never returns. Planned fix: heartbeats (`CB_MSG_HEARTBEAT`) with a
  deadline.
- **Guardian failure.** Nothing supervises the Guardian. A production system would
  add a hardware watchdog or a second supervisor.
- **Brake latch after restart.** A restarted AEB starts without the latch; only the
  actuator's last command preserves braking.
- **CPU overload and timing faults.** Not injected yet. QNX adaptive partitioning
  would reserve CPU for the AEB.
- **Corrupted sensor values** that still look valid, kernel faults and hardware
  faults.
