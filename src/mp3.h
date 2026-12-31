// mp3.h - codificador y decodificador MP3 para Salas.
//
// Usa libmp3lame (codificador y su decodificador interno hip). En el servidor
// definitivo esto se sustituye por el codigo MP3 del Broadcaster, que es el
// mismo que ya usa la recepcion remota en sus PCs.

#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

extern "C" {
struct lame_global_struct;
typedef struct lame_global_struct lame_global_flags;
lame_global_flags *lame_init(void);
int lame_set_in_samplerate(lame_global_flags *, int);
int lame_set_out_samplerate(lame_global_flags *, int);
int lame_set_num_channels(lame_global_flags *, int);
int lame_set_brate(lame_global_flags *, int);
int lame_set_mode(lame_global_flags *, int);
int lame_set_quality(lame_global_flags *, int);
int lame_init_params(lame_global_flags *);
int lame_encode_buffer_interleaved(lame_global_flags *, short int[], int, unsigned char *, int);
int lame_encode_flush(lame_global_flags *, unsigned char *, int);
int lame_close(lame_global_flags *);

struct hip_global_struct;
typedef struct hip_global_struct *hipstream_t;
hipstream_t hip_decode_init(void);
int hip_decode(hipstream_t, unsigned char *, size_t, short[], short[]);
int hip_decode_exit(hipstream_t);
}

namespace salas {

struct CodificadorMp3 {
    lame_global_flags *h = nullptr;

    bool abrir(int tasa, int canales, int kbps) {
        h = lame_init();
        if (!h) return false;
        lame_set_in_samplerate(h, tasa);
        lame_set_out_samplerate(h, tasa);
        lame_set_num_channels(h, canales);
        lame_set_brate(h, kbps);
        lame_set_mode(h, canales == 2 ? 1 : 3);  // JOINT_STEREO o MONO
        lame_set_quality(h, 5);
        if (lame_init_params(h) < 0) { h = nullptr; return false; }
        return true;
    }

    // muestras_por_canal: muestras de cada canal. Devuelve bytes escritos, o 0.
    int codificar(const int16_t *pcm, int muestras_por_canal, unsigned char *salida, int maximo) {
        if (!h) return 0;
        int n = lame_encode_buffer_interleaved(h, const_cast<short int *>(pcm), muestras_por_canal,
                                               salida, maximo);
        return n > 0 ? n : 0;
    }

    int cerrar(unsigned char *salida, int maximo) {
        if (!h) return 0;
        int n = lame_encode_flush(h, salida, maximo);
        lame_close(h);
        h = nullptr;
        return n > 0 ? n : 0;
    }

    void soltar() {
        if (h) { lame_close(h); h = nullptr; }
    }
};

struct DecodificadorMp3 {
    hipstream_t h = nullptr;
    std::vector<short> izquierda;
    std::vector<short> derecha;

    bool abrir() {
        h = hip_decode_init();
        izquierda.resize(4096);
        derecha.resize(4096);
        return h != nullptr;
    }

    // Anade las muestras decodificadas a pcm, entrelazadas estereo.
    // Devuelve las muestras por canal que se han anadido.
    int decodificar(const unsigned char *datos, size_t n, std::vector<int16_t> &pcm) {
        if (!h || n == 0) return 0;
        int r = hip_decode(h, const_cast<unsigned char *>(datos), n, izquierda.data(), derecha.data());
        if (r <= 0) return 0;
        size_t antes = pcm.size();
        pcm.resize(antes + static_cast<size_t>(r) * 2);
        for (int i = 0; i < r; ++i) {
            pcm[antes + static_cast<size_t>(i) * 2] = izquierda[i];
            pcm[antes + static_cast<size_t>(i) * 2 + 1] = derecha[i];
        }
        return r;
    }

    void cerrar() {
        if (h) { hip_decode_exit(h); h = nullptr; }
    }
};

} // namespace salas
