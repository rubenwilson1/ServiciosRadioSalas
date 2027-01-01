#!/usr/bin/env bash
# Instalador del servidor de Servicios de Radio Talk en una VPS Linux.
#
#   sudo ./instalar.sh              instala o actualiza
#   sudo ./instalar.sh --compilar   compila desde el codigo que va en el paquete
#
# Deja el servidor como servicio del sistema (systemd), arrancado y con
# autoarranque. No toca los datos ni las claves si ya existen: se puede volver a
# ejecutar para actualizar.
set -euo pipefail

USUARIO="sdr-talk"
DESTINO="/opt/servicios-de-radio-talk"
DATOS="/var/lib/sdr-talk"
CONF="/etc/sdr-talk"
SERVICIO="sdr-talk"
BINARIO="ServiciosDeRadioTalk-servidor"

AQUI="$(cd "$(dirname "$0")" && pwd)"

if [ "$(id -u)" -ne 0 ]; then
    echo "Hay que ejecutarlo como root."
    echo "Prueba:  sudo ./instalar.sh"
    exit 1
fi

# Valores por defecto; si hay un servidor.conf al lado, manda el fichero.
PUERTO_CONTROL=9444
PUERTO_AUDIO=9445
PUERTO_WEB=9446
BASE_URL="https://talk.serviciosderadio.com"
MAXIMO_POR_SALA=32
# Carpeta de letsencrypt con el certificado de la web. Vacia = la web va sin
# https (solo http, para pruebas dentro de la propia maquina).
CERT_ORIGEN=""
if [ -f "$AQUI/servidor.conf" ]; then
    # shellcheck disable=SC1090
    . "$AQUI/servidor.conf"
fi

COMPILAR=0
for argumento in "$@"; do
    case "$argumento" in
        --compilar) COMPILAR=1 ;;
        *) echo "Opcion desconocida: $argumento"; exit 2 ;;
    esac
done

echo "1. Comprobando el sistema"
if ! command -v systemctl >/dev/null 2>&1; then
    echo "   Esta VPS no usa systemd; este instalador necesita systemd."
    exit 1
fi
echo "   systemd: si"

echo "2. Usuario y carpetas"
if ! id "$USUARIO" >/dev/null 2>&1; then
    useradd --system --home-dir "$DATOS" --shell /usr/sbin/nologin "$USUARIO"
    echo "   usuario $USUARIO creado"
else
    echo "   usuario $USUARIO ya existe"
fi
mkdir -p "$DESTINO" "$DATOS/spool" "$CONF"
chown -R "$USUARIO":"$USUARIO" "$DATOS"
chmod 750 "$DATOS"
chown root:"$USUARIO" "$CONF"
chmod 750 "$CONF"

echo "3. Programa"
# El MP3 del servidor necesita libmp3lame: sin ella no compila ni arranca.
if ! ldconfig -p 2>/dev/null | grep -q "libmp3lame.so.0"; then
    echo "   Falta libmp3lame. Intentando instalarla..."
    if command -v apt-get >/dev/null 2>&1; then
        apt-get update -qq && apt-get install -y libmp3lame0
    else
        echo "   Instala libmp3lame a mano (paquete libmp3lame0 en Debian y Ubuntu)."
        exit 1
    fi
fi
if [ "$COMPILAR" -eq 1 ]; then
    if ! command -v g++ >/dev/null 2>&1; then
        echo "   Falta g++. En Debian o Ubuntu:  apt install -y g++ make libmp3lame-dev"
        exit 1
    fi
    if [ ! -f "$AQUI/src/servidor.cpp" ]; then
        echo "   No encuentro src/servidor.cpp al lado del instalador."
        exit 1
    fi
    ( cd "$AQUI" && make srsalas-servidor )
    install -m 0755 "$AQUI/srsalas-servidor" "$DESTINO/$BINARIO"
    echo "   compilado e instalado en $DESTINO/$BINARIO"
else
    if [ ! -f "$AQUI/$BINARIO" ]; then
        echo "   No encuentro $BINARIO al lado del instalador."
        echo "   O falta el fichero o hay que compilar:  sudo ./instalar.sh --compilar"
        exit 1
    fi
    install -m 0755 "$AQUI/$BINARIO" "$DESTINO/$BINARIO"
    echo "   instalado en $DESTINO/$BINARIO"
fi

if ! ldd "$DESTINO/$BINARIO" 2>/dev/null | grep -q "libmp3lame"; then
    echo "   (este binario va sin MP3)"
fi

echo "4. Claves (solo se crean la primera vez)"
if [ ! -f "$CONF/clave-enlaces" ]; then
    ( umask 077; head -c 48 /dev/urandom | base64 | tr -d '\n' > "$CONF/clave-enlaces" )
    echo "   clave de los enlaces creada"
else
    echo "   clave de los enlaces ya estaba"
fi
if [ ! -f "$CONF/clave-administracion" ]; then
    ( umask 077; head -c 24 /dev/urandom | base64 | tr -d '\n' > "$CONF/clave-administracion" )
    echo "   clave de administracion del servicio creada"
else
    echo "   clave de administracion ya estaba"
fi
# Las claves las tiene que leer el servicio, que va con su propio usuario:
# root como dueno y el grupo del servicio, sin permiso para nadie mas.
chown root:"$USUARIO" "$CONF/clave-enlaces" "$CONF/clave-administracion"
chmod 640 "$CONF/clave-enlaces" "$CONF/clave-administracion"

if [ ! -f "$CONF/servidor.conf" ]; then
    cat > "$CONF/servidor.conf" <<CONF_FIN
# Configuracion del servidor de Servicios de Radio Talk.
# Para cambiar los puertos: editar este fichero y ejecutar otra vez el instalador.
PUERTO_CONTROL=$PUERTO_CONTROL
PUERTO_AUDIO=$PUERTO_AUDIO
PUERTO_WEB=$PUERTO_WEB
BASE_URL="$BASE_URL"
MAXIMO_POR_SALA=$MAXIMO_POR_SALA
# Carpeta de letsencrypt con fullchain.pem y privkey.pem para servir la web por
# https. Vacia = sin https. Ejemplo:
#   CERT_ORIGEN=/etc/letsencrypt/live/talk.serviciosderadio.com
CERT_ORIGEN="$CERT_ORIGEN"
CONF_FIN
    chmod 644 "$CONF/servidor.conf"
    echo "   configuracion escrita en $CONF/servidor.conf"
else
    # Si ya habia configuracion, manda la suya.
    # shellcheck disable=SC1091
    . "$CONF/servidor.conf"
    echo "   configuracion existente respetada ($CONF/servidor.conf)"
fi

# La web por https: el servicio va con su propio usuario y no puede leer las
# claves de letsencrypt (que son solo de root), asi que se copian a la carpeta
# de configuracion y se le da el grupo del servicio.
EXTRA_WEB=""
if [ -n "$CERT_ORIGEN" ]; then
    if [ ! -f "$CERT_ORIGEN/fullchain.pem" ] || [ ! -f "$CERT_ORIGEN/privkey.pem" ]; then
        echo "   AVISO: no encuentro el certificado en $CERT_ORIGEN; la web ira sin https."
    else
        mkdir -p "$CONF/tls"
        cp -f "$CERT_ORIGEN/fullchain.pem" "$CONF/tls/web-cert.pem"
        cp -f "$CERT_ORIGEN/privkey.pem" "$CONF/tls/web-clave.pem"
        chown -R root:"$USUARIO" "$CONF/tls"
        chmod 640 "$CONF/tls/web-cert.pem" "$CONF/tls/web-clave.pem"
        EXTRA_WEB="--web-cert $CONF/tls/web-cert.pem --web-clave $CONF/tls/web-clave.pem"
        # Cuando certbot renueve, que copie el certificado nuevo y reinicie.
        mkdir -p /etc/letsencrypt/renewal-hooks/deploy
        cat > /etc/letsencrypt/renewal-hooks/deploy/sdr-talk-certificado.sh <<HOOK_FIN
#!/bin/sh
# Copia el certificado renovado y reinicia el servidor de Talk.
set -e
cp -f "$CERT_ORIGEN/fullchain.pem" "$CONF/tls/web-cert.pem"
cp -f "$CERT_ORIGEN/privkey.pem" "$CONF/tls/web-clave.pem"
chown root:"$USUARIO" "$CONF/tls/web-cert.pem" "$CONF/tls/web-clave.pem"
chmod 640 "$CONF/tls/web-cert.pem" "$CONF/tls/web-clave.pem"
systemctl restart $SERVICIO
HOOK_FIN
        chmod 755 /etc/letsencrypt/renewal-hooks/deploy/sdr-talk-certificado.sh
        echo "   web por https con el certificado de $CERT_ORIGEN"
    fi
fi

echo "5. Servicio del sistema"
cat > "/etc/systemd/system/$SERVICIO.service" <<SERVICIO_FIN
[Unit]
Description=Servidor de Servicios de Radio Talk
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=$USUARIO
Group=$USUARIO
WorkingDirectory=$DATOS
ExecStart=$DESTINO/$BINARIO --control $PUERTO_CONTROL --audio $PUERTO_AUDIO --secreto-file $CONF/clave-enlaces --admin-file $CONF/clave-administracion --cuentas-file $DATOS/cuentas.txt --spool $DATOS/spool --log $DATOS/servidor.log --base-url $BASE_URL --maximo-por-sala $MAXIMO_POR_SALA --web $PUERTO_WEB $EXTRA_WEB
Restart=always
RestartSec=3
LimitNOFILE=4096
NoNewPrivileges=true
ProtectSystem=full
ProtectHome=true
PrivateTmp=true
ReadWritePaths=$DATOS
StandardOutput=journal
StandardError=journal

[Install]
WantedBy=multi-user.target
SERVICIO_FIN
systemctl daemon-reload
systemctl enable "$SERVICIO" >/dev/null 2>&1
systemctl restart "$SERVICIO"
sleep 2

echo "6. Comprobacion"
if systemctl is-active --quiet "$SERVICIO"; then
    echo "   el servicio esta funcionando"
else
    echo "   EL SERVICIO NO ARRANCA. Mira el motivo con:"
    echo "   journalctl -u $SERVICIO -n 40 --no-pager"
    exit 1
fi

echo
echo "Servidor de Servicios de Radio Talk instalado."
echo
echo "  Puerto de control (TCP): $PUERTO_CONTROL"
echo "  Puerto de audio (UDP):   $PUERTO_AUDIO"
echo "  Web (TCP):               $PUERTO_WEB  (solo accesible si se abre en el cortafuegos)"
if [ -n "$EXTRA_WEB" ]; then
    echo "  Web por https:           si (certificado de $CERT_ORIGEN)"
else
    echo "  Web por https:           no"
fi
echo "  Datos y cuentas:         $DATOS"
echo "  Configuracion:           $CONF/servidor.conf"
echo
echo "Si la VPS tiene cortafuegos, hay que abrir los dos puertos. Con ufw:"
echo "  ufw allow $PUERTO_CONTROL/tcp"
echo "  ufw allow $PUERTO_AUDIO/udp"
echo "  ufw allow $PUERTO_WEB/tcp     (solo si se quiere la web desde fuera)"
echo
if [ -f "$DATOS/admin-inicial.txt" ]; then
    echo "Cuenta de administrador de este servidor (apuntala):"
    sed 's/^/  /' "$DATOS/admin-inicial.txt"
else
    echo "La cuenta de administrador se crea al arrancar; mira $DATOS/admin-inicial.txt"
fi
echo
echo "Para ver como va:"
echo "  systemctl status $SERVICIO"
echo "  journalctl -u $SERVICIO -f"
