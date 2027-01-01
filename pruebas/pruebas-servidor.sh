#!/usr/bin/env bash
# Pruebas del servidor de salas: mezcla, autorizacion, enlaces y codecs.
set -u
cd "$(dirname "$0")/.."
BIN=./srsalas-servidor
CLI=./pruebas/cliente-falso
ENL=./srsalas-enlaces
CTL=./pruebas/control
CONTROL=19444
AUDIO=19445
SECRETO=$(mktemp); printf 'clave-de-prueba-0123456789abcdef' > "$SECRETO"
LOG=$(mktemp)
fallos=0; total=0
ok()  { total=$((total+1)); echo "  bien  $1"; }
mal() { total=$((total+1)); fallos=$((fallos+1)); echo "  MAL   $1"; }
comprobar() { if [ "$2" = "$3" ]; then ok "$1"; else mal "$1 (esperaba '$2', salio '$3')"; fi; }
cerca() { # nombre, esperado, obtenido, margen
  local d=$(( $3 - $2 )); [ $d -lt 0 ] && d=$(( -d ))
  if [ $d -le $4 ]; then ok "$1 ($3)"; else mal "$1 (esperaba ~$2, salio $3)"; fi
}

pkill -f 'srsalas-servidor --control' 2>/dev/null
CUENTAS=$(mktemp)
SPOOL=$(mktemp -d)
"$BIN" --control $CONTROL --audio $AUDIO --web 19446 --secreto-file "$SECRETO" \
    --admin clave-admin-de-prueba --cuentas-file "$CUENTAS" --spool "$SPOOL" > "$LOG" 2>&1 &
SRV=$!
for i in $(seq 1 50); do grep -q escuchando "$LOG" && break; sleep 0.1; done
trap 'kill $SRV 2>/dev/null; rm -f "$SECRETO" "$LOG" "$CUENTAS"; rm -rf "$SPOOL"' EXIT
echo "0. Cuentas: alta, enlace de activacion y estado"
ALTAS=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "ALTA ruben clave-ruben administrador" --line "ALTA locutor clave-locutor usuario" --line "ALTA oyente clave-oyente usuario" --esperar 200)
printf '%s\n' "$ALTAS" | grep -q '^BIEN alta ruben' && ok "el administrador da de alta a ruben" || mal "altas: $ALTAS"
printf '%s\n' "$ALTAS" | grep -q 'pendiente de activar .*activar?t=' && ok "el alta devuelve el enlace de activacion" || mal "sin enlace de activacion: $ALTAS"
grep -q '^ruben ' "$CUENTAS" && ok "las cuentas se guardan en el archivo" || mal "no se guardaron las cuentas"
TOKEN_ALTA=$(printf '%s\n' "$ALTAS" | sed -n 's/.*activar?t=//p' | head -1)
SIN_ACTIVAR=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR ruben clave-ruben" --esperar 200)
printf '%s\n' "$SIN_ACTIVAR" | grep -q 'cuenta-sin-activar' && ok "sin activar, la cuenta no entra" || mal "entro sin activar: $SIN_ACTIVAR"
ACTIVADA=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ACTIVAR $TOKEN_ALTA" --esperar 200)
printf '%s\n' "$ACTIVADA" | grep -q '^BIEN activada ruben' && ok "el enlace del correo activa la cuenta" || mal "activacion: $ACTIVADA"
TOKEN_MALO=$(python3 -c "import sys;t=sys.argv[1];i=len(t)-6;c='X' if t[i]!='X' else 'Y';print(t[:i]+c+t[i+1:])" "$TOKEN_ALTA")
ACTIVACION_FALSA=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ACTIVAR $TOKEN_MALO" --esperar 200)
printf '%s\n' "$ACTIVACION_FALSA" | grep -q 'ERROR token' && ok "un enlace de activacion manipulado no vale" || mal "token falso aceptado"
ENTRADA=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR ruben clave-ruben" --esperar 200)
printf '%s\n' "$ENTRADA" | grep -q '^BIEN ruben administrador' && ok "ya activada, entra" || mal "no entra tras activar: $ENTRADA"
ESTADO=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "ESTADO locutor activada" --line "ESTADO oyente activada" --esperar 200)
printf '%s\n' "$ESTADO" | grep -q '^BIEN estado locutor activada' && ok "el administrador activa sin enlace" || mal "estado: $ESTADO"
printf '%s\n' "$ESTADO" | grep -q '^BIEN estado oyente activada' && ok "activa la segunda cuenta" || mal "estado oyente: $ESTADO"
PERMISO=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "PERMISO locutor crear" --esperar 200)
printf '%s\n' "$PERMISO" | grep -q '^BIEN permiso locutor crear' && ok "el administrador da permiso para crear salas" || mal "permiso: $PERMISO"

echo "0b. El servidor firma los enlaces de invitacion"
ENLACE=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" \
    --line "CREAR privada-enlace privada pcm16" --line "ENLACE privada-enlace invitado 24h" --esperar 200)
printf '%s\n' "$ENLACE" | grep -q '^BIEN enlace .*\/s\/privada-enlace?t=.* salas://sala/privada-enlace?t=' \
    && ok "el servidor da el enlace web y el de la aplicacion" || mal "enlace: $ENLACE"
WEB=$(printf '%s\n' "$ENLACE" | sed -n 's/^BIEN enlace \([^ ]*\) .*/\1/p' | head -1)
TOKEN_ENLACE=$(printf '%s' "$WEB" | sed -n 's/.*?t=//p')
[ -n "$TOKEN_ENLACE" ] && ok "el enlace lleva sello" || mal "el enlace no lleva sello"
ENTRA_ENLACE=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "SALA privada-enlace $TOKEN_ENLACE" --esperar 200)
printf '%s\n' "$ENTRA_ENLACE" | grep -q '^DENTRO privada-enlace' \
    && ok "con el enlace se entra en la sala privada" || mal "no entra con el enlace: $ENTRA_ENLACE"
SIN_PERMISO=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "SALA privada-enlace -" \
    --line "ENLACE privada-enlace invitado 24h" --esperar 200)
printf '%s\n' "$SIN_PERMISO" | grep -q 'ERROR sin-permiso' \
    && ok "sin ser moderador no se generan enlaces" || mal "permiso de enlace: $SIN_PERMISO"

campo() { printf '%s\n' "$1" | sed -n "s/.*$2=\([0-9-]*\).*/\1/p"; }

echo "0c. La web activa la cuenta desde el enlace del correo"
SALUD=$(curl -s http://127.0.0.1:19446/salud)
[ "$SALUD" = "vale" ] && ok "la web responde en /salud" || mal "salud: $SALUD"
ALTA_WEB=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" \
    --line "ALTA web clave-web usuario" --esperar 200)
TOKEN_WEB=$(printf '%s\n' "$ALTA_WEB" | sed -n 's/.*activar?t=//p' | head -1)
SIN_WEB=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR web clave-web" --esperar 200)
printf '%s\n' "$SIN_WEB" | grep -q 'cuenta-sin-activar' && ok "antes del enlace, la cuenta no entra" || mal "entro sin activar: $SIN_WEB"
PAGINA=$(curl -s "http://127.0.0.1:19446/activar?t=$TOKEN_WEB")
printf '%s\n' "$PAGINA" | grep -q 'Cuenta activada' && ok "la página dice que la cuenta quedó activada" || mal "página: $PAGINA"
CON_WEB=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR web clave-web" --esperar 200)
printf '%s\n' "$CON_WEB" | grep -q '^BIEN web' && ok "después del enlace, la cuenta entra" || mal "no entra tras activar: $CON_WEB"
MALA=$(curl -s "http://127.0.0.1:19446/activar?t=inventado")
printf '%s\n' "$MALA" | grep -q 'El enlace no vale' && ok "un enlace inventado no activa nada" || mal "enlace falso: $MALA"

echo "1. Dos personas en una sala: cada una oye a la otra y no a si misma"
"$CLI" --control 127.0.0.1:$CONTROL --sala prueba --usuario ruben --clave clave-ruben --crear publica --codec pcm16 --amplitud 1000 --segundos 2 > /tmp/a.txt 2>&1 &
A=$!
sleep 0.4
"$CLI" --control 127.0.0.1:$CONTROL --sala prueba --amplitud 2000 --segundos 2 > /tmp/b.txt 2>&1
wait $A
RA=$(cat /tmp/a.txt); RB=$(cat /tmp/b.txt)
MA=$(campo "$RA" max); MB=$(campo "$RB" max)
cerca "A recibe a B (2000)" 2000 "${MA:-0}" 3
cerca "B recibe a A (1000)" 1000 "${MB:-0}" 3
[ "${MA:-0}" -lt 2900 ] && ok "A no se oye a si misma" || mal "A se oye a si misma: $MA"
[ "$(campo "$RA" recibidos)" -gt 40 ] && ok "A recibe paquetes ($(campo "$RA" recibidos))" || mal "A casi no recibe"
[ "$(campo "$RB" recibidos)" -gt 40 ] && ok "B recibe paquetes ($(campo "$RB" recibidos))" || mal "B casi no recibe"

echo "2. Una persona sola recibe silencio, no su propio audio"
SOLO=$("$CLI" --control 127.0.0.1:$CONTROL --sala solitaria --usuario ruben --clave clave-ruben --crear publica --codec pcm16 --amplitud 3000 --segundos 1)
comprobar "silencio para el unico" "0" "$(campo "$SOLO" max)"

echo "3. Sala privada con codigo"
CREADA=$("$CLI" --control 127.0.0.1:$CONTROL --sala reunion --usuario ruben --clave clave-ruben --crear privada --codec pcm16 --codigo k7m2pq --secreto k7m2pq --amplitud 500 --segundos 1 2>&1)
printf '%s\n' "$CREADA" | grep -q '^RESULTADO' && ok "el creador entra con su codigo" || mal "el creador no entro: $CREADA"
AJENO=$("$CLI" --control 127.0.0.1:$CONTROL --sala reunion --secreto zzzzzz --codec pcm16 --amplitud 500 --segundos 1)
printf '%s\n' "$AJENO" | grep -q 'no-autorizado' && ok "codigo ajeno rechazado" || mal "codigo ajeno aceptado: $AJENO"
CONCODIGO=$("$CLI" --control 127.0.0.1:$CONTROL --sala reunion --secreto k7m2pq --codec pcm16 --amplitud 500 --segundos 1)
printf '%s\n' "$CONCODIGO" | grep -q 'no-autorizado' && ok "ni con el codigo entra quien no es administrador" || mal "el codigo dejo entrar a un ajeno: $CONCODIGO"

echo "4. Enlace generado por srsalas-enlaces"
SALIDA=$("$ENL" crear --sala reunion --rol invitado --caduca 1h --secreto-file "$SECRETO")
ENLACE=$(printf '%s\n' "$SALIDA" | sed -n 's/^enlace: //p')
TOKEN=${ENLACE#*t=}
PORENLACE=$("$CLI" --control 127.0.0.1:$CONTROL --sala reunion --secreto "$TOKEN" --codec pcm16 --amplitud 500 --segundos 1)
printf '%s\n' "$PORENLACE" | grep -q '^RESULTADO' && ok "el enlace de invitacion abre la sala privada" || mal "el enlace no abrio la privada: $PORENLACE"
FALSO=$(python3 -c "import sys;t=sys.argv[1];i=len(t)-6;c='X' if t[i]!='X' else 'Y';print(t[:i]+c+t[i+1:])" "$TOKEN")
PORFALSO=$("$CLI" --control 127.0.0.1:$CONTROL --sala reunion --secreto "$FALSO" --codec pcm16 --amplitud 500 --segundos 1)
printf '%s\n' "$PORFALSO" | grep -q 'no-autorizado' && ok "enlace manipulado rechazado" || mal "enlace manipulado aceptado"
ADMIN=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "SALA reunion -" --esperar 200)
printf '%s\n' "$ADMIN" | grep -q 'BIEN administrador' && ok "la clave de administracion entra" || mal "admin: $ADMIN"
printf '%s\n' "$ADMIN" | grep -q '^DENTRO reunion' && ok "el administrador entra en la privada" || mal "el administrador no entra: $ADMIN"

echo "5. Codigo de 48 kHz"
A48=$("$CLI" --control 127.0.0.1:$CONTROL --sala alta --usuario ruben --clave clave-ruben --crear publica --codec pcm48 --amplitud 700 --segundos 1 > /tmp/c48.txt 2>&1; cat /tmp/c48.txt)
printf '%s\n' "$A48" | grep -q '^RESULTADO' && ok "sala de 48 kHz funcionando" || mal "48 kHz: $A48"

echo "6. MP3: misma sala, dos tonos distintos"
"$CLI" --control 127.0.0.1:$CONTROL --sala mp3sala --usuario ruben --clave clave-ruben --crear publica --codec mp3 --nombre uno \
    --amplitud 2000 --segundos 3 > /tmp/mp3a.txt 2>&1 &
A=$!
sleep 0.5
"$CLI" --control 127.0.0.1:$CONTROL --sala mp3sala --codec mp3 --nombre dos \
    --amplitud 1000 --segundos 3 > /tmp/mp3b.txt 2>&1
wait $A
RA=$(cat /tmp/mp3a.txt); RB=$(cat /tmp/mp3b.txt)
MA=$(campo "$RA" max); MB=$(campo "$RB" max)
cerca "en MP3, A oye a B (1000)" 1000 "${MA:-0}" 200
cerca "en MP3, B oye a A (2000)" 2000 "${MB:-0}" 300
[ "$(campo "$RB" recibidos)" -gt 40 ] && ok "el MP3 llega ($(campo "$RB" recibidos) paquetes)" || mal "mp3 sin paquetes"
KBS=$(( $(campo "$RB" bytes_rec) / 3 ))
[ "$KBS" -gt 2500 ] && [ "$KBS" -lt 6000 ] && ok "el MP3 gasta unos 32 kbps ($KBS bytes por segundo)" || mal "ancho de banda mp3: $KBS bytes/s"
PCM_BYTES=$(( 512000 / 8 * 3 ))
echo "        comparacion: en 3 s, MP3 mueve $(campo "$RB" bytes_rec) bytes; PCM 16 kHz estereo moveria $PCM_BYTES"

echo "7. Listado y estadisticas por control"
exec 3<>/dev/tcp/127.0.0.1/$CONTROL
printf 'HOLA 1\nLISTAR\nESTADISTICAS\nSALIR\n' >&3
SALIDA_CTRL=$(timeout 3 cat <&3)
exec 3<&-
printf '%s\n' "$SALIDA_CTRL" | grep -q '^SALAS ' && ok "LISTAR responde" || mal "LISTAR: $SALIDA_CTRL"
printf '%s\n' "$SALIDA_CTRL" | grep -q '^SALA prueba publica ' && ok "la sala publica sale en el listado" || mal "listado sin prueba"
printf '%s\n' "$SALIDA_CTRL" | grep -q '^SALA reunion ' && mal "la privada se ve sin ser administrador" || ok "la privada no se ve sin ser administrador"
CTRL_ADMIN=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "LISTAR" --esperar 200)
printf '%s\n' "$CTRL_ADMIN" | grep -q '^SALA reunion privada ' && ok "el administrador si la ve" || mal "el administrador no la ve: $CTRL_ADMIN"
printf '%s\n' "$SALIDA_CTRL" | grep -q 'pcm16 256kbps-por-oyente' && ok "estadisticas dan el ancho de banda" || mal "estadisticas: $SALIDA_CTRL"
printf '%s\n' "$SALIDA_CTRL" | grep -q '^ADIOST' && ok "SALIR cierra" || mal "SALIR no responde"

echo "8. El creador modera: silenciar y devolver"
"$CLI" --control 127.0.0.1:$CONTROL --sala mod1 --usuario ruben --clave clave-ruben --crear publica --nombre jefe --codec pcm16 \
    --amplitud 1000 --segundos 3 --orden "0.5:MODERAR mod1 silenciar hablante" > /tmp/m1a.txt 2>&1 &
A=$!
sleep 0.3
"$CLI" --control 127.0.0.1:$CONTROL --sala mod1 --nombre hablante --codec pcm16 \
    --amplitud 2000 --segundos 3 --retraso 1.2 > /tmp/m1b.txt 2>&1 &
B=$!
wait $A $B
MA=$(campo "$(cat /tmp/m1a.txt)" max)
comprobar "el silenciado no llega a los demas" "0" "${MA:-x}"
grep -q 'ORDEN BIEN silenciar' /tmp/m1a.txt && ok "el moderador recibe BIEN" || mal "moderacion: $(cat /tmp/m1a.txt)"
cerca "el silenciado sigue oyendo" 1000 "$(campo "$(cat /tmp/m1b.txt)" max)" 3

"$CLI" --control 127.0.0.1:$CONTROL --sala mod2 --usuario ruben --clave clave-ruben --crear publica --nombre jefe --codec pcm16 \
    --amplitud 1000 --segundos 3 --orden "0.5:MODERAR mod2 silenciar hablante" \
    --orden "1.6:MODERAR mod2 devolver hablante" > /tmp/m2a.txt 2>&1 &
A=$!
sleep 0.3
"$CLI" --control 127.0.0.1:$CONTROL --sala mod2 --nombre hablante --codec pcm16 \
    --amplitud 2000 --segundos 3 --retraso 1.2 > /tmp/m2b.txt 2>&1 &
B=$!
wait $A $B
cerca "al devolverle la voz vuelve a oirse" 2000 "$(campo "$(cat /tmp/m2a.txt)" max)" 3

echo "9. Expulsar"
"$CLI" --control 127.0.0.1:$CONTROL --sala mod3 --usuario ruben --clave clave-ruben --crear publica --nombre jefe --codec pcm16 \
    --amplitud 800 --segundos 3 --orden "0.5:MODERAR mod3 expulsar hablante" > /tmp/m3a.txt 2>&1 &
A=$!
sleep 0.3
"$CLI" --control 127.0.0.1:$CONTROL --sala mod3 --nombre hablante --codec pcm16 \
    --amplitud 1500 --segundos 3 --retraso 1.2 > /tmp/m3b.txt 2>&1 &
B=$!
wait $A $B
grep -q 'EXPULSADO' /tmp/m3b.txt && ok "el expulsado recibe el aviso" || mal "expulsion: $(cat /tmp/m3b.txt)"

echo "10. Sin permiso no se modera"
"$CLI" --control 127.0.0.1:$CONTROL --sala mod4 --usuario ruben --clave clave-ruben --crear publica --nombre jefe --codec pcm16 \
    --amplitud 800 --segundos 2 > /tmp/m4a.txt 2>&1 &
A=$!
sleep 0.3
"$CLI" --control 127.0.0.1:$CONTROL --sala mod4 --nombre curioso --codec pcm16 \
    --amplitud 900 --segundos 2 --orden "0.5:MODERAR mod4 silenciar jefe" > /tmp/m4b.txt 2>&1 &
B=$!
wait $A $B
grep -q 'ORDEN ERROR sin-permiso' /tmp/m4b.txt && ok "un invitado no puede moderar" || mal "permisos: $(cat /tmp/m4b.txt)"

echo "11. Diez personas en una sala: CPU del servidor y paquetes"
CPU_ANTES=$(awk '{print $14+$15}' /proc/$SRV/stat)
PIDS=""
for i in $(seq 1 10); do
  "$CLI" --control 127.0.0.1:$CONTROL --sala llena --usuario ruben --clave clave-ruben --crear publica --codec pcm16 \
      --amplitud $((100 * i)) --segundos 3 > /tmp/lleno$i.txt 2>&1 &
  PIDS="$PIDS $!"
  sleep 0.1
done
wait $PIDS
CPU_DESPUES=$(awk '{print $14+$15}' /proc/$SRV/stat 2>/dev/null || echo 0)
RECIBIDOS=$(cat /tmp/lleno*.txt | sed -n 's/.*recibidos=\([0-9]*\).*/\1/p' | sort -n | head -1)
TICKS=$((CPU_DESPUES - CPU_ANTES))
[ "${RECIBIDOS:-0}" -gt 100 ] && ok "todos reciben audio (minimo $RECIBIDOS paquetes)" || mal "recibidos: $RECIBIDOS"
echo "        CPU del servidor con 10 en una sala y 3 s: $TICKS ticks de 10 ms"
[ "$TICKS" -lt 300 ] && ok "el servidor va sobrado ($TICKS ticks)" || mal "el servidor se atasca ($TICKS ticks)"

echo "12. Salas en estereo: cada canal por su lado"
"$CLI" --control 127.0.0.1:$CONTROL --sala estereo --usuario ruben --clave clave-ruben --crear publica --codec pcm16e --nombre izq \
    --amplitud 1000 --derecha 2000 --segundos 2 > /tmp/e1.txt 2>&1 &
A=$!
sleep 0.4
"$CLI" --control 127.0.0.1:$CONTROL --sala estereo --codec pcm16e --nombre der \
    --amplitud 3000 --derecha 500 --segundos 2 > /tmp/e2.txt 2>&1
wait $A
RA=$(cat /tmp/e1.txt); RB=$(cat /tmp/e2.txt)
cerca "A recibe la izquierda de B" 3000 "$(campo "$RA" max)" 3
cerca "A recibe la derecha de B" 500 "$(campo "$RA" maxder)" 3
cerca "B recibe la izquierda de A" 1000 "$(campo "$RB" max)" 3
cerca "B recibe la derecha de A" 2000 "$(campo "$RB" maxder)" 3

echo "13. Una sala nueva sale en estereo sin pedirlo"
CREADA_EST=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR ruben clave-ruben" --line "CREAR nueva publica" --line "LISTAR" --esperar 200)
printf '%s\n' "$CREADA_EST" | grep -q '^HECHA nueva -' && ok "se creo la sala nueva" || mal "crear por defecto: $CREADA_EST"
printf '%s\n' "$CREADA_EST" | grep -q '^SALA nueva publica 0 pcm16e' && ok "la sala nueva es pcm16e" || mal "codec por defecto: $CREADA_EST"
ESTEREO=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ESTADISTICAS" --esperar 200)
printf '%s\n' "$ESTEREO" | grep -q '^EST estereo pcm16e 512kbps-por-oyente' && ok "el estereo a 16 kHz son 512 kbps por oyente" || mal "estadisticas estereo: $ESTEREO"

echo "14. Sin cuenta no se crean salas"
SINCUENTA=$("$CLI" --control 127.0.0.1:$CONTROL --sala anonima --crear publica --codec pcm16 --amplitud 500 --segundos 1 2>&1)
printf '%s\n' "$SINCUENTA" | grep -q 'sin-permiso' && ok "un anonimo no crea salas" || mal "anonimo creo sala: $SINCUENTA"

echo "15. Un usuario registrado crea publicas, no privadas"
LOCUTOR=$("$CLI" --control 127.0.0.1:$CONTROL --sala delocutor --usuario locutor --clave clave-locutor --crear publica --codec pcm16e --amplitud 500 --segundos 1 2>&1)
printf '%s\n' "$LOCUTOR" | grep -q '^RESULTADO' && ok "el usuario registrado crea su sala publica" || mal "locutor no crea: $LOCUTOR"
"$CLI" --control 127.0.0.1:$CONTROL --sala privadadelocutor --usuario locutor --clave clave-locutor --crear privada --codec pcm16e --amplitud 500 --segundos 1 > /tmp/pl.txt 2>&1
PEDIDA=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "SOLICITUDES" --esperar 200)
printf '%s\n' "$PEDIDA" | grep -q '^SOLICITUD privadadelocutor locutor' && ok "un usuario pide la privada, no la crea" || mal "privada de usuario: $(cat /tmp/pl.txt) / $PEDIDA"

echo "16. Solo el administrador da de alta"
ALTA_AJENA=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR locutor clave-locutor" --line "ALTA intruso clave-intruso" --esperar 200)
printf '%s\n' "$ALTA_AJENA" | grep -q 'ERROR sin-permiso' && ok "un usuario no da de alta a nadie" || mal "alta ajena: $ALTA_AJENA"
MALA_CLAVE=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR ruben clave-equivocada" --esperar 200)
printf '%s\n' "$MALA_CLAVE" | grep -q 'ERROR credenciales' && ok "clave equivocada rechazada" || mal "credenciales: $MALA_CLAVE"

echo "17. Los usuarios solo se ven dentro de su sala; el administrador ve a todos"
"$CLI" --control 127.0.0.1:$CONTROL --sala vis1 --usuario locutor --clave clave-locutor --crear publica --codec pcm16 --nombre ana --amplitud 500 --segundos 4 --orden "1.2:USUARIOS" > /tmp/v1.txt 2>&1 &
A=$!
sleep 0.4
"$CLI" --control 127.0.0.1:$CONTROL --sala vis2 --usuario locutor --clave clave-locutor --crear publica --codec pcm16 --nombre beto --amplitud 500 --segundos 4 --orden "1.2:USUARIOS" > /tmp/v2.txt 2>&1 &
B=$!
sleep 1.8
TODOS=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "USUARIOS" --esperar 200)
wait $A $B
grep ORDEN /tmp/v1.txt | grep -q 'ORDEN USUARIOS 1 ana' && ok "ana solo se ve a si misma" || mal "vista de ana: $(grep ORDEN /tmp/v1.txt)"
grep ORDEN /tmp/v1.txt | grep -q 'beto' && mal "ana ve a beto, que esta en otra sala" || ok "ana no ve a beto"
grep ORDEN /tmp/v2.txt | grep -q 'ORDEN USUARIOS 1 beto' && ok "beto solo se ve a si mismo" || mal "vista de beto: $(grep ORDEN /tmp/v2.txt)"
printf '%s\n' "$TODOS" | grep -q 'ana:vis1' && printf '%s\n' "$TODOS" | grep -q 'beto:vis2' && ok "el administrador ve a todos con su sala" || mal "vista del administrador: $TODOS"

echo "18. Los niveles de otra sala no se pueden mirar"
"$CLI" --control 127.0.0.1:$CONTROL --sala vis3 --usuario locutor --clave clave-locutor --crear publica --codec pcm16 --nombre carla --amplitud 400 --segundos 2 --orden "0.8:NIVELES vis1" > /tmp/v3.txt 2>&1
grep ORDEN /tmp/v3.txt | grep -q 'sin-permiso' && ok "no se espia el nivel de otra sala" || mal "niveles ajenos: $(grep ORDEN /tmp/v3.txt)"



echo "19. Sala privada pedida por un usuario: el administrador la aprueba"
"$CLI" --control 127.0.0.1:$CONTROL --sala pedida --usuario locutor --clave clave-locutor --crear privada --codec pcm16e --amplitud 500 --segundos 1 > /tmp/p1.txt 2>&1
grep -q 'PENDIENTE' /tmp/p1.txt && ok "la solicitud queda pendiente" || mal "solicitud: $(cat /tmp/p1.txt)"
ANTES=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR locutor clave-locutor" --line "LISTAR" --esperar 200)
printf '%s\n' "$ANTES" | grep -q '^SALA pedida' && mal "la sala pendiente ya se ve" || ok "mientras no se apruebe, no existe para el usuario"
SOLS=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "SOLICITUDES" --line "APROBAR pedida" --esperar 200)
printf '%s\n' "$SOLS" | grep -q '^SOLICITUD pedida locutor' && ok "el administrador ve la solicitud" || mal "solicitudes: $SOLS"
printf '%s\n' "$SOLS" | grep -q '^BIEN aprobada pedida' && ok "el administrador la aprueba" || mal "aprobacion: $SOLS"
DENTRO_DUENO=$("$CLI" --control 127.0.0.1:$CONTROL --sala pedida --usuario locutor --clave clave-locutor --codec pcm16e --amplitud 500 --segundos 1 2>&1)
printf '%s\n' "$DENTRO_DUENO" | grep -q '^RESULTADO' && ok "el dueno entra en su sala privada" || mal "dueno no entra: $DENTRO_DUENO"
AJENO_PRIV=$("$CLI" --control 127.0.0.1:$CONTROL --sala pedida --usuario oyente --clave clave-oyente --codec pcm16e --amplitud 500 --segundos 1 2>&1)
printf '%s\n' "$AJENO_PRIV" | grep -q 'no-autorizado' && ok "otro usuario no entra" || mal "ajeno entro: $AJENO_PRIV"
LISTA_OYENTE=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR oyente clave-oyente" --line "LISTAR" --esperar 200)
printf '%s\n' "$LISTA_OYENTE" | grep -q '^SALA pedida' && mal "otro usuario ve la privada" || ok "otro usuario no la ve"
LISTA_DUENO=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ENTRAR locutor clave-locutor" --line "LISTAR" --esperar 200)
printf '%s\n' "$LISTA_DUENO" | grep -q '^SALA pedida privada' && ok "el dueno si la ve en su lista" || mal "lista del dueno: $LISTA_DUENO"


echo "20. Sin permiso del administrador, el usuario no crea salas"
"$CLI" --control 127.0.0.1:$CONTROL --sala sinpermiso --usuario oyente --clave clave-oyente --crear publica --codec pcm16e --amplitud 400 --segundos 1 > /tmp/sp.txt 2>&1
grep -q 'sin-permiso-crear' /tmp/sp.txt && ok "sin permiso no crea" || mal "creo sin permiso: $(cat /tmp/sp.txt)"
CONCEDER=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "PERMISO oyente crear" --esperar 200)
printf '%s\n' "$CONCEDER" | grep -q '^BIEN permiso oyente crear' && ok "el administrador se lo concede" || mal "conceder: $CONCEDER"
CONPERMISO=$("$CLI" --control 127.0.0.1:$CONTROL --sala conpermiso --usuario oyente --clave clave-oyente --crear publica --codec pcm16e --amplitud 400 --segundos 1 2>&1)
printf '%s\n' "$CONPERMISO" | grep -q '^RESULTADO' && ok "con permiso, crea su sala" || mal "no crea con permiso: $CONPERMISO"
CUENTAS_LISTA=$("$CTL" --control 127.0.0.1:$CONTROL --line "HOLA 1" --line "ADMIN clave-admin-de-prueba" --line "CUENTAS" --esperar 200)
printf '%s\n' "$CUENTAS_LISTA" | grep -q '^CUENTA oyente usuario activada puede-crear' && ok "el listado de cuentas muestra el permiso" || mal "listado: $CUENTAS_LISTA"


echo "21. Chat publico de la sala y chat privado entre usuarios"
"$CLI" --control 127.0.0.1:$CONTROL --sala chat1 --usuario locutor --clave clave-locutor --crear publica --codec pcm16 --nombre ana --amplitud 400 --segundos 3 --orden "1.0:CHAT hola a todos" > /tmp/c1.txt 2>&1 &
A=$!
sleep 0.4
"$CLI" --control 127.0.0.1:$CONTROL --sala chat1 --usuario oyente --clave clave-oyente --nombre beto --amplitud 400 --segundos 3 > /tmp/c2.txt 2>&1
wait $A
grep -q 'RECIBIDO CHAT chat1 ana hola a todos' /tmp/c2.txt && ok "el chat de la sala llega a los demas" || mal "chat de sala: $(cat /tmp/c2.txt)"

"$CLI" --control 127.0.0.1:$CONTROL --sala chat2 --usuario locutor --clave clave-locutor --crear publica --codec pcm16 --nombre ana --amplitud 400 --segundos 3 > /tmp/c3.txt 2>&1 &
A=$!
sleep 0.4
"$CLI" --control 127.0.0.1:$CONTROL --sala chat3 --usuario oyente --clave clave-oyente --crear publica --codec pcm16 --nombre beto --amplitud 400 --segundos 3 --orden "1.0:PRIVADO locutor esto es privado" > /tmp/c4.txt 2>&1
wait $A
grep -q 'RECIBIDO PRIVADO oyente esto es privado' /tmp/c3.txt && ok "el privado llega al usuario aunque este en otra sala" || mal "privado: $(cat /tmp/c3.txt) / $(cat /tmp/c4.txt)"
grep -q 'ORDEN BIEN privado' /tmp/c4.txt && ok "el que escribe recibe confirmacion" || mal "confirmacion privado: $(cat /tmp/c4.txt)"
ANONIMO_PRIV=$("$CLI" --control 127.0.0.1:$CONTROL --sala chat4 --crear publica --codec pcm16 --nombre curioso --amplitud 300 --segundos 1 --orden "0.6:PRIVADO locutor hola" 2>&1)

echo "$((total-fallos)) de $total pruebas bien"
[ "$fallos" -eq 0 ]
