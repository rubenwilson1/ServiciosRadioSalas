// formato-audio.h - conversion entre el microfono y lo que pide la sala.
//
// El microfono entrega 20 ms de PCM mono a 16 kHz (320 muestras), que es lo que
// pide WASAPI al abrir la captura. La sala puede ir en mono o estereo y a 16 o
// 48 kHz, asi que aqui se convierte antes de mandar el paquete.
//
// Sin dependencias de Windows: se prueba en Linux con pruebas/prueba-audio.cpp.

#pragma once

#include "../src/comun.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace salas {

// 20 ms de microfono: 16000 * 0,02 = 320 muestras mono.
static const size_t MUESTRAS_MICRO = 320;

inline int frecuencia_de(uint8_t codec) {
    return (codec == PCM48K || codec == PCM48E) ? 48000 : 16000;
}

// Convierte 20 ms de microfono (mono a 16 kHz) al paquete de la sala.
// Devuelve cuantas muestras ha escrito en "salida" (0 si el codec no se manda
// desde el cliente, como el MP3).
inline size_t convertir_micro(uint8_t codec, const int16_t *mono, size_t n,
                              std::vector<int16_t> &salida) {
    salida.clear();
    if (n == 0 || mono == nullptr) return 0;
    if (codec == PCM16K) {
        salida.assign(mono, mono + n);
        return n;
    }
    if (codec == PCM16E) {
        salida.resize(n * 2);
        for (size_t i = 0; i < n; ++i) {
            salida[i * 2] = mono[i];
            salida[i * 2 + 1] = mono[i];
        }
        return n * 2;
    }
    if (codec == PCM48K || codec == PCM48E) {
        const size_t canales_salida = (codec == PCM48E) ? 2 : 1;
        const size_t destino = n * 3;  // de 16 a 48 kHz: el triple de muestras
        salida.resize(destino * canales_salida);
        for (size_t i = 0; i < destino; ++i) {
            double posicion = static_cast<double>(i) / 3.0;
            size_t i0 = static_cast<size_t>(posicion);
            double resto = posicion - static_cast<double>(i0);
            int16_t a = mono[std::min(i0, n - 1)];
            int16_t b = mono[std::min(i0 + 1, n - 1)];
            int16_t v = static_cast<int16_t>(static_cast<double>(a) +
                                             (static_cast<double>(b) - static_cast<double>(a)) * resto);
            for (size_t c = 0; c < canales_salida; ++c) salida[i * canales_salida + c] = v;
        }
        return destino * canales_salida;
    }
    return 0;
}

} // namespace salas
