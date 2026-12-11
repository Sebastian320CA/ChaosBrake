#!/bin/bash
# Starts ChaosBrake on the QNX target and runs one scenario.
# Usage: ./scripts/run_all.sh [--fault] [--no-guardian]
#   --fault        kill -9 the AEB at t = 4 s
#   --no-guardian  start the AEB without the Guardian (shows the collision)
set -euo pipefail

FAULT=0
GUARDIAN=1
for arg in "$@"; do
    case "$arg" in
        --fault) FAULT=1 ;;
        --no-guardian) GUARDIAN=0 ;;
        *) echo "Usage: $0 [--fault] [--no-guardian]" >&2; exit 1 ;;
    esac
done

cd "$(dirname "$0")/.."
source scripts/env.sh
TARGET="$QNX_USER@$QNX_TARGET_IP"

# Everything between <<'REMOTE' and REMOTE runs on QNX with /bin/sh.
ssh "$TARGET" "sh -s -- $FAULT $GUARDIAN" <<'REMOTE'
FAULT=$1
GUARDIAN=$2
pids() { pidin 2>/dev/null | grep "$1" | while read pid rest; do echo "$pid"; done; }
stop_all() {
    for p in $(pids tmp/guardian); do kill "$p"; done
    sleep 1
    for n in tmp/aeb tmp/telemetry; do
        for p in $(pids "$n"); do kill "$p"; done
    done
}

stop_all
sleep 1
/tmp/telemetry &
if [ "$GUARDIAN" = 1 ]; then
    /tmp/guardian &
else
    /tmp/aeb &
fi
sleep 2

if [ "$FAULT" = 1 ]; then
    ( sleep 4; set -- $(pids tmp/aeb); kill -9 "$1" ) &
fi

/tmp/sim 1
sleep 1
stop_all
exit 0
REMOTE
