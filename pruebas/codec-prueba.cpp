// codec-prueba - comprueba que LAME y mpg123 se pueden usar desde C++ sin cabeceras.
// Codifica un tono de 440 Hz a MP3 y lo vuelve a decodificar; si el tono sale,
// la ABI que declaramos a mano es la correcta.
//
//   codec-prueba            (imprime RESULTADO ...)

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

// ---- LAME (declarado a mano; la libreria esta en el sistema) ----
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
}

// ---- mpg123 (declarado a mano) ----
extern "C" {
typedef struct mpg123_handle_struct mpg123_handle;
int mpg123_init(void);
void mpg123_exit(void);
mpg123_handle *mpg123_new(const char *, int *);
void mpg123_delete(mpg123_handle *);
int mpg123_open_feed(mpg123_handle *);
int mpg123_format_none(mpg123_handle *);
int mpg123_format(mpg123_handle *, long, int, int);
int mpg123_feed(mpg123_handle *, const unsigned char *, size_t);
int mpg123_read(mpg123_handle *, unsigned char *, size_t, size_t *);
}

static const int ENC_SIGNED_16 = 0x040;
static const int CANAL_MONO = 0x1;
static const int CANAL_ESTEREO = 0x2;

int main() {
    const int frecuencia = 16000;
    const int canales = 2;
    const int kbps = 32;
    const int muestras = frecuencia;  // 1 segundo

    std::vector<short> pcm(static_cast<size_t>(muestras) * canales);
    for (int i = 0; i < muestras; ++i) {
        double v = std::sin(2.0 * M_PI * 440.0 * i / frecuencia) * 12000.0;
        pcm[static_cast<size_t>(i) * 2] = static_cast<short>(v);
        pcm[static_cast<size_t>(i) * 2 + 1] = static_cast<short>(v);
    }

    lame_global_flags *lame = lame_init();
    if (!lame) { printf("FALLO lame_init\n"); return 1; }
    lame_set_in_samplerate(lame, frecuencia);
    lame_set_out_samplerate(lame, frecuencia);
    lame_set_num_channels(lame, canales);
    lame_set_brate(lame, kbps);
    lame_set_mode(lame, 1);  // JOINT_STEREO
    lame_set_quality(lame, 5);
    if (lame_init_params(lame) < 0) { printf("FALLO lame_init_params\n"); return 1; }

    std::vector<unsigned char> mp3(65536);
    int bytes = lame_encode_buffer_interleaved(lame, pcm.data(), muestras, mp3.data(),
                                               static_cast<int>(mp3.size()));
    if (bytes < 0) { printf("FALLO lame_encode %d\n", bytes); return 1; }
    int cola = lame_encode_flush(lame, mp3.data() + bytes,
                                 static_cast<int>(mp3.size()) - bytes);
    if (cola > 0) bytes += cola;
    lame_close(lame);
    printf("codificado %d bytes de mp3\n", bytes);

    if (mpg123_init() != 0) { printf("FALLO mpg123_init\n"); return 1; }
    int error = 0;
    mpg123_handle *mh = mpg123_new(nullptr, &error);
    if (!mh) { printf("FALLO mpg123_new %d\n", error); return 1; }
    mpg123_open_feed(mh);
    mpg123_format_none(mh);
    int f = mpg123_format(mh, frecuencia, CANAL_ESTEREO, ENC_SIGNED_16);
    printf("mpg123_format devuelve %d\n", f);

    std::vector<short> salida(44100 * 4);
    size_t total = 0;
    size_t trozos = 0;
    size_t usados = 0;
    while (usados < static_cast<size_t>(bytes)) {
        size_t tam = 320;  // como un paquete de 20 ms
        if (usados + tam > static_cast<size_t>(bytes)) tam = static_cast<size_t>(bytes) - usados;
        int r = mpg123_feed(mh, mp3.data() + usados, tam);
        usados += tam;
        trozos++;
        if (r != 0) { printf("FALLO mpg123_feed %d\n", r); break; }
        while (true) {
            size_t hechos = 0;
            int rr = mpg123_read(mh, reinterpret_cast<unsigned char *>(salida.data() + total),
                                 (salida.size() - total) * sizeof(short), &hechos);
            total += hechos / sizeof(short);
            if (rr != 0 || hechos == 0) break;
        }
    }

    double suma = 0;
    int cruces = 0;
    short anterior = 0;
    for (size_t i = 0; i < total; i += 2) {
        short v = salida[i];
        suma += static_cast<double>(v) * v;
        if ((anterior < 0 && v >= 0) || (anterior >= 0 && v < 0)) cruces++;
        anterior = v;
    }
    double rms = total ? std::sqrt(suma / static_cast<double>(total / 2)) : 0;
    double hz = cruces / 2.0;  // un segundo de audio
    printf("RESULTADO bytes=%d trozos=%zu muestras=%zu rms=%.0f hz=%.0f\n", bytes, trozos,
           total / 2, rms, hz);
    mpg123_delete(mh);
    mpg123_exit();
    return 0;
}
