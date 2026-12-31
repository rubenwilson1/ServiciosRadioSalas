// prueba-nucleo - usa el nucleo del cliente contra un servidor real.
//
//   prueba-nucleo --control 127.0.0.1:19844 --usuario ana --clave c --sala s1 --crear
//                 --amplitud 2000 --segundos 3
//
// Imprime RESULTADO max=<pico recibido> chat=<si/no> audio=<paquetes>

#include "../cliente/nucleo.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace salas;

int main(int argc, char **argv) {
    std::string control = "127.0.0.1:19844";
    std::string usuario, clave = "c", sala = "s1", destino;
    bool crear = false;
    int amplitud = 1000;
    int segundos = 3;

    for (int i = 1; i + 1 < argc; ++i) {
        std::string a = argv[i];
        if (a == "--control") control = argv[i + 1];
        else if (a == "--usuario") usuario = argv[i + 1];
        else if (a == "--clave") clave = argv[i + 1];
        else if (a == "--sala") sala = argv[i + 1];
        else if (a == "--amplitud") amplitud = std::atoi(argv[i + 1]);
        else if (a == "--segundos") segundos = std::atoi(argv[i + 1]);
        else if (a == "--chat") destino = argv[i + 1];
    }
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--crear") crear = true;

    size_t dos = control.find(':');
    std::string host = control.substr(0, dos);
    int puerto = std::atoi(control.substr(dos + 1).c_str());

    Cliente c;
    if (!c.conectar(host, puerto)) { std::cout << "FALLO conectar\n"; return 1; }
    if (!c.entrar(usuario, clave)) { std::cout << "FALLO entrar\n"; return 1; }
    if (crear && !c.crear(sala, true)) { std::cout << "FALLO crear\n"; return 1; }
    if (!c.unirse(sala)) { std::cout << "FALLO unirse\n"; return 1; }

    int pico = 0, paquetes = 0;
    bool hubo_chat = false;
    c.al_recibir_audio([&](const int16_t *m, size_t n) {
        paquetes++;
        for (size_t i = 0; i < n; ++i) {
            int v = m[i] < 0 ? -m[i] : m[i];
            if (v > pico) pico = v;
        }
    });

    if (!destino.empty()) c.chat(destino);

    std::vector<int16_t> tono(640);
    for (size_t i = 0; i < tono.size(); ++i) tono[i] = static_cast<int16_t>(amplitud);

    auto fin = std::chrono::steady_clock::now() + std::chrono::seconds(segundos);
    auto siguiente = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() < fin) {
        if (std::chrono::steady_clock::now() >= siguiente) {
            c.enviar_audio(tono.data(), tono.size());
            siguiente += std::chrono::milliseconds(20);
        }
        c.atender([&](const std::string &l) {
            if (l.rfind("CHAT ", 0) == 0) hubo_chat = true;
        });
        ::usleep(2000);
    }

    std::cout << "RESULTADO max=" << pico << " audio=" << paquetes
              << " chat=" << (hubo_chat ? "si" : "no") << "\n";
    c.cerrar();
    return 0;
}
