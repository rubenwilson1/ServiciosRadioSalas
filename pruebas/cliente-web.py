#!/usr/bin/env python3
"""Cliente de prueba de la pagina del invitado.

Habla WebSocket a mano (solo la biblioteca estandar): comprueba el saludo y
cuenta lo que llega, que tiene que ser el audio de la sala en tramas binarias.
Uso: cliente-web.py host:puerto sala segundos
"""
import base64
import hashlib
import os
import socket
import ssl
import sys
import time

GUIA = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def main():
    destino = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1:19546"
    sala = sys.argv[2] if len(sys.argv) > 2 else "web"
    segundos = float(sys.argv[3]) if len(sys.argv) > 3 else 2.0
    host, puerto = destino.rsplit(":", 1)
    conexion = socket.create_connection((host, int(puerto)), timeout=5)
    seguro = len(sys.argv) > 4 and sys.argv[4] in ("tls", "wss")
    if seguro:
        contexto = ssl.create_default_context()
        conexion = contexto.wrap_socket(conexion, server_hostname=host)
    clave = base64.b64encode(os.urandom(16)).decode()
    peticion = (
        "GET /escuchar?sala=%s&nombre=Ana HTTP/1.1\r\n"
        "Host: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
        "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n"
        % (sala, destino, clave)
    )
    conexion.sendall(peticion.encode())
    datos = b""
    while b"\r\n\r\n" not in datos:
        trozo = conexion.recv(4096)
        if not trozo:
            break
        datos += trozo
    cabeza, resto = datos.split(b"\r\n\r\n", 1)
    lineas = cabeza.decode("utf-8", "replace").split("\r\n")
    if not lineas[0].endswith("101 Switching Protocols"):
        print("FALLO saludo: %s" % lineas[0])
        return 1
    esperado = base64.b64encode(
        hashlib.sha1((clave + GUIA).encode()).digest()).decode()
    bueno = False
    for linea in lineas[1:]:
        if linea.lower().startswith("sec-websocket-accept:"):
            bueno = linea.split(":", 1)[1].strip() == esperado
    if not bueno:
        print("FALLO accept")
        return 1

    texto = ""
    binario = 0
    tramas = 0
    limite = time.time() + segundos
    conexion.settimeout(1.0)

    def sacar_tramas(bloque):
        nonlocal texto, binario, tramas
        while len(bloque) >= 2:
            tipo = bloque[0] & 0x0F
            largo = bloque[1] & 0x7F
            cabecera = 2
            if largo == 126:
                if len(bloque) < 4:
                    return bloque
                largo = int.from_bytes(bloque[2:4], "big")
                cabecera = 4
            elif largo == 127:
                if len(bloque) < 10:
                    return bloque
                largo = int.from_bytes(bloque[2:10], "big")
                cabecera = 10
            if len(bloque) < cabecera + largo:
                return bloque
            cuerpo = bloque[cabecera:cabecera + largo]
            if tipo == 0x1:
                texto += cuerpo.decode("utf-8", "replace")
            elif tipo == 0x2:
                binario += largo
                tramas += 1
            bloque = bloque[cabecera + largo:]
        return bloque

    resto = sacar_tramas(resto)
    while time.time() < limite:
        try:
            trozo = conexion.recv(65536)
        except socket.timeout:
            continue
        if not trozo:
            break
        resto = sacar_tramas(resto + trozo)
    conexion.close()
    print("TEXTO %s" % texto.strip())
    print("AUDIO %d %d" % (binario, tramas))
    return 0


if __name__ == "__main__":
    sys.exit(main())
