#!/bin/bash
# Loads the QNX SDP 8.0 environment and the target settings.
# Usage (from bash):  source scripts/env.sh
# Override any value from the environment, for example:
#   QNX_TARGET_IP=169.254.10.20 ./scripts/run_all.sh

SDP="${QNX_SDP:-$HOME/qnx800}"

if [ ! -f "$SDP/qnxsdp-env.sh" ]; then
    echo "QNX SDP not found in $SDP (set QNX_SDP to its location)" >&2
    return 1 2>/dev/null || exit 1
fi

source "$SDP/qnxsdp-env.sh" > /dev/null

export QNX_TARGET_IP="${QNX_TARGET_IP:-169.254.162.227}"
export QNX_USER="${QNX_USER:-qnxuser}"
