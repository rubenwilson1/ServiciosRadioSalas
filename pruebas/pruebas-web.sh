#!/usr/bin/env bash
# Pruebas de la pagina del invitado: el saludo WebSocket y el audio de la sala.
set -u
cd "$(dirname "$0")/.."
BIN=./srsalas-servidor
CLI=./pruebas/cliente-falso
CONTROL=19544
AUDIO=19545
WEB=19546
CUENTAS=$(mktemp)
SPOOL=$(mktemp -d)
LOG=$(mktemp)
fallos=0; total=0
ok()  { total=$((total+1)); echo "  bien  $1"; }
mal() { total=$((total+1)); fallos=$((fallos+1)); echo "  MAL   $1"; }

pkill -f 'srsalas-servidor --control 19544' 2>/dev/null
"$BIN" --control $CONTROL --audio $AUDIO --web $WEB --admin clave-web \
    --cuentas-file "$CUENTAS" --spool "$SPOOL" > "$LOG" 2>&1 &
SRV=$!
for i in $(seq 1 50); do grep -q escuchando "$LOG" && break; sleep 0.1; done
trap 'kill $SRV 2>/dev/null; rm -f "$CUENTAS" "$LOG"; rm -rf "$SPOOL"' EXIT

echo "0. La pagina del invitado"
PORTADA=$(curl -sS "http://127.0.0.1:$WEB/sala?sala=web")
printf '%s' "$PORTADA" | grep -q "Esa sala no está" && ok "sin sala, lo dice" || mal "portada sin sala"
SALUD=$(curl -sS "http://127.0.0.1:$WEB/salud")
[ "$SALUD" = "vale" ] && ok "/salud sigue valiendo" || mal "/salud: $SALUD"

CTL=./pruebas/control
ALTAS=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-web" \
    --line "ALTA ana clave-ana administrador" --esperar 200)
TOKEN=$(printf '%s\n' "$ALTAS" | sed -n 's/.*activar?t=//p' | head -1)
"$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ACTIVAR $TOKEN" --esperar 200 > /dev/null
"$CLI" --control 127.0.0.1:$CONTROL --sala web --usuario ana --clave clave-ana --crear publica \
    --codec pcm16 --amplitud 3000 --segundos 4 > /tmp/web-tono.log 2>&1 &
TONO=$!
sleep 1
FORMULARIO=$(curl -sS "http://127.0.0.1:$WEB/sala?sala=web")
printf '%s' "$FORMULARIO" | grep -q 'name="nombre"' && ok "la sala existe y pide el nombre" || mal "formulario: $(printf '%s' "$FORMULARIO" | head -c 200)"
PAGINA=$(curl -sS "http://127.0.0.1:$WEB/sala?sala=web&nombre=Ana")
printf '%s' "$PAGINA" | grep -q "Empezar a escuchar" && ok "la pagina del invitado trae el boton" || mal "pagina del invitado"

SALIDA=$(python3 pruebas/cliente-web.py "127.0.0.1:$WEB" web 2.5)
printf '%s\n' "$SALIDA" | grep -q "TEXTO FORMATO 16000 1" && ok "el invitado recibe el formato de la sala" || mal "formato: $SALIDA"
BYTES=$(printf '%s\n' "$SALIDA" | sed -n 's/^AUDIO \([0-9]*\).*/\1/p')
TRAMAS=$(printf '%s\n' "$SALIDA" | sed -n 's/^AUDIO [0-9]* \([0-9]*\)/\1/p')
if [ "${BYTES:-0}" -gt 20000 ]; then ok "el invitado recibe audio ($BYTES bytes en $TRAMAS tramas)"; else mal "audio escaso: $SALIDA"; fi
if [ "${TRAMAS:-0}" -gt 20 ]; then ok "las tramas llegan seguidas ($TRAMAS)"; else mal "pocas tramas: $SALIDA"; fi

wait $TONO 2>/dev/null
echo
if [ $fallos -eq 0 ]; then
    echo "$total de $total pruebas bien"
    exit 0
fi
echo "$fallos de $total pruebas MAL"
exit 1
