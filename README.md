# Servicios de Radio Talk

Servicios de Radio Talk: salas de audio por internet. Se entra desde la web o
desde la aplicación, se habla y se escucha, con chat y envío de archivos. Todo
el núcleo está en C++; el PHP queda solo para la capa web.

La aplicación de Windows es **solo cliente**. El servidor va aparte, en el
paquete para VPS de `servidor-vps/`.

La plataforma se llamó Salas hasta el 1 de enero de 2027. Los nombres internos
que empiezan por `srsalas` y el esquema de enlace `salas://` se conservan: los
leen el servidor, las pruebas y los enlaces ya repartidos.

## Qué hay

- `src/` — servidor de salas y generador de enlaces.
  - `servidor.cpp`: control por TCP (texto), audio por UDP, mezcla en el
    servidor, cuentas, permisos, salas públicas y privadas, chat, archivos con
    cuotas y entrega diferida a quien está desconectado.
  - `srsalas-enlaces.cpp`: crea y verifica los enlaces de invitación sin base
    de datos (el sello se recalcula).
  - `comun.h`: utilidades comunes (SHA-256, HMAC, base64, paquetes).
  - `redes.h`: capa de red para Linux y Windows.
  - `mp3.h` / `mp3-nulo.h`: MP3 con libmp3lame, o sin MP3 en compilaciones que
    no la tienen (Windows va en PCM).
- `cliente/` — aplicación de Windows (solo cliente) con wxWidgets (`app.cpp`)
  sobre el núcleo del cliente (`nucleo.h`), más el actualizador.
  - `audio-wasapi.h`: micrófono y altavoces por WASAPI en modo compartido.
  - `formato-audio.h`: convierte los 20 ms del micrófono al formato de la sala.
  - `cola-audio.h`: búfer de reproducción, que crece cuando hay pérdidas.
- `instalador/` — Inno Setup: instala cliente y servidor y deja el canal de
  actualización en el registro.
- `servidor-vps/` — el servidor suelto para una VPS Linux: `instalar.sh`
  (servicio systemd con autoarranque, puertos configurables), `desinstalar.sh`,
  `servidor.conf` y las instrucciones.
- `pruebas/` — pruebas de enlaces, servidor, archivos, núcleo del cliente y audio.
- `docs/` — diseño (`diseno-v0.9.md`), protocolo (`protocolo.md`) y publicación
  (`publicacion.md`). Estado y siguientes pasos en `docs/estado.md`.

## Compilar en Linux

    make            # servidor, generador de enlaces y pruebas
    make pruebas    # ejecuta las pruebas

## Compilar en Windows

GitHub Actions, workflow `.github/workflows/windows.yml`: wxWidgets por vcpkg
(estático), CMake y el instalador con Inno Setup. El resultado es
`ServiciosDeRadioTalk-x.y.z.exe`, que lleva dentro el cliente
`ServiciosDeRadioTalk.exe`. El servidor no va aquí: se compila en el trabajo
`servidor-linux` y sale como paquete para VPS.

## Ejecutar el servidor a mano

    srsalas-servidor --control 9444 --audio 9445 \
        --cuentas-file cuentas.txt --spool spool --log servidor.log

La primera vez crea la cuenta `admin` y deja su clave en `admin-inicial.txt`,
al lado del fichero de cuentas.

## Publicación

Las compilaciones de desarrollo se publican por FTPS en el hosting, no desde
Actions: ver `docs/publicacion.md`.

## Licencia

Todos los derechos reservados. Ver `LICENSE`.
