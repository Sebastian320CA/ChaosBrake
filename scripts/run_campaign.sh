#!/bin/bash
# Kills the AEB N times with kill -9 and summarizes the recovery times
# measured by the Guardian.
# Usage: ./scripts/run_campaign.sh [N]      (default 20)
set -euo pipefail

N="${1:-20}"
case "$N" in
    ''|*[!0-9]*) echo "N must be an integer" >&2; exit 1 ;;
esac

cd "$(dirname "$0")/.."
source scripts/env.sh
TARGET="$QNX_USER@$QNX_TARGET_IP"

mkdir -p results
OUT="results/recovery_$(date +%Y%m%d_%H%M%S).txt"
RAW="$(mktemp)"
NUMS="$(mktemp)"
trap 'rm -f "$RAW" "$NUMS"' EXIT

echo "Fault campaign: $N faults (kill -9 to the AEB) on $TARGET"

# --- Runs on QNX ---
ssh "$TARGET" "sh -s -- $N" <<'REMOTE' > "$RAW"
N=$1
pids() {
    pidin 2>/dev/null | grep "$1" | while read pid rest; do echo "$pid"; done
}
for p in $(pids tmp/guardian); do kill "$p"; done
sleep 1
for p in $(pids tmp/aeb); do kill "$p"; done
sleep 1
/tmp/guardian > /tmp/guardian.log 2>&1 &
sleep 2
i=1
while [ "$i" -le "$N" ]; do
    pid=""
    tries=0
    while [ -z "$pid" ] && [ "$tries" -lt 5 ]; do
        set -- $(pids tmp/aeb)
        pid=$1
        tries=$((tries + 1))
    done
    if [ -n "$pid" ]; then
        kill -9 "$pid"
    fi
    sleep 1
    i=$((i + 1))
done
grep -E "died|recovered" /tmp/guardian.log
for p in $(pids tmp/guardian); do kill "$p"; done
sleep 1
for p in $(pids tmp/aeb); do kill "$p"; done
exit 0
REMOTE
# --- End of the remote part ---

sed -n 's/.*recovered in \([0-9][0-9]*\) us.*/\1/p' "$RAW" | sort -n > "$NUMS"
KILLS=$(grep -c "signal 9" "$RAW" || true)

{
    echo "# ChaosBrake - fault campaign"
    echo "# date: $(date -Iseconds)"
    echo "# target: $TARGET  (QNX 8.0, QEMU/KVM)"
    echo "# faults requested: $N   deaths detected (signal 9): $KILLS"
    awk '{ a[NR] = $1 }
         END {
           if (NR == 0) { print "# no data"; exit }
           p50 = a[int((NR + 1) / 2)]
           i = int((NR * 99 + 99) / 100)
           if (i > NR) i = NR
           print "# recoveries measured: " NR
           print "# recovery us: min=" a[1] " p50=" p50 " p99=" a[i] " max=" a[NR]
         }' "$NUMS"
    echo "# sorted values (us):"
    cat "$NUMS"
} | tee "$OUT"

echo "Saved to $OUT"
