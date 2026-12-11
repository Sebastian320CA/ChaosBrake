#!/bin/bash
# Mata al AEB N veces con kill -9 y resume los tiempos de recuperacion
# que mide el Guardian.
# Uso: ./scripts/run_campaign.sh [N]      (por defecto 20)
set -euo pipefail

N="${1:-20}"
case "$N" in
  ''|*[!0-9]*) echo "N debe ser un numero entero" >&2; exit 1 ;;
esac

cd "$(dirname "$0")/.."
source scripts/env.sh
TARGET="$QNX_USER@$QNX_TARGET_IP"

mkdir -p results
OUT="results/recovery_$(date +%Y%m%d_%H%M%S).txt"
RAW="$(mktemp)"
NUMS="$(mktemp)"
trap 'rm -f "$RAW" "$NUMS"' EXIT

echo "Campania: $N fallos (kill -9 al AEB) en $TARGET"

# --- Parte que se ejecuta DENTRO de QNX ---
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
grep -E "murio|recuperado" /tmp/guardian.log
for p in $(pids tmp/guardian); do kill "$p"; done
sleep 1
for p in $(pids tmp/aeb); do kill "$p"; done
exit 0
REMOTE

# --- Fin de la parte remota ---

sed -n 's/.*recuperado en \([0-9][0-9]*\) us.*/\1/p' "$RAW" | sort -n > "$NUMS"
KILLS=$(grep -c "senal 9" "$RAW" || true)

{
    echo "# ChaosBrake - campania de fallos"
    echo "# fecha: $(date -Iseconds)"
    echo "# objetivo: $TARGET  (QNX 8.0, QEMU/KVM)"
    echo "# fallos pedidos: $N   muertes detectadas (senal 9): $KILLS"
    awk '{ a[NR] = $1 }
         END {
           if (NR == 0) { print "# sin datos"; exit }
           p50 = a[int((NR + 1) / 2)]
           i = int((NR * 99 + 99) / 100)
           if (i > NR) i = NR
           print "# recuperaciones medidas: " NR
           print "# recuperacion us: min=" a[1] " p50=" p50 " p99=" a[i] " max=" a[NR]
         }' "$NUMS"
    echo "# valores ordenados (us):"
    cat "$NUMS"
} | tee "$OUT"
echo "Guardado en $OUT"
