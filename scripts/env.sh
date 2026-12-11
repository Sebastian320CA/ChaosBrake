#!/bin/bash
# Carga el entorno del QNX SDP 8.0 y los datos del target.
# Uso (en bash):  source scripts/env.sh


SDP="${QNX_SDP:-$HOME/qnx800}"

if [ ! -f "$SDP/qnxsdp-env.sh" ]; then
    echo "No se encontro el SDP en $SDP" >&2
    return 1 2>/dev/null || exit 1
fi

source "$SDP/qnxsdp-env.sh" > /dev/null

export QNX_TARGET_IP="${QNX_TARGET_IP:-169.254.162.227}"
export QNX_USER="${QNX_USER:-qnxuser}"