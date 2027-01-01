# Servidor de Servicios de Radio Talk en una VPS

Este paquete es el servidor suelto, para instalarlo en una VPS Linux y dejarlo
funcionando como servicio. El servidor que va dentro de la aplicación de Windows
no cambia: ese es para probar en un PC.

Lo que hace falta: una VPS con Linux y systemd (Debian 12 o Ubuntu 24.04 o
posterior), acceso por SSH como root o con `sudo`, y dos puertos libres.

## Instalar

1. Copiar el paquete a la VPS y descomprimirlo. Por ejemplo:

       scp ServiciosDeRadioTalk-servidor-0.3.0-linux-x64.tar.gz root@LA-VPS:/root/
       ssh root@LA-VPS
       mkdir -p /root/talk
       tar -xzf /root/ServiciosDeRadioTalk-servidor-0.3.0-linux-x64.tar.gz -C /root/talk
       cd /root/talk

2. Instalarlo:

       sudo ./instalar.sh

   Si el programa que viene no arranca en esa VPS (por la version de las
   librerias), se compila desde el codigo que va en el paquete:

       sudo ./instalar.sh --compilar

3. Apuntar lo que dice al final: los puertos, la cuenta de administrador
   (`usuario=admin` y su clave) y la ruta de la configuracion.

4. Abrir los puertos en el cortafuegos, si la VPS lo tiene. Con ufw:

       ufw allow 9444/tcp
       ufw allow 9445/udp

   Y en el panel de la VPS (Servarica u otro) abrir tambien esos dos puertos.

## Cambiar los puertos

1. Editar el fichero:

       nano /etc/sdr-talk/servidor.conf

2. Poner los puertos que se quieran en `PUERTO_CONTROL` y `PUERTO_AUDIO`.
3. Volver a ejecutar el instalador para que el servicio los tome:

       sudo ./instalar.sh

Los datos, las claves y las cuentas no se tocan al reinstalar.

## Cambiar el dominio de los enlaces

Los enlaces de invitación a una sala y los de activación de cuentas llevan la
dirección que diga `BASE_URL`. Hoy apunta a `https://salas.serviciosderadio.com`,
que todavía no existe; cuando se decida el dominio definitivo:

1. Crear en el DNS un registro A del dominio (por ejemplo
   `talk.serviciosderadio.com`) apuntando a la IP de la VPS.
2. Editar la dirección:

       nano /etc/sdr-talk/servidor.conf

   y ponerla en `BASE_URL`, entre comillas.
3. Volver a ejecutar el instalador para que el servicio la tome:

       sudo ./instalar.sh

Los enlaces que ya se hayan repartido no se rompen: el sello del enlace no
lleva el dominio dentro, solo la sala, el rol y la caducidad. El dominio nuevo
tiene que tener HTTPS cuando llegue la página web (fase 2, puerto 9446).

## Ver como va

    systemctl status sdr-talk
    journalctl -u sdr-talk -n 50 --no-pager

El registro del propio servidor esta en `/var/lib/sdr-talk/servidor.log`.

## Donde queda todo

| Que | Donde |
| --- | --- |
| Programa | `/opt/servicios-de-radio-talk/ServiciosDeRadioTalk-servidor` |
| Cuentas, salas, cola y registro | `/var/lib/sdr-talk` |
| Claves de enlaces y de administracion | `/etc/sdr-talk` |
| Configuracion (puertos, direccion base) | `/etc/sdr-talk/servidor.conf` |
| Servicio | `/etc/systemd/system/sdr-talk.service` |

## Cuentas

- La cuenta `admin` se crea sola la primera vez. Su clave esta en
  `/var/lib/sdr-talk/admin-inicial.txt` y el instalador la enseña al terminar.
- Las demas cuentas las crea el administrador desde la aplicación de Windows
  (botón "Cuentas"), y quedan pendientes hasta activarlas.
- Si se borra `cuentas.txt` se pierden las cuentas creadas y se genera otra vez
  la de administrador con una clave nueva.

## Quitar el servidor

    sudo ./desinstalar.sh

Los datos se quedan. Para borrarlo todo (cuentas, salas, archivos y claves):

    sudo ./desinstalar.sh --borrar

## Lo que falta

- El panel web y la pagina del invitado (fase 2) iran sobre este mismo servidor,
  con su propio puerto; en `servidor.conf` ya esta reservado `PUERTO_WEB`, que
  todavia no se usa.
- El audio va sin cifrar, igual que en el resto del protocolo.
- La direccion base de los enlaces (`BASE_URL`) tiene que ser el dominio por el
  que se entre a la plataforma; hoy apunta a `https://salas.serviciosderadio.com`
  hasta que se decida el dominio definitivo.
