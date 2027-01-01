#!/usr/bin/env bash
# Pruebas de las piezas de audio que se pueden probar fuera de Windows:
# el paquete que se manda y el bufer de reproduccion.
set -u
cd "$(dirname "$0")/.."

echo "Pruebas de audio"
./pruebas/prueba-audio
