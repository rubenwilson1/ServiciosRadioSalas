// prueba-audio - conversion del microfono y bufer de reproduccion.
//
// No toca tarjetas de sonido: comprueba las dos piezas que si se pueden probar
// fuera de Windows, que son las que decidiran si el paquete que sale tiene el
// tamaño y la forma que espera el servidor.

#include "../cliente/cola-audio.h"
#include "../cliente/formato-audio.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace salas;

static int fallos = 0;
static int total = 0;

static void bien(const char *que) {
    ++total;
    std::printf("  bien  %s\n", que);
}

static void mal(const char *que, const char *detalle = "") {
    ++total;
    ++fallos;
    std::printf("  MAL   %s %s\n", que, detalle);
}

static bool todo_igual(const std::vector<int16_t> &v, int16_t valor) {
    for (int16_t x : v)
        if (x != valor) return false;
    return true;
}

int main() {
    std::printf("1. El paquete que se manda tiene el tamaño de la sala\n");
    std::vector<int16_t> micro(MUESTRAS_MICRO);
    for (size_t i = 0; i < micro.size(); ++i) micro[i] = static_cast<int16_t>(i * 10 - 1600);
    std::vector<int16_t> salida;

    size_t n = convertir_micro(PCM16E, micro.data(), micro.size(), salida);
    if (n == 640 && salida.size() == valores_por_paquete(PCM16E))
        bien("pcm16e: 640 muestras, como pide el servidor");
    else
        mal("pcm16e: tamaño", std::to_string(n).c_str());

    bool iguales = true;
    for (size_t i = 0; i < micro.size(); ++i)
        if (salida[i * 2] != micro[i] || salida[i * 2 + 1] != micro[i]) iguales = false;
    if (iguales)
        bien("pcm16e: la misma voz en los dos oidos");
    else
        mal("pcm16e: los canales no coinciden");

    n = convertir_micro(PCM16K, micro.data(), micro.size(), salida);
    if (n == 320 && salida.size() == valores_por_paquete(PCM16K) && salida[5] == micro[5])
        bien("pcm16: mono, sin tocar");
    else
        mal("pcm16: mono");

    n = convertir_micro(PCM48E, micro.data(), micro.size(), salida);
    if (n == 1920 && salida.size() == valores_por_paquete(PCM48E))
        bien("pcm48e: 1920 muestras");
    else
        mal("pcm48e: tamaño", std::to_string(n).c_str());

    n = convertir_micro(PCM48K, micro.data(), micro.size(), salida);
    if (n == 960 && salida.size() == valores_por_paquete(PCM48K))
        bien("pcm48: 960 muestras");
    else
        mal("pcm48: tamaño", std::to_string(n).c_str());

    if (convertir_micro(MP3, micro.data(), micro.size(), salida) == 0 && salida.empty())
        bien("mp3: el cliente no lo manda (lo hace el servidor)");
    else
        mal("mp3: deberia no dar paquete");

    if (convertir_micro(PCM16E, micro.data(), 0, salida) == 0)
        bien("sin muestras no hay paquete");
    else
        mal("sin muestras");

    std::printf("2. De 16 a 48 kHz la voz no se estropea\n");
    std::vector<int16_t> plano(MUESTRAS_MICRO, 1000);
    convertir_micro(PCM48K, plano.data(), plano.size(), salida);
    if (todo_igual(salida, 1000))
        bien("un tono fijo sigue fijo");
    else
        mal("un tono fijo cambia");

    std::vector<int16_t> rampa(MUESTRAS_MICRO);
    for (size_t i = 0; i < rampa.size(); ++i) rampa[i] = static_cast<int16_t>(i * 3);
    convertir_micro(PCM48K, rampa.data(), rampa.size(), salida);
    if (salida[0] == 0 && salida[3] == 3 && salida[6] == 6 && salida[9] == 9)
        bien("la rampa sube uno a uno, sin saltos");
    else
        mal("la rampa sale con saltos");

    std::printf("3. El bufer de reproduccion aguanta la red\n");
    ColaAudio cola;
    cola.fijar_formato(16000, 2);
    std::vector<int16_t> altavoz(1920);
    bool hueco = cola.sacar(altavoz.data(), altavoz.size());
    if (!hueco && todo_igual(altavoz, 0) && cola.objetivo_muestras() == 1920)
        bien("al principio suena silencio y se espera 60 ms");
    else
        mal("arranque del bufer");

    std::vector<int16_t> trozo(1920, 500);
    cola.encolar(trozo.data(), trozo.size());
    hueco = cola.sacar(altavoz.data(), altavoz.size());
    if (!hueco && todo_igual(altavoz, 500))
        bien("con 60 ms dentro suena lo recibido, sin hueco");
    else
        mal("reproduccion con datos");

    hueco = cola.sacar(altavoz.data(), altavoz.size());
    if (hueco && todo_igual(altavoz, 0) && cola.huecos() == 1)
        bien("si falta audio se rellena con silencio y se cuenta el hueco");
    else
        mal("hueco");

    if (cola.objetivo_muestras() == 2560)
        bien("tras un hueco el bufer sube a 80 ms");
    else
        mal("el bufer no crece", std::to_string(cola.objetivo_muestras()).c_str());

    std::vector<int16_t> mucho(40000, 100);
    cola.encolar(mucho.data(), mucho.size());
    if (cola.esperando() <= 12800)
        bien("nunca se guardan mas de 400 ms");
    else
        mal("el bufer no tiene tope", std::to_string(cola.esperando()).c_str());

    cola.limpiar();
    if (cola.esperando() == 0 && cola.objetivo_muestras() == 1920)
        bien("limpiar deja el bufer como nuevo");
    else
        mal("limpiar");

    std::printf("\n%d de %d pruebas bien\n", total - fallos, total);
    return fallos == 0 ? 0 : 1;
}
