#!/usr/bin/env bash
# Quita el servidor de Servicios de Radio Talk de esta VPS.
# Los datos (cuentas, salas, archivos) NO se borran salvo que se pida.
#
#   sudo ./desinstalar.sh            quita el servicio y el programa; los datos se quedan
#   sudo ./desinstalar.sh --borrar   quita tambien los datos y las claves
set -euo pipefail

USUARIO="sdr-talk"
DESTINO="/opt/servicios-de-radio-talk"
DATOS="/var/lib/sdr-talk"
CONF="/etc/sdr-talk"
SERVICIO="sdr-talk"

if [ "$(id -u)" -ne 0 ]; then
    echo "Hay que ejecutarlo como root."
    echo "Prueba:  sudo ./desinstalar.sh"
    exit 1
fi

BORRAR=0
for argumento in "$@"; do
    case "$argumento" in
        --borrar) BORRAR=1 ;;
        *) echo "Opcion desconocida: $argumento"; exit 2 ;;
    esac
done

echo "1. Parando el servicio"
systemctl stop "$SERVICIO" 2>/dev/null || true
systemctl disable "$SERVICIO" 2>/dev/null || true
rm -f "/etc/systemd/system/$SERVICIO.service"
systemctl daemon-reload
echo "   parado y quitado del arranque"

echo "2. Quitando el programa"
rm -rf "$DESTINO"
echo "   $DESTINO borrado"

if [ "$BORRAR" -eq 1 ]; then
    echo "3. Borrando datos y claves"
    rm -rf "$DATOS" "$CONF"
    if id "$USUARIO" >/dev/null 2>&1; then
        userdel "$USUARIO" 2>/dev/null || true
    fi
    echo "   datos, claves y usuario borrados"
else
    echo "3. Los datos se quedan"
    echo "   cuentas, salas y archivos en $DATOS"
    echo "   claves y configuracion en $CONF"
    echo "   (para borrarlo todo:  sudo ./desinstalar.sh --borrar)"
fi
