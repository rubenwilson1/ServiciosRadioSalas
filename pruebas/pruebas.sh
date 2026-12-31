#!/usr/bin/env bash
# Pruebas del generador de enlaces de Salas.
set -u
BIN="${BIN:-./srsalas-enlaces}"
SECRETO="$(mktemp)"; printf 'clave-de-prueba-0123456789abcdef' > "$SECRETO"
SECRETO2="$(mktemp)"; printf 'otra-clave-distinta-0123456789abcd' > "$SECRETO2"
AHORA=1798687200   # 2026-12-31 03:20:00 UTC
fallos=0; total=0

ok()   { total=$((total+1)); echo "  bien  $1"; }
mal()  { total=$((total+1)); fallos=$((fallos+1)); echo "  MAL   $1"; }

comprobar() { # nombre, esperado, obtenido
  if [ "$2" = "$3" ]; then ok "$1"; else mal "$1 (esperaba '$2', salio '$3')"; fi
}

echo "1. Crear un enlace de invitado caducable"
SALIDA=$("$BIN" crear --sala danza --rol invitado --caduca 24h --base https://salas.serviciosderadio.com --secreto-file "$SECRETO" --ahora "$AHORA")
ENLACE=$(printf '%s\n' "$SALIDA" | sed -n 's/^enlace: //p')
case "$ENLACE" in
  https://salas.serviciosderadio.com/s/danza?t=*) ok "el enlace tiene la forma esperada" ;;
  *) mal "enlace inesperado: $ENLACE" ;;
esac
printf '%s\n' "$SALIDA" | grep -q '^rol: invitado$' && ok "rol invitado" || mal "rol"
printf '%s\n' "$SALIDA" | grep -q '^caduca: 2027-01-01T03:20:00Z$' && ok "caduca en 24 h" || mal "caducidad: $(printf '%s\n' "$SALIDA" | grep caduca)"

echo "2. Verificar el enlace recien creado"
V=$("$BIN" verificar --url "$ENLACE" --secreto-file "$SECRETO" --ahora "$AHORA")
comprobar "valido" "valido" "$(printf '%s\n' "$V" | head -1)"
comprobar "sala" "sala: danza" "$(printf '%s\n' "$V" | sed -n '2p')"
comprobar "rol" "rol: invitado" "$(printf '%s\n' "$V" | sed -n '3p')"

echo "3. Un enlace caducado no vale"
V=$("$BIN" verificar --url "$ENLACE" --secreto-file "$SECRETO" --ahora $((AHORA+86401))); RC=$?
comprobar "rechazado" "invalido: caducado" "$V"
comprobar "codigo de salida 1" "1" "$RC"

echo "4. Un token manipulado no vale"
TOKEN=${ENLACE#*t=}
ROTO=$(python3 -c "import sys;t=sys.argv[1];i=len(t)-6;c='X' if t[i]!='X' else 'Y';print(t[:i]+c+t[i+1:])" "$TOKEN")
V=$("$BIN" verificar --url "https://x/s/danza?t=$ROTO" --secreto-file "$SECRETO" --ahora "$AHORA")
comprobar "firma rechazada" "invalido: firma" "$V"

echo "5. Con otro secreto no vale"
V=$("$BIN" verificar --url "$ENLACE" --secreto-file "$SECRETO2" --ahora "$AHORA")
comprobar "secreto ajeno rechazado" "invalido: firma" "$V"

echo "6. El enlace de una sala no abre otra"
V=$("$BIN" verificar --url "${ENLACE/danza/otra-sala}" --secreto-file "$SECRETO" --ahora "$AHORA")
comprobar "sala distinta rechazada" "invalido: sala no coincide" "$V"

echo "7. Enlace sin caducidad"
SALIDA=$("$BIN" crear --sala reunion --rol moderador --sin-caducidad --secreto-file "$SECRETO" --ahora "$AHORA")
ENLACE2=$(printf '%s\n' "$SALIDA" | sed -n 's/^enlace: //p')
printf '%s\n' "$SALIDA" | grep -q '^caduca: sin caducidad$' && ok "sin caducidad" || mal "sin caducidad"
V=$("$BIN" verificar --url "$ENLACE2" --secreto-file "$SECRETO" --ahora $((AHORA+31536000)))
comprobar "sigue valido un ano despues" "valido" "$(printf '%s\n' "$V" | head -1)"
comprobar "rol moderador" "rol: moderador" "$(printf '%s\n' "$V" | sed -n '3p')"

echo "8. Salas y roles no validos se rechazan"
"$BIN" crear --sala "Sala Con Espacios" --rol invitado --secreto-file "$SECRETO" >/dev/null 2>&1 && mal "acepto una sala invalida" || ok "sala invalida rechazada"
"$BIN" crear --sala danza --rol jefe --secreto-file "$SECRETO" >/dev/null 2>&1 && mal "acepto un rol invalido" || ok "rol invalido rechazado"

echo "9. Codigos de sala para dictar por voz"
CODES=$("$BIN" codigo; "$BIN" codigo; "$BIN" codigo)
CUENTA=$(printf '%s\n' "$CODES" | wc -l)
comprobar "tres codigos" "3" "$CUENTA"
printf '%s\n' "$CODES" | grep -qE '^[23456789abcdefghjkmnpqrtuvwxyz]{6}$' && ok "alfabeto sin caracteres confundibles" || mal "alfabeto: $CODES"
LARGO=$("$BIN" codigo --longitud 10)
comprobar "longitud configurable" "10" "${#LARGO}"

echo "10. HMAC-SHA256 contra un vector conocido"
# Vector RFC 4231 caso 1: clave 0x0b x20, mensaje "Hi There"
VEC=$(printf '0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b' | tr -d '\n')
printf '%s' "$VEC" >/dev/null
if [ -x ./pruebas/hmac-vector ]; then
  RES=$(./pruebas/hmac-vector)
  comprobar "vector RFC 4231" "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7" "$RES"
else
  echo "  (omitido: falta pruebas/hmac-vector)"
fi

echo
echo "$((total-fallos)) de $total pruebas bien"
rm -f "$SECRETO" "$SECRETO2"
[ "$fallos" -eq 0 ]
