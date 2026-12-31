#!/usr/bin/env bash
# Pruebas del nucleo del cliente (lo que usara la aplicacion de Windows).
set -u
cd "$(dirname "$0")/.."
BIN=./srsalas-servidor
NUC=./pruebas/prueba-nucleo
CTL=./pruebas/control
CONTROL=19844
AUDIO=19845
SECRETO=$(mktemp); printf 'clave-de-prueba-0123456789abcdef' > "$SECRETO"
CUENTAS=$(mktemp); SPOOL=$(mktemp -d); LOG=$(mktemp)
fallos=0; total=0
ok()  { total=$((total+1)); echo "  bien  $1"; }
mal() { total=$((total+1)); fallos=$((fallos+1)); echo "  MAL   $1"; }

pkill -f "srsalas-servidor --control $CONTROL" 2>/dev/null
"$BIN" --control $CONTROL --audio $AUDIO --secreto-file "$SECRETO" --admin k \
    --cuentas-file "$CUENTAS" --spool "$SPOOL" > "$LOG" 2>&1 &
SRV=$!
trap 'kill $SRV 2>/dev/null; rm -rf "$SECRETO" "$CUENTAS" "$SPOOL" "$LOG"' EXIT
for i in $(seq 1 50); do grep -q escuchando "$LOG" && break; sleep 0.1; done

"$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN k" \
    --line "ALTA ana c usuario" --line "ESTADO ana activada" --line "PERMISO ana crear" \
    --line "ALTA beto c usuario" --line "ESTADO beto activada" --esperar 150 > /dev/null

echo "1. El nucleo del cliente: audio y chat"
"$NUC" --control 127.0.0.1:$CONTROL --usuario ana --clave c --sala nucleo --crear \
    --amplitud 2000 --segundos 4 > /tmp/n1.txt 2>&1 &
A=$!
sleep 0.5
"$NUC" --control 127.0.0.1:$CONTROL --usuario beto --clave c --sala nucleo \
    --amplitud 1000 --segundos 4 --chat "hola desde el nucleo" > /tmp/n2.txt 2>&1
wait $A

PICO_A=$(sed -n 's/.*RESULTADO max=\([0-9]*\).*/\1/p' /tmp/n1.txt)
PICO_B=$(sed -n 's/.*RESULTADO max=\([0-9]*\).*/\1/p' /tmp/n2.txt)
[ "${PICO_A:-0}" -gt 900 ] && [ "${PICO_A:-0}" -lt 1100 ] && ok "el cliente oye al otro (${PICO_A})" || mal "audio de ana: $(cat /tmp/n1.txt)"
[ "${PICO_B:-0}" -gt 1800 ] && [ "${PICO_B:-0}" -lt 2200 ] && ok "el otro oye al cliente (${PICO_B})" || mal "audio de beto: $(cat /tmp/n2.txt)"
grep -q 'chat=si' /tmp/n1.txt && ok "el chat de la sala llega al nucleo" || mal "chat: $(cat /tmp/n1.txt)"

echo
echo "$((total-fallos)) de $total pruebas bien"
[ "$fallos" -eq 0 ]
