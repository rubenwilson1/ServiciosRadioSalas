# Protocolo de Servicios de Radio Talk, versión 1

(La plataforma se llamó Salas hasta el 1 de enero de 2027; los nombres de las
órdenes y el esquema `salas://` no cambian.)

Lo que hablan el servidor y la aplicación. Sirve para construir el cliente de Windows y la web del invitado sin tener que adivinar nada.

## Puertos

- Control: TCP, 9444 por defecto.
- Audio: UDP, 9445 por defecto.
- Web: TCP, 9446 reservado para el panel y la página del invitado (fase 2).
  Todavía no se abre. En la VPS de pruebas no se puede usar el 8080 ni nada
  entre 8010 y 8109: ese rango lo reserva Broadcaster Cloud para emisoras
  nuevas.

Los dos se cambian al arrancar el servidor con `--control` y `--audio`.

## Control

Texto UTF-8, una orden por línea terminada en salto de línea. Cada orden recibe una o varias líneas de respuesta. Los campos van separados por un espacio.

### Órdenes

HOLA 1
: Saludo. Responde `BIEN <sesion> <puerto-audio> pcm16e pcm16 pcm48e pcm48`. La sesión es un número que identifica al cliente mientras dure la conexión.

NOMBRE <texto>
: Pone el nombre visible del participante. Responde `BIEN`.

CREAR <sala> <publica|privada> [pcm16e|pcm16|pcm48e|pcm48] [codigo]
: Crea una sala. Sin códec, la sala va en `pcm16e`, 16 kHz en estéreo. Si es privada y no se da código, el servidor genera uno de seis caracteres. Quien la crea queda como moderador. Responde `HECHA <sala> <codigo|->`.

SALA <sala> <codigo|token|->
: Entra en una sala. En una sala pública basta el guion. En una privada se pasa el código o un enlace válido. Responde `DENTRO <sala> <codec> <personas>`, o `ERROR <motivo>`.

LISTAR
: Responde `SALAS <n>` y después una línea por sala: `SALA <nombre> <publica|privada> <personas> <codec>`.

NIVELES <sala>
: Para saber quién habla. Responde una línea por participante, `NIVEL <sesion> <nombre> <nivel 0-32767> [silenciado] [moderador]`, y termina con `FIN`.

MODERAR <sala> <accion> <sesion|nombre>
: Solo para moderadores. Acciones: `silenciar`, `devolver`, `expulsar`, `moderador`, `quitar-moderador`. Responde `BIEN <accion>` o `ERROR sin-permiso`, `ERROR no-esta`, `ERROR accion-desconocida`. Al expulsado se le manda `EXPULSADO <sala>` por su conexión de control.

ESTADISTICAS
: Una línea por sala: `EST <sala> <codec> <kbps>kbps-por-oyente <personas>dentro`, y termina con `FIN`.

ENLACE <sala> <invitado|oyente|moderador> <caducidad>
: Solo el administrador o un moderador de esa sala. El servidor firma el enlace
  con su secreto, así que la aplicación nunca lo ve. La caducidad se escribe
  como `1h`, `24h`, `7d` o `0` (sin caducidad). Responde
  `BIEN enlace <url-web> <url-aplicacion>`, o `ERROR sin-permiso`,
  `ERROR sin-secreto`, `ERROR rol-no-valido`, `ERROR caducidad-no-valida`.

ENTRAR <usuario> <clave>
: Entra con una cuenta registrada. Responde `BIEN <usuario> [administrador]` o `ERROR credenciales`, `ERROR cuenta-sin-activar`.

ALTA <usuario> <clave> [administrador|usuario]
: Solo el administrador. Crea la cuenta pendiente y devuelve el enlace de activación: `BIEN alta <usuario> pendiente de activar <url>`.

ACTIVAR <token>
: Activa la cuenta con el token del enlace del correo. Responde `BIEN activada <usuario>` o `ERROR token`.

ESTADO <usuario> <activada|pendiente>
: Solo el administrador. Cambia el estado de la cuenta.

PERMISO <usuario> <crear|no-crear>
: Solo el administrador. Decide si esa cuenta puede crear salas.

CLAVE <usuario> <clave-nueva>
: Cambia la contraseña de una cuenta. El administrador puede cambiarla a
  cualquiera; cada usuario, la suya. Responde `BIEN clave <usuario>`, o
  `ERROR sin-permiso`, `ERROR no-existe`, `ERROR clave-corta`.

BAJA <usuario>
: Solo el administrador.

CUENTAS
: Solo el administrador. Una línea por cuenta con rol, estado y permiso, y `FIN`.

SOLICITUDES
: Solo el administrador. Las salas privadas pedidas por usuarios, y `FIN`.

APROBAR <sala> / RECHAZAR <sala>
: Solo el administrador. La sala privada pedida pasa a existir, con su dueño, o se descarta.

CHAT <texto>
: Chat de la sala. Llega a todos sus miembros como `CHAT <sala> <nombre> <texto>`.

PRIVADO <usuario> <texto>
: Chat privado entre cuentas, aunque estén en salas distintas. Llega como `PRIVADO <de> <texto>`. Responde `BIEN privado` o `ERROR no-esta`.

USUARIOS
: `USUARIOS <n> <nombre>[,<nombre>...]`. Un usuario solo ve a los de su sala; el administrador los ve a todos con su sala al lado.

SALIR
: Responde `ADIOST` y cierra.

### Errores

`ERROR faltan-datos`, `ERROR sala-no-valida`, `ERROR sala-ya-existe`, `ERROR sala-no-existe`, `ERROR sala-llena`, `ERROR no-autorizado`, `ERROR codec-no-disponible`, `ERROR orden-desconocida`.

## Audio

Cada cliente manda sus paquetes por UDP a `<servidor>:<puerto-audio>`. El servidor comprueba que la sesión existe, que viene de la misma IP que abrió el control y que la sala está activa.

### Cabecera, 16 bytes

1. Bytes 0 a 3: la marca `SRA1`.
2. Byte 4: versión, hoy 1.
3. Byte 5: códec. 1 es PCM 16 kHz mono, 2 es PCM 48 kHz mono, 3 es MP3 (16 kHz estéreo a 32 kbps), 4 es PCM 16 kHz estéreo y 5 es PCM 48 kHz estéreo.
4. Byte 6: reservado para indicadores.
5. Byte 7: reservado.
6. Bytes 8 a 11: número de sesión, entero de 32 bits en orden de bytes little endian.
7. Bytes 12 a 15: número de secuencia, entero de 32 bits. El cliente lo sube en cada paquete; el servidor descarta los repetidos y los viejos. En los paquetes que salen del servidor, este campo lleva el número de tic del servidor, que sirve para detectar huecos.

Después de la cabecera va el audio, siempre 20 milisegundos: 640 bytes en PCM 16 kHz mono, 1.280 en 16 kHz estéreo, 1.920 en 48 kHz mono y 3.840 en 48 kHz estéreo. En estéreo las muestras van entrelazadas, izquierda y derecha.

### Mezcla

Cada persona manda un flujo y recibe una sola mezcla con la suma de los demás, sin su propia voz. En estéreo se mezcla cada canal por separado. El servidor limita la suma para que no sature. Los silenciados no entran en la mezcla. Un participante solo empieza a recibir cuando ha mandado al menos un paquete, porque hasta entonces el servidor no conoce su dirección.

Cada 20 milisegundos el servidor manda un paquete a cada participante, aunque esté en silencio, para que el cliente tenga reloj.

ARCHIVO <nombre> <sala|usuario> <bytes>
: Abre un envío. Comprueba la cuota antes de empezar. Responde `LISTO <id>`. El destinatario recibe `ARCHIVO <de> <nombre> <bytes> <id>`; si está desconectado, se guarda en su cola.

TROZO <id> <base64>
: Un trozo del archivo. Responde `BIEN trozo <bytes recibidos>`. El destinatario recibe `TROZO <id> <base64>`.

FIN <id>
: Cierra el envío, descuenta la cuota y avisa con `FIN <id> <bytes>`. Responde `BIEN archivo <id> <bytes>`.

CUOTA <usuario> <megas>
: Solo el administrador. Fija la cuota de archivos de esa cuenta.

## Entrega diferida

Lo que se manda a un usuario desconectado, mensajes y archivos, se guarda en el servidor y se le entrega al entrar, una sola vez. La cola está en disco y sobrevive a un reinicio.

## Lo que falta en este protocolo

- Cifrado del audio: hoy va en claro por UDP.
- El envío del correo de activación: el servidor devuelve el enlace y quien manda el correo es el portal web.
- Las salas no se guardan en disco: tras reiniciar hay que volver a crearlas. Las cuentas y las colas sí se guardan.
- La web del invitado: usará el mismo control para entrar y un transporte distinto para el audio, porque un navegador no habla UDP suelto.
- En MP3, el paquete lleva lo que salga del codificador en ese tic, que puede ser vacío o un fotograma entero; el cliente tiene que aceptar tamaño variable.
