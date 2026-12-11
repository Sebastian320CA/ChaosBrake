#!/bin/bash
# Builds and copies the binaries to the QNX target.
# Usage: ./scripts/deploy.sh
set -euo pipefail

cd "$(dirname "$0")/.."
source scripts/env.sh
TARGET="$QNX_USER@$QNX_TARGET_IP"

make

# QNX does not allow overwriting a running binary: stop the processes first.
# The Guardian goes first, otherwise it would restart the AEB.
ssh "$TARGET" "sh -s" <<'REMOTE'
pids() { pidin 2>/dev/null | grep "$1" | while read pid rest; do echo "$pid"; done; }
for p in $(pids tmp/guardian); do kill "$p"; done
sleep 1
for n in tmp/sim tmp/aeb tmp/telemetry; do
    for p in $(pids "$n"); do kill "$p"; done
done
exit 0
REMOTE

scp build/bin/aeb build/bin/sim build/bin/guardian build/bin/telemetry "$TARGET:/tmp/"
echo "Deployed to $TARGET:/tmp/"
