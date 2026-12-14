#!/bin/sh
# Runs one ChaosBrake scenario directly on the QNX target (no host needed).
# Telemetry goes to 127.0.0.1, so the dashboard can also run on the target:
#     python3 dashboard/app.py        then open http://127.0.0.1:8080
#
# Usage (from a QNX terminal):
#     sh scripts/demo_on_target.sh [normal|fault|no-guardian]
#         normal       normal run with the Guardian (default)
#         fault        kill -9 the AEB at t = 4 s, Guardian recovers it
#         no-guardian  kill -9 the AEB at t = 4 s without the Guardian
# Binaries are taken from $CB_BIN (default /tmp).

MODE="${1:-normal}"
BIN="${CB_BIN:-/tmp}"
PAT="${BIN#/}"          # pidin shows paths without the leading slash

case "$MODE" in
    normal)      FAULT=0; GUARDIAN=1 ;;
    fault)       FAULT=1; GUARDIAN=1 ;;
    no-guardian) FAULT=1; GUARDIAN=0 ;;
    *) echo "Usage: $0 [normal|fault|no-guardian]" >&2; exit 1 ;;
esac

for b in aeb sim guardian telemetry; do
    if [ ! -x "$BIN/$b" ]; then
        echo "Missing $BIN/$b (set CB_BIN to the folder with the binaries)" >&2
        exit 1
    fi
done

pids() { pidin 2>/dev/null | grep "$1" | while read pid rest; do echo "$pid"; done; }
stop_all() {
    for p in $(pids "$PAT/guardian"); do kill "$p"; done
    sleep 1
    for n in "$PAT/aeb" "$PAT/telemetry"; do
        for p in $(pids "$n"); do kill "$p"; done
    done
}

stop_all
sleep 1
"$BIN/telemetry" 127.0.0.1 5005 &
if [ "$GUARDIAN" = 1 ]; then
    "$BIN/guardian" "$BIN/aeb" &
else
    "$BIN/aeb" &
fi
sleep 2

if [ "$FAULT" = 1 ]; then
    ( sleep 4; set -- $(pids "$PAT/aeb"); kill -9 "$1" ) &
fi

"$BIN/sim" 1
sleep 1
stop_all
exit 0
