// mp3-nulo.h - MP3 desactivado (compilaciones sin libmp3lame, como Windows).
//
// Misma interfaz que mp3.h para que el servidor compile igual. Las salas en
// PCM funcionan; si alguien pide una sala MP3, no se oye nada: en el cliente
// de Windows la sala se crea siempre en PCM.

#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace salas {

struct CodificadorMp3 {
    void *h = nullptr;   // solo para que el servidor vea "abierto"

    bool abrir(int, int, int) { h = this; return true; }
    int codificar(const int16_t *, int, unsigned char *, int) { return 0; }
    int cerrar(unsigned char *, int) { return 0; }
    void soltar() { h = nullptr; }
};

struct DecodificadorMp3 {
    void *h = nullptr;

    bool abrir() { h = this; return true; }
    int decodificar(const unsigned char *, size_t, std::vector<int16_t> &) { return 0; }
    void cerrar() { h = nullptr; }
};

} // namespace salas
