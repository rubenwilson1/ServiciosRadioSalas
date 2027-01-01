# Salas de Servicios de Radio

Diseño v0.9, 31 de diciembre de 2026.

Nota del 1 de enero de 2027: la plataforma se llama **Servicios de Radio Talk**.
Este documento se conserva con el nombre con el que se escribió.

## Lo que pediste

Una plataforma de audio por salas: lo mejor de Jitsi, que para ti es el generador de enlaces; una aplicación cliente y otra servidor; el audio moldeado a tu gusto; salas privadas y públicas; todo en C++; audio en MP3; ultra baja latencia; sin límite. Quien no instala la aplicación entra por la web con un enlace generado, y desde la aplicación se entra a las salas sin ver ni usar enlace. Empezar ya, pero sin usarla en la Parranda.

## Qué se toma de Jitsi y qué no

Se toma lo que hace útil a Jitsi: crear una sala y compartirla con una dirección, salas públicas y privadas, moderación de quien la crea, y que el invitado entre sin instalar nada.

No se toma su tecnología. Jitsi va por WebRTC con Opus y su servidor está en Java. Tú quieres C++ y MP3, y eso manda.

## Las tres piezas

1. Servidor, en Linux y en C++, un solo programa. Guarda las salas, reparte el audio, comprueba los enlaces y sirve la página del invitado.
2. Aplicación de Windows, en C++ con wxWidgets y accesible con NVDA, como el Broadcaster. Lista de salas, entrar por código, crear sala, invitar con enlace, moderar, elegir dispositivos y volumen por persona.
3. Página web del invitado. Abre el enlace, escribe su nombre y entra. No instala nada.

## Salas públicas y privadas

Una sala pública sale en el directorio de la aplicación y se entra escribiendo su nombre o su código, sin enlace. Solo la crea quien tiene permiso del administrador para crear salas.

Una sala privada no la ve ningún usuario, ni desde la aplicación ni desde la web: solo el administrador. Él entra en todas. Si un usuario quiere una sala privada, la pide desde la aplicación y la sala no existe hasta que el administrador la aprueba; a partir de ahí la ve y entra en ella su dueño y el administrador, y nadie más.

Los códigos no llevan caracteres que se confunden al dictar: nada de cero y O, uno, l e I, ni cinco y S.

## Cuentas

No hay registro libre. Las cuentas las da de alta el administrador.

Al darla de alta, la cuenta queda pendiente y se genera un enlace de activación que se manda al correo del usuario. Hasta que el usuario lo abre, o hasta que el administrador cambia su estado a activada, la cuenta no sirve para entrar.

Cada cuenta tiene dos permisos que decide el administrador: si puede crear salas y si es administrador.

## Quién ve a quién

Dentro de la plataforma, un usuario solo ve a las personas que están en su misma sala, y solo puede mirar los niveles de audio de su sala. El administrador ve a todo el mundo y en qué sala está cada uno.

## Archivos

Se pueden enviar archivos a la sala o a un usuario concreto, con las mismas reglas que el chat: solo entre cuentas registradas.

Los archivos van por trozos, no de una pieza: el emisor abre el envío, manda trozos y lo cierra. Así caben audios enteros y el servidor no se atasca. Probado con 400 KB y con 900 KB de punta a punta.

Cada cuenta tiene su cuota, 20 MB por defecto, y el administrador la cambia en megas. El consumo se descuenta al cerrar el envío y queda guardado con la cuenta.

Si el destinatario está desconectado, el mensaje o el archivo se guarda en el servidor y se entrega cuando entra, una sola vez. La cola está en disco: sobrevive a un reinicio del servidor.

## El invitado web

Decidido: desde la web se entra a la sala con el enlace, y se puede hablar y escuchar desde el navegador. No se obliga a nadie a descargar nada; la aplicación se ofrece como opción. Todo tiene que ser accesible con NVDA.

Cómo se hace: el navegador usa WebRTC, que es lo que hablan todos, y el servidor traduce en el borde entre WebRTC y el audio de la sala (PCM o MP3). El usuario no nota nada; para él es una página con su nombre, un botón de hablar y la lista de quienes están.

Lo accesible se cuida como en sus programas: botones y campos normales, etiquetas que NVDA lea, el foco donde toca, sin trampas de teclado y sin avisos que no hagan falta.

Esto añade una pieza al servidor que todavía no existe: la puerta WebRTC. Es la siguiente después de la aplicación de Windows.

## Chat

Hay chat en la plataforma, de dos clases:

- Chat público de la sala: escribe cualquiera que esté dentro y lo leen todos los de la sala.
- Chat privado entre usuarios: va de una cuenta a otra, aunque estén en salas distintas. Solo entre usuarios registrados.

El chat viaja por el mismo canal de control que las órdenes, así que no necesita otro puerto ni otro servidor.

## El generador de enlaces, ya empezado

Produce direcciones con esta forma:

https://salas.serviciosderadio.com/s/nombre-de-la-sala?t=...

Cada enlace sale de dos formas: la web, que empieza por https, y la de la aplicación, que empieza por salas://. La web funciona siempre y no obliga a instalar nada: se entra, se habla y se escucha desde el navegador. Descargar la aplicación se ofrece como opción, para quien la quiera; y si la tiene instalada, el enlace puede abrirla directamente.

El enlace lleva dentro la sala, el rol de quien entra (invitado, moderador u oyente), la caducidad y un sello que el servidor comprueba sin necesidad de base de datos.

La caducidad por defecto es de 24 horas. Se puede pedir 1 hora, 7 días o sin caducidad. Un enlace concreto se puede revocar.

Está hecho y probado hoy: 20 pruebas, entre ellas la comprobación del sello contra el estándar (RFC 4231). Falta la parte web que reparte esos enlaces.

## El audio

Has dicho que probemos con PCM, y me parece bien: es el que menos latencia añade y el que ya conoces.

Las salas van en estéreo, como has pedido. La sala lleva dos códecs, elegibles por sala:

- PCM, sin comprimir: 16 o 48 kHz, en estéreo por defecto y en mono como opción para conexiones flojas, con paquetes de 20 milisegundos. Añade muy poca latencia y el servidor mezcla sin decodificar nada.
- MP3: de 8 a 320 kbps, el mismo del Broadcaster. Ahorra ancho de banda y en tus PCs va sin microcortes.

Lo que cuesta cada uno por oyente, contando que cada uno recibe la mezcla:

- PCM 16 kHz estéreo, el valor por defecto: 512 kbps.
- PCM 16 kHz mono: 256 kbps.
- PCM 48 kHz estéreo: 1.536 kbps.
- PCM 48 kHz mono: 768 kbps.
- MP3 a 32 kbps: 32 kbps.

Con diez personas en una sala a 16 kHz estéreo, el servidor mueve unos 5 Mbps de subida y otros tantos de bajada. En mono serían 2,5. El MP3 a 32 kbps se queda en 320 kbps. Un VPS normal aguanta varias salas en estéreo; a 48 kHz estéreo se va a 15 Mbps por sala de diez, y eso ya pide una máquina con buena conexión.

En una sala, cada persona manda un solo flujo y el servidor mezcla. Cada uno recibe una sola mezcla, así que el que escucha gasta lo mismo con dos personas que con veinte.

Lo que ya sabemos del Broadcaster: el PCM iba bien, pero con las horas aparecían microcortes en algunos PCs y por eso lo cambiamos a MP3 el 19 de diciembre. Aquí lo atacamos de otra forma: el búfer crece solo cuando hay pérdidas y el hueco de un paquete que falta se rellena con un fundido corto, en vez de un búfer fijo que se queda corto. Así el PCM debería aguantar sin los cortes de entonces.

La prueba de la fase 1 va justo a eso: la misma sala con PCM y con MP3, en tus PCs, comparando latencia, cortes, CPU y ancho de banda en una sesión larga. Te paso el registro para que lo mires como el del Broadcaster.

El PCM no cambia lo del invitado web: un navegador tampoco recibe PCM suelto por UDP. Esa decisión sigue abierta y no depende del códec que usemos entre aplicaciones.

## Cliente para Android

Pedido también: aplicación para Android con las mismas funciones (cuentas, salas públicas y privadas, enlace, chat, archivos) y accesible con TalkBack.

Cómo se plantea: la interfaz en Kotlin con controles nativos de Android, que son los que TalkBack lee bien; el audio con las piezas del sistema (AudioRecord y Oboe) y el mismo protocolo del servidor, compartiendo el núcleo en C++ por JNI. El enlace salas:// abre la aplicación igual que en Windows.

Orden: primero el instalador de Windows, después Android.

## Moderación y administración

Quien crea la sala manda en ella: silenciar, expulsar, nombrar moderador y cerrar.

Tú, como administrador, entras y moderas cualquier sala, igual que en el chat de las emisoras.

## Qué significa "sin límite"

Sin cupos puestos por el programa: nadie se queda fuera por un número que hayamos decidido antes. El límite real es la máquina: cada oyente recibe una mezcla de unos 32 a 48 kbps en mono, y el servidor decodifica y vuelve a codificar una vez por persona. Un VPS normal aguanta bien decenas de personas repartidas en salas.

Para dimensionarlo necesito un número orientativo tuyo: cuánta gente quieres que quepa a la vez en una sala.

## Cómo encaja con lo demás

El chat de las emisoras que planeamos el 18 de diciembre (puerto 9000) y esta plataforma comparten lo mismo: salas, cuentas y servidor. Propongo un solo servicio, que se llame Salas, con salas de texto y salas de audio. El chat que ya planeamos sería una sala de texto de cada emisora.

## Decisiones que son tuyas

1. Voz del invitado web: ya decidido, entra y habla desde el navegador con WebRTC en el borde y traducción en el servidor.
2. Un solo servicio Salas con el chat de las emisoras, o dos servicios separados.
3. Dominio y máquina: salas.serviciosderadio.com en un VPS nuevo, como hicimos con Broadcaster Cloud, o en el VPS de pruebas.
4. Salas públicas: directorio abierto a cualquiera que tenga la aplicación, o solo cuentas de tus emisoras y clientes.
5. Invitado web: entra directo con su nombre, o espera a que el moderador lo acepte. Propongo directo en las públicas y espera en las privadas.
6. Cuánta gente a la vez por sala, orientativo, para dimensionar el VPS.
7. Audio a tu gusto: qué quieres que suene. ¿Compresor y puerta como el Procesador de Servicios de Radio, en cada cliente, o procesado en el servidor?
8. Caducidad por defecto de los enlaces: 24 horas, salvo que digas otra cosa.

## Plan por fases

- Fase 0, hecha: diseño y generador de enlaces con sus pruebas.
- Fase 1, empezada: el servidor de salas ya funciona con PCM de 16 y de 48 kHz, salas públicas y privadas, códigos, enlaces y moderación. Falta el códec MP3, la aplicación de Windows y la prueba comparativa en tus PCs.
- Fase 2: web del invitado con enlace.
- Fase 3: panel de administración, cuentas y límites.
- Fase 4: unir el chat de las emisoras, si dices que sí.

## Estado de la fase 1, hoy

El servidor está hecho y probado: 74 pruebas generales, 9 de archivos y cola, y 20 del generador de enlaces, todas en verde. Las salas van en estéreo y cada canal se mezcla por su lado, comprobado con dos tonos distintos a izquierda y derecha. Habla con la aplicación por dos puertos, uno de control y otro de audio, y el protocolo está escrito en el documento de protocolo para poder construir el cliente sin adivinar.

Lo que ya hace: cuentas con alta, activación por enlace y permisos; salas públicas y privadas con la regla de aprobación; chat público y privado; archivos por trozos con cuota y entrega diferida; mezclar el audio de todos menos el propio, silenciar, devolver la voz, expulsar, nombrar moderadores, decir quién habla con su nivel, listar salas y dar el ancho de banda que consume cada una.

Lo que se midió en la prueba de diez personas en una misma sala, tres segundos: todos recibieron el audio y el servidor gastó una décima de segundo de procesador, un cuatro por ciento. La máquina no es el problema; el ancho de banda sí, y por eso el valor por defecto es 16 kHz, ahora en estéreo.

Medición de la comparación, en una sala de dos personas durante tres segundos: el MP3 movió 11.367 bytes y el PCM a 16 kHz estéreo habría movido 192.000, unas diecisiete veces más. En calidad, un tono de 2.000 llegó a 2.143 en MP3 y otro de 1.000 llegó a 1.053: se nota el códec, poco para voz.

Lo que falta en la fase 1: la aplicación de Windows con su instalador y la prueba en tus PCs.

Las salas también se guardan en disco: un reinicio ya no las borra, y sus códigos y dueños siguen valiendo.

Del cliente hay hecho el núcleo: conectar, entrar, crear y listar salas, unirse, mandar y recibir audio, chat y archivos por trozos. Está probado contra el servidor con dos clientes a la vez: cada uno oye al otro y el chat llega. Es la pieza que usará la aplicación de Windows; la interfaz con wxWidgets, el instalador y el actualizador van encima. La aplicación llevará la misma interfaz accesible que el Broadcaster y un selector de sala con el nivel de cada persona, para que NVDA diga quién habla.

Nada de esto toca la Parranda ni los servicios que están en el aire. Se construye aparte y no se reinicia nada.

## Lo que tendrás que probar tú

Yo no puedo probar micrófonos, NVDA ni la red de tu casa. En la fase 1 te paso un instalador y lo pruebas con dos PCs, como hicimos con el Broadcaster.

## Dónde está lo hecho

El generador de enlaces está en el proyecto `salas-enlaces`: un archivo de C++ sin dependencias, su Makefile, las 20 pruebas y este documento. Se compila y se prueba con `make pruebas`. Cuando montemos el repositorio del proyecto, va ahí.
