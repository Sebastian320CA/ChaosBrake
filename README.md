# ChaosBrake

**A fault-injected Automatic Emergency Braking (AEB) system on QNX 8.0 that survives `kill -9` in milliseconds.**

ChaosBrake is a software-defined-vehicle prototype. A simulated car approaches an
obstacle, an AEB process decides when to warn and when to brake, and a Guardian
process restarts the AEB whenever it dies. A fault campaign kills the AEB on purpose
and measures how fast the system recovers. A live web dashboard shows everything.

Category: **Automotive & Mobility**.

> Prototype for the QNX Global Hackathon. The sensor data is simulated and the
> system runs on QEMU. It is not certified and must not be used in a vehicle.

## Results

Measured on QNX 8.0, x86_64, QEMU with KVM (2 vCPUs, 1 GB RAM) on a Linux laptop.

| Measurement | Result |
|---|---|
| Fault campaign: `kill -9` to the AEB | **100 / 100** recoveries |
| Recovery time (detection to AEB accepting messages) | p50 **2.6 ms**, p99 **4.0 ms**, max **4.1 ms** |
| Sensor-to-decision latency (100 Hz sensor) | p50 ~25-30 us, p99 ~50-55 us |
| AEB killed, **no Guardian** | car **collides** (175 of 576 readings lost) |
| AEB killed, **with Guardian** | car stops 8.7 m from the obstacle, 1 reading lost |

The sensor runs every 10 ms. Recovery is always below one sensor period, so killing
the AEB costs at most one reading.

Raw data: [`results/recovery_20261211_134003.txt`](results/recovery_20261211_134003.txt).
Timing measured in a VM is noisier than on real hardware; treat these numbers as
indicative.

## What is new

ChaosBrake is not a new AEB algorithm, and process supervision and fault injection
are not new either. AEB ships in production cars, watchdogs that restart failed
processes are a standard embedded pattern, and ISO 26262 already calls for fault
injection during verification.

What ChaosBrake adds is a way to **ask and answer one question with measurements**:

> If the process that decides to brake dies, does the system recover before the
> next sensor reading arrives?

- **Chaos engineering against a real-time deadline.** Cloud chaos engineering
  checks that a service keeps responding. ChaosBrake checks something stricter:
  that recovery fits inside the control-loop period. Over 100 `kill -9` faults the
  worst case was 4.1 ms against a 10 ms sensor period.
- **Evidence, not a single demo.** Every claim comes from a repeatable campaign
  with a distribution (median, p99, max), plus a controlled comparison: the same
  fault with the Guardian stops the car, without it the car collides.
- **Built on QNX primitives.** Message passing, pulses for death notification,
  fixed real-time priorities, priority inheritance and reconnection by name. The
  recovery path depends on how the microkernel isolates and notifies processes.
- **Open and reproducible.** Anyone with QNX Everywhere can rebuild the system and
  rerun the campaign with one command, then compare their numbers with ours.
- **Observable.** The dashboard places the fault, the gap in sensor readings and
  the recovery on the same timeline, next to what the vehicle did.

## Architecture

```
            QNX 8.0 (QEMU x86_64)                          Linux host
 +----------------------------------------------+     +------------------+
 |  sim ---MsgSend--> aeb (SCHED_FIFO 50)       |     |                  |
 |   |       <--MsgReply-- decision + latency   |     |  dashboard/app.py|
 |   |                                          |     |  (browser UI)    |
 |   +--MsgSend--> telemetry ---UDP/JSON--------+---->|                  |
 |                    ^                         |     +------------------+
 |  guardian (SCHED_FIFO 55)                    |
 |   - posix_spawn(aeb)                         |
 |   - watcher thread: waitpid -> MsgSendPulse  |
 |   - restart + measure recovery --MsgSend-----+
 +----------------------------------------------+
```

| Process | Role |
|---|---|
| `aeb/` | Computes time-to-collision (TTC) and decides CLEAR / WARN / BRAKE. Real-time priority. Holds the brake until the car stops. |
| `sim/` | Simulated vehicle and sensor at 100 Hz, closed loop: it brakes when the AEB says so. Reconnects automatically if the AEB dies. |
| `guardian/` | Launches the AEB, gets notified the instant it dies, restarts it and measures the recovery time. |
| `telemetry/` | Receives samples and events over QNX messages and forwards them as UDP/JSON. The AEB never talks to it. |
| `dashboard/` | Host-side web dashboard: `app.py` (Python standard library only) serves the UI in `dashboard/static/` and streams live state with Server-Sent Events. It shows the AEB state, a road view of the vehicle and obstacle, speed, distance, TTC, latency, Guardian recoveries and per-run statistics. |

More detail: [`docs/architecture.md`](docs/architecture.md),
[`docs/fault-model.md`](docs/fault-model.md), [`docs/protocol.md`](docs/protocol.md).

## How ChaosBrake uses QNX

| QNX feature | Where |
|---|---|
| Native message passing: `name_attach`, `name_open`, `MsgReceive`, `MsgReply`, `MsgSend`, `MsgError` | `common/src/ipc.c` |
| Handling of `_IO_CONNECT` and `_PULSE_CODE_DISCONNECT` in a server loop | `cb_server_receive()` in `common/src/ipc.c` |
| Pulses for asynchronous events (`MsgSendPulse`) | `watcher_thread()` in `guardian/main.c` |
| Process creation with `posix_spawn` and death notification | `start_aeb()` in `guardian/main.c` |
| Fixed-priority real-time scheduling (`SCHED_FIFO`) | `set_realtime_priority()` in `aeb/main.c` and `guardian/main.c` |
| Priority inheritance through message passing (a low-priority server runs at the sender's priority) | `telemetry/main.c` serving `guardian` |
| Cycle-accurate timing with `ClockCycles()` and the system page (`SYSPAGE_ENTRY(qtime)`) | `common/src/timing.c` |
| QNX socket library (`-lsocket`) | `Makefile`, `telemetry/main.c` |
| Cross-compilation with `qcc` for `gcc_ntox86_64` | `Makefile` |
| Target tools: `pidin`, `slay`, `kill` | `scripts/run_campaign.sh`, `scripts/run_all.sh` |

## Why a real-time OS

An AEB has to decide within a bounded time, even when other software misbehaves.
QNX gives three things this prototype relies on:

1. **Isolation.** Each component is a separate process with its own address space.
   A crash in one does not corrupt the others.
2. **Deterministic scheduling.** The AEB and the Guardian run at fixed real-time
   priorities; telemetry and logging never block the braking decision.
3. **Fast, observable recovery.** The microkernel notifies the Guardian when the AEB
   dies, and message passing lets clients reconnect by name within milliseconds.

## Build and run

### Requirements

| | |
|---|---|
| QNX version | QNX SDP 8.0 (QNX Everywhere, non-commercial license) |
| Target | QEMU, x86_64, with KVM |
| Toolchain | `qcc` (GCC 12.2.0), variant `gcc_ntox86_64` |
| Host | Linux x86_64 (developed on Arch Linux; QNX officially supports Ubuntu and RHEL hosts), `bash`, `make`, `ssh`/`scp`, Python 3.8+ |

### 1. Create and boot the QNX target

```bash
source ~/qnx800/qnxsdp-env.sh
mkdir -p ~/qnxvm && cd ~/qnxvm
mkqnximage --type=qemu --arch=x86_64 --run      # defaults: 2 CPUs, 1 GB RAM, DHCP, sshd
```

The target gets a link-local address (for example `169.254.162.227`). Give the host
bridge an address on the same network after the VM boots:

```bash
sudo ip addr add 169.254.19.1/16 dev br0
```

If your host runs a firewall, allow UDP port 5005 on `br0` only, so telemetry can
reach the dashboard.

### 2. Build

```bash
./scripts/build.sh          # cross-compiles everything with qcc into build/
```

Set the target address if it differs from the default in `scripts/env.sh`:

```bash
export QNX_TARGET_IP=169.254.162.227
```

### 3. Deploy and run

```bash
./scripts/deploy.sh                          # stop running processes, copy binaries to /tmp
python3 dashboard/app.py                     # in another terminal; open http://127.0.0.1:8080

./scripts/run_all.sh                         # normal run
./scripts/run_all.sh --fault                 # kill -9 the AEB at t=4 s, Guardian recovers
./scripts/run_all.sh --fault --no-guardian   # same fault without Guardian: collision
```

### 4. Fault campaign

```bash
./scripts/run_campaign.sh 100     # kills the AEB 100 times, writes results/recovery_*.txt
```

### 5. Unit test (host)

```bash
gcc -std=gnu11 -Wall -Wextra -Icommon/include -Iaeb tests/test_aeb.c aeb/aeb_logic.c -o /tmp/test_aeb && /tmp/test_aeb
```

## Scenario parameters

Vehicle at 50 km/h, obstacle 80 m ahead, sensor at 100 Hz. WARN when TTC is at most
2.5 s, BRAKE when TTC is at most 1.5 s, braking at 8 m/s^2. The obstacle is static.

## Known limitations

- Sensor data is simulated; there is no radar, camera or CAN input.
- Timing is measured inside a VM.
- The Guardian detects a **dead** AEB, not a **frozen** one (for example `SIGSTOP`).
  A heartbeat-based check is future work.
- After a restart the new AEB starts without the brake latch; the simulated actuator
  keeps the last brake command.
- Not certified to any functional-safety standard.

## From prototype to production

- Run on real hardware (Raspberry Pi 5 or an automotive SoC) and re-measure.
- Read real sensors over CAN or Ethernet instead of the simulator.
- Reserve CPU for the AEB with QNX adaptive partitioning.
- Add heartbeat-based freeze detection and a safe-state output to the actuator.
- Build a boot image so the system starts at power-on.

## Development notes

This project was built during the QNX Global Hackathon 2026 (repository created on
November 12, 2026). I used Kiro, an AI assistant, as a tutor and pair programmer.
It explained the QNX APIs, proposed the architecture, the message formats and the
simulation model, and suggested code that I typed, compiled, debugged and tested
myself on QNX 8.0 in QEMU. Later in the project Kiro also made direct changes:
translating comments and logs to English, writing the documentation drafts and
building the web dashboard. All measurements in this repository come from runs on
my own QNX target. The project idea, the decisions and the testing are my own.

## License

MIT. See [LICENSE](LICENSE).
