#!/usr/bin/env bash
# Pruebas de archivos por trozos, entrega diferida y cuotas.
set -u
cd "$(dirname "$0")/.."
BIN=./srsalas-servidor
CLI=./pruebas/cliente-falso
CTL=./pruebas/control
CONTROL=19744
AUDIO=19745
SECRETO=$(mktemp); printf 'clave-de-prueba-0123456789abcdef' > "$SECRETO"
CUENTAS=$(mktemp); SPOOL=$(mktemp -d)
LOG=$(mktemp)
fallos=0; total=0
ok()  { total=$((total+1)); echo "  bien  $1"; }
mal() { total=$((total+1)); fallos=$((fallos+1)); echo "  MAL   $1"; }

pkill -f "srsalas-servidor --control $CONTROL" 2>/dev/null
"$BIN" --control $CONTROL --audio $AUDIO --secreto-file "$SECRETO" --admin clave-admin \
    --cuentas-file "$CUENTAS" --spool "$SPOOL" > "$LOG" 2>&1 &
SRV=$!
trap 'kill $SRV 2>/dev/null; rm -rf "$SECRETO" "$CUENTAS" "$SPOOL" "$LOG" /tmp/archivo_prueba.mp3' EXIT
for i in $(seq 1 50); do grep -q escuchando "$LOG" && break; sleep 0.1; done

"$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin" \
    --line "ALTA ana c usuario" --line "ESTADO ana activada" --line "PERMISO ana crear" \
    --line "ALTA beto c usuario" --line "ESTADO beto activada" --esperar 150 > /dev/null

head -c 400000 /dev/urandom > /tmp/archivo_prueba.mp3

echo "1. Archivo por trozos de tamano audio en una sala"
"$CLI" --control 127.0.0.1:$CONTROL --sala fich1 --usuario ana --clave c --crear publica \
    --codec pcm16 --nombre ana --amplitud 200 --segundos 8 \
    --enviar-archivo /tmp/archivo_prueba.mp3 sala > /tmp/a1.txt 2>&1 &
A=$!
sleep 0.5
"$CLI" --control 127.0.0.1:$CONTROL --sala fich1 --usuario beto --clave c --nombre beto \
    --amplitud 200 --segundos 8 > /tmp/b1.txt 2>&1
wait $A
grep -q 'ENVIADO 400000' /tmp/a1.txt && ok "el emisor completa los 400.000 bytes" || mal "envio: $(grep -E 'ENVIADO|ENVIO_ERROR' /tmp/a1.txt)"
grep -q 'ARCHIVO_RECIBIDO .* 400000' /tmp/b1.txt && ok "el receptor recibe los 400.000 bytes" || mal "recepcion: $(grep ARCHIVO_RECIBIDO /tmp/b1.txt)"

echo "2. Archivo a un usuario desconectado"
"$CLI" --control 127.0.0.1:$CONTROL --sala fich2 --usuario ana --clave c --crear publica \
    --codec pcm16 --nombre ana --amplitud 200 --segundos 8 \
    --enviar-archivo /tmp/archivo_prueba.mp3 beto > /tmp/a2.txt 2>&1
grep -q 'ENVIADO 400000' /tmp/a2.txt && ok "se envia estando el otro desconectado" || mal "envio diferido: $(grep -E 'ENVIADO|ENVIO_ERROR' /tmp/a2.txt)"
[ -s "$SPOOL/pendientes/beto.cola" ] && ok "queda guardado en el servidor" || mal "no se guardo en la cola"

echo "3. El servidor se reinicia y la cola sigue"
kill $SRV; sleep 0.5
"$BIN" --control $CONTROL --audio $AUDIO --secreto-file "$SECRETO" --admin clave-admin \
    --cuentas-file "$CUENTAS" --spool "$SPOOL" > "$LOG" 2>&1 &
SRV=$!
for i in $(seq 1 50); do grep -q escuchando "$LOG" && break; sleep 0.1; done

# Las salas se guardan en disco: tras reiniciar siguen estando.
SALAS=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR ana c" --line "LISTAR" --esperar 200)
printf '%s\n' "$SALAS" | grep -q '^SALA fich2 ' && ok "las salas sobreviven al reinicio" || mal "salas tras reinicio: $SALAS"

echo "4. Al entrar, lo recibe entero y una sola vez"
"$CLI" --control 127.0.0.1:$CONTROL --sala fich2 --usuario beto --clave c --nombre beto \
    --amplitud 200 --segundos 8 > /tmp/b2.txt 2>&1
grep -q 'ARCHIVO_RECIBIDO .* 400000' /tmp/b2.txt && ok "lo recibe entero tras el reinicio" || mal "recepcion diferida: $(grep -E 'ARCHIVO_RECIBIDO|RECIBIDO' /tmp/b2.txt | head -2)"
[ -z "$(ls -A "$SPOOL/pendientes" 2>/dev/null)" ] && ok "la cola se vacia" || mal "quedan ficheros en la cola"
"$CLI" --control 127.0.0.1:$CONTROL --sala fich2 --usuario beto --clave c --nombre beto \
    --amplitud 200 --segundos 4 > /tmp/b3.txt 2>&1
grep -q 'ARCHIVO_RECIBIDO' /tmp/b3.txt && mal "se entrega dos veces" || ok "no se entrega dos veces"

echo "5. La cuota frena el envio"
CERO=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin" \
    --line "CUOTA beto 0" --esperar 200)
printf '%s\n' "$CERO" | grep -q '^BIEN cuota beto 0MB' && ok "el administrador deja la cuota a cero" || mal "cuota: $CERO"
SINCUOTA=$("$CLI" --control 127.0.0.1:$CONTROL --sala fich2 --usuario beto --clave c --nombre beto \
    --amplitud 200 --segundos 4 --enviar-archivo /tmp/archivo_prueba.mp3 sala 2>&1)
printf '%s\n' "$SINCUOTA" | grep -qi 'cuota' && ok "sin cuota no se envia" || mal "la cuota no freno: $SINCUOTA"

echo
echo "$((total-fallos)) de $total pruebas bien"
[ "$fallos" -eq 0 ]
