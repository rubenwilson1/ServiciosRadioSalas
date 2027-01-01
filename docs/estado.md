# Estado de Servicios de Radio Talk

Actualizado el 1 de enero de 2027, versión 0.4.3.

## El nombre

La plataforma se llamaba **Salas** y desde el 1 de enero de 2027 se llama
**Servicios de Radio Talk**. Al renombrar se cuidó no romper nada de lo que ya
está instalado:

- **Datos del servidor**: siguen en `%APPDATA%\Salas`. La aplicación los busca
  ahí a propósito; cambiarlos habría borrado las cuentas, las salas y la clave
  del administrador de quien ya la tenga instalada.
- **Canal de actualización**: sigue en `software/updates/salas/` del hosting,
  porque la 0.2.0 ya publicada consulta esa ruta. El fichero nuevo se llama
  `ServiciosDeRadioTalk-x.y.z.exe`, pero se anuncia desde la misma carpeta.
- **Clave del registro** del canal: `Software\ServiciosDeRadio\Salas`, la misma
  de antes, por el mismo motivo.
- **Esquema de enlace** `salas://`: se conserva en los enlaces que reparte el
  servidor. El instalador todavía no registra ningún esquema, así que el día que
  se registre se puede añadir `talk://` y dejar `salas://` como alias.
- **Instalador**: ahora tiene identidad fija (`AppId`) y carpeta propia
  (`Servicios de Radio\Servicios de Radio Talk`), y al instalar quita la
  carpeta y la entrada de "Aplicaciones instaladas" de la versión anterior, para
  que nadie acabe con dos programas iguales.
- Los nombres internos que empiezan por `srsalas` (binarios de Linux, pruebas)
  se quedan como están: no los ve nadie fuera del repositorio.

## Hecho y funcionando

- **Generador y verificador de enlaces** (`srsalas-enlaces`): enlace firmado
  (HMAC) con sala, rol, caducidad y nonce; no necesita base de datos. Formatos
  web y de aplicación (`salas://`).
- **Servidor** (`srsalas-servidor`): control TCP y audio UDP; mezcla en el
  servidor; PCM 16 kHz y 48 kHz, estéreo; MP3 cuando se compila con libmp3lame.
- **Cuentas**: solo las crea el administrador (`ALTA`), quedan pendientes hasta
  activarlas con el enlace (`ACTIVAR`), permiso por usuario para crear salas,
  cuotas de archivos por usuario.
- **Salas**: públicas y privadas; las privadas solo las ve y entra quien las
  pidió y fue aprobado, o el administrador; invitación por enlace.
- **Chat** de sala y privado entre usuarios registrados.
- **Archivos** entre usuarios y a la sala, por trozos, con cuota; lo que llega
  a alguien desconectado se guarda en disco (`--spool`) y se entrega al entrar.
- **Persistencia**: cuentas y salas en ficheros de texto; cola diferida en
  disco.
- **Aplicación de Windows** (0.4.0): solo cliente. Campos de servidor, usuario y
  contraseña; crear sala, listar, entrar, chat de sala, enviar archivo. Ya no
  lleva el servidor dentro ni tiene el botón "Servidor en este PC": se quitó el
  1 de enero a petición de Rubén, porque el servidor va aparte, en la VPS.
- **Audio en la aplicación** (desde la 0.2.0): micrófono y altavoces por WASAPI
  en modo compartido, con la lista de dispositivos para elegirlos. Se habla con
  Alt+1 (abre y cierra) o con el botón "Micrófono (Alt+1)"; Alt+2 cierra el
  micrófono. El paquete que sale va en el formato de la sala (mono o estéreo, 16
  o 48 kHz) y lo que llega pasa por un búfer que crece cuando hay pérdidas y se
  rellena con silencio en el hueco, en vez de un búfer fijo que se queda corto.
  Quien solo escucha manda un paquete en silencio cada 200 ms para que el
  servidor sepa su dirección y le mande la mezcla.
- **Cuentas desde la aplicación** (desde la 0.2.0): el administrador da de alta
  (la cuenta queda pendiente y se le muestra su enlace de activación para
  copiarlo), activa o deja pendiente, da o quita el permiso para crear salas,
  cambia la cuota y da de baja. Los demás usuarios no ven el botón.
- **Enlace de invitación desde la aplicación** (desde la 0.2.0): el botón pide
  al servidor el enlace de la sala en la que estás (rol y caducidad a elegir) y
  lo enseña en un campo para copiarlo. Lo firma el servidor (`ENLACE` en el
  protocolo), así que la aplicación no guarda el secreto.
- **Instalador** con cliente y servidor, y canal de actualización en el
  registro.
- **Servidor suelto para VPS** (nuevo en 0.3.0): paquete
  `ServiciosDeRadioTalk-servidor-x.y.z-linux-x64.tar.gz` con el servidor
  compilado para Linux, `instalar.sh` (usuario del sistema, carpetas, claves,
  servicio systemd con autoarranque y reinicio, puertos en
  `/etc/sdr-talk/servidor.conf`), `desinstalar.sh` y un README con los pasos.
  Puerto de web reservado para la fase 2: el 9446 (el 8080 no vale en la VPS de
  pruebas, que tiene el 8010-8109 ocupado por Broadcaster Cloud).
- **Web de la fase 2, empezada** (0.4.3): el propio servidor sirve HTTP en el
  puerto de la web (9446). Hoy tiene `/activar?t=...` (activa la cuenta del
  enlace del correo, con página propia), una portada y `/salud` para vigilar el
  servicio. El audio del invitado irá por WebSocket con PCM (decisión del 1 de
  enero), no por WebRTC.
- **Servidor en la VPS de pruebas** (1 de enero): servicio `sdr-talk` en
  38.9.101.176 (`pruebas.serviciosderadio.com`), control TCP 9444 y audio UDP
  9445, con autoarranque. Comprobado desde fuera con dos clientes a la vez.
  La dirección de los enlaces (`BASE_URL`) es ya
  `https://talk.serviciosderadio.com`, el dominio que decidió Rubén el 1 de
  enero; falta el registro A y el certificado para que la web funcione por
  HTTPS.
  El instalador se puede repetir para actualizar sin tocar datos ni claves, y
  tiene `--compilar` para construir desde el código que va en el paquete si el
  binario no arranca en esa VPS. Es la **única** forma de tener el servidor:
  desde la 0.4.0 la aplicación de Windows es solo cliente.
- **Compilación** en GitHub Actions y publicación de la compilación de
  desarrollo en el hosting.

## Lo siguiente, en orden

1. **Probar el audio entre dos PCs**: es lo único que no se puede comprobar
   desde aquí. Ya se pueden crear las dos cuentas desde la aplicación.
2. **Instalar el servidor en una VPS** con el paquete nuevo, cuando Rubén diga
   en cuál. Es lo que hace falta para que la web del invitado y Android tengan
   servidor al que apuntar.
3. **Web**: página de la sala con invitado por WebRTC (entrar, hablar y
   escuchar en el navegador), accesible con NVDA; y el endpoint que activa una
   cuenta desde el enlace del correo (hoy el enlace apunta a
   `https://salas.serviciosderadio.com/activar?t=...`, que no existe).
4. **Cliente Android** con TalkBack, mismas funciones.
5. **Antes de producción**: cambiar el hash de contraseñas (hoy SHA-256 con
   sal) por uno lento tipo PBKDF2; y decidir el despliegue real del servidor
   (hosting compartido no sirve para TCP/UDP arbitrarios: hace falta VPS).

## Detalles que conviene saber

- En Windows el servidor se compila **sin MP3** (`SRSALAS_SIN_MP3`): las salas
  van en PCM. El cliente pide PCM por defecto.
- La clave de administrador de un PC se genera sola la primera vez y se guarda
  en `%APPDATA%\Salas\admin-inicial.txt`. Borrar `cuentas.txt` la regenera y
  pierde las cuentas creadas.
- La carpeta `%APPDATA%\Salas` que usaba el servidor de dentro de la app (hasta
  la 0.3.0) se queda donde está, pero la aplicación ya no la lee.
- El enlace de activación de una cuenta apunta a
  `https://salas.serviciosderadio.com/activar?t=...`, que todavía no existe.
- El canal dev del hosting tiene `Salas-0.1.0.exe` y `Salas-0.2.0.exe`, que ya
  no son las buenas, y no se han podido borrar por FTP; usar siempre la versión
  que diga `version.txt`.
- El audio de la aplicación **no se ha podido probar en un PC de verdad**: se
  ha compilado y las piezas que se pueden probar fuera de Windows (el paquete
  que sale y el búfer de reproducción) tienen sus pruebas en
  `pruebas/prueba-audio.cpp`. Lo que falta por saber es cómo suena y cómo se
  lleva con la tarjeta de cada PC.
- El audio va sin cifrar por UDP, como el resto del protocolo.

## Fallo de conexión de la 0.1.0 de Android (corregido el 1 de enero)

El cliente solo entendía direcciones numéricas: `Cliente::conectar` usaba
`inet_pton`, así que escribir `pruebas.serviciosderadio.com` (lo que trae la
aplicación por defecto) fallaba con «No puedo conectar». Con la IP sí llegaba
a pedir usuario y contraseña.

- `cliente/nucleo.h`: el nombre se resuelve con `getaddrinfo`, para el control
  y para el audio. Vale nombre o IP, en Android y en Windows.
- `src/redes.h`: incluye `<netdb.h>` en Linux y Android.
- Android 0.1.1: la conexión, la entrada en una sala y la creación de salas van
  fuera del hilo de la pantalla, con el aviso «Conectando…». El campo del
  servidor acepta también `host:9444` o un enlace pegado, y se queda con el
  nombre.

## La web del servidor por https (1 de enero)

El certificado de `talk.serviciosderadio.com` se sacó con certbot y el reto de
DNS de cPanel (ganchos `/root/talk-auth.sh` y `/root/talk-clean.sh` en la VPS de
pruebas; la contraseña de cPanel para los ganchos está en
`/root/talk-cpanel.pass`, solo de root, porque la renovación la necesita).
Caduca el 1 de abril de 2027 y certbot renueva solo: el fichero de renovación
guarda los dos ganchos, y el gancho de después de renovar
(`/etc/letsencrypt/renewal-hooks/deploy/sdr-talk-certificado.sh`, lo deja el
instalador) copia el certificado nuevo a `/etc/sdr-talk/tls` y reinicia el
servicio.

- Servidor 0.4.4: opciones `--web-cert` y `--web-clave`, TLS 1.2 o mejor con
  OpenSSL. Sin ellas la web sigue por http, como antes. El binario se compila
  con `make srsalas-servidor TLS=1`; sin `TLS=1` no lleva OpenSSL.
- `servidor.conf`: `CERT_ORIGEN` con la carpeta de letsencrypt. Vacío = sin
  https. El instalador copia `fullchain.pem` y `privkey.pem` a
  `/etc/sdr-talk/tls` (el servicio va con su usuario y no puede leer
  letsencrypt) y monta las dos opciones.
- En la VPS de pruebas: puerto 9446 abierto en ufw, la web responde por
  https con certificado válido, y `BASE_URL` es
  `https://talk.serviciosderadio.com:9446`, que es la dirección que llevan los
  enlaces de activación. Para que sea sin puerto hace falta que nginx haga de
  proxy del nombre `talk` al 9446, y eso está sin decidir.

## La clave de firma de Android (1 de enero)

Hasta la 0.1.1 el APK salía firmado como debug, con una clave distinta en cada
compilación: Android no deja instalar una versión encima de otra firmada con
otra clave, así que cada entrega obligaba a desinstalar.

Ya hay clave de verdad:

- Alias `talk`, RSA 4096, válida 10000 días, DN `CN=Servicios de Radio,
  O=Servicios de Radio, L=Madrid, C=ES`.
- Huella SHA-256 del certificado:
  `D5:AB:5B:FE:4D:5C:28:D3:3E:B0:71:B4:70:11:44:5F:2D:C0:61:3C:6D:74:A1:4B:9B:D2:FB:00:40:6B:63:99`.
- El almacén está en los secretos del repositorio (`ANDROID_KEYSTORE_B64` y
  las contraseñas) y el fichero, fuera del repositorio, en
  `/workspace/llaves-firma/android/servicios-de-radio-talk.jks`. La contraseña
  está en la bóveda, en «Servicios de Radio Talk: clave de firma de Android».
- El APK de publicación se compila con `assembleRelease`; si faltan los
  secretos se compila igual pero firmado como debug, y el trabajo lo dice.
- Primera versión firmada así: la 0.1.2.
