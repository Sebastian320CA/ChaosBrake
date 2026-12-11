#!/bin/bash
# Arranca ChaosBrake en la VM QNX y ejecuta una corrida del escenario.
# Uso: ./scripts/run_all.sh [--fault] [--no-guardian]
#   --fault        mata al AEB con kill -9 a los 4 s
#   --no-guardian  lanza el AEB sin Guardian (para mostrar la colision)
set -euo pipefail

FAULT=0
GUARDIAN=1
for arg in "$@"; do
    case "$arg" in
        --fault) FAULT=1 ;;
        --no-guardian) GUARDIAN=0 ;;
        *) echo "Uso: $0 [--fault] [--no-guardian]" >&2; exit 1 ;;
    esac
done

cd "$(dirname "$0")/.."
source scripts/env.sh
TARGET="$QNX_USER@$QNX_TARGET_IP"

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
