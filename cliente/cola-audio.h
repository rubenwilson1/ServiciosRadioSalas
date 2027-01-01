// cola-audio.h - bufer de reproduccion del cliente.
//
// El servidor manda un paquete cada 20 ms, pero la red no siempre llega a
// tiempo. Esta cola guarda lo recibido y lo entrega al altavoz; si falta audio
// rellena con silencio y sube el bufer de espera, y cuando la cosa va bien el
// bufer vuelve a bajar. Asi el PCM no se corta como pasaba en el Broadcaster.
//
// Sin dependencias de Windows: se prueba en Linux con pruebas/prueba-audio.cpp.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

namespace salas {

class ColaAudio {
public:
    ColaAudio() { fijar_formato(16000, 2); }

    // El formato es el de la sala: frecuencia y canales de lo que se recibe.
    void fijar_formato(int frecuencia, int canales) {
        std::lock_guard<std::mutex> guard(candado_);
        frecuencia_ = frecuencia > 0 ? frecuencia : 16000;
        canales_ = canales > 0 ? canales : 1;
        limpiar_sin_candado();
    }

    void encolar(const int16_t *muestras, size_t valores) {
        if (muestras == nullptr || valores == 0) return;
        std::lock_guard<std::mutex> guard(candado_);
        datos_.insert(datos_.end(), muestras, muestras + valores);
        size_t tope = valores_de(400);  // nunca mas de 400 ms guardados
        if (datos_.size() > tope)
            datos_.erase(datos_.begin(), datos_.begin() + static_cast<long>(datos_.size() - tope));
    }

    // Rellena "valores" muestras para el altavoz. Devuelve true si hubo hueco
    // (lo que faltaba se ha rellenado con silencio).
    bool sacar(int16_t *destino, size_t valores) {
        if (destino == nullptr || valores == 0) return false;
        std::lock_guard<std::mutex> guard(candado_);
        if (!arrancada_) {
            // Hasta tener el bufer de espera completo no se empieza a sonar.
            if (datos_.size() < objetivo_) {
                std::fill(destino, destino + valores, 0);
                return false;
            }
            arrancada_ = true;
        }
        size_t copiar = std::min(valores, datos_.size());
        std::copy(datos_.begin(), datos_.begin() + static_cast<long>(copiar), destino);
        datos_.erase(datos_.begin(), datos_.begin() + static_cast<long>(copiar));
        bool hueco = false;
        if (copiar < valores) {
            std::fill(destino + copiar, destino + valores, 0);
            hueco = true;
            ++huecos_;
            buenos_ = 0;
            objetivo_ = std::min(objetivo_ + valores_de(20), valores_de(240));
        } else if (++buenos_ >= 500) {  // 10 s sin huecos: el bufer baja
            buenos_ = 0;
            if (objetivo_ > valores_de(40)) objetivo_ = objetivo_ - valores_de(10);
        }
        return hueco;
    }

    void limpiar() {
        std::lock_guard<std::mutex> guard(candado_);
        limpiar_sin_candado();
    }

    size_t huecos() const {
        std::lock_guard<std::mutex> guard(candado_);
        return huecos_;
    }

    void reiniciar_huecos() {
        std::lock_guard<std::mutex> guard(candado_);
        huecos_ = 0;
    }

    size_t esperando() const {
        std::lock_guard<std::mutex> guard(candado_);
        return datos_.size();
    }

    size_t objetivo_muestras() const {
        std::lock_guard<std::mutex> guard(candado_);
        return objetivo_;
    }

private:
    size_t valores_de(size_t milisegundos) const {
        return static_cast<size_t>(frecuencia_) * static_cast<size_t>(canales_) * milisegundos /
               1000;
    }

    void limpiar_sin_candado() {
        datos_.clear();
        objetivo_ = valores_de(60);
        arrancada_ = false;
        buenos_ = 0;
    }

    mutable std::mutex candado_;
    std::deque<int16_t> datos_;
    int frecuencia_ = 16000;
    int canales_ = 2;
    size_t objetivo_ = 0;
    size_t huecos_ = 0;
    size_t buenos_ = 0;
    bool arrancada_ = false;
};

} // namespace salas
