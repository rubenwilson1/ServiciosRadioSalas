// cliente-falso - cliente de pruebas para srsalas-servidor.
// Habla el protocolo de control, manda un tono constante y mide lo que recibe.
// Sirve para PCM y para MP3.
//
//   cliente-falso --control 127.0.0.1:19444 --sala prueba --crear publica
//       --codec pcm16e --amplitud 1000 --derecha 2000 --segundos 2
//
// Imprime SESION al entrar y RESULTADO al terminar.

#include "../src/comun.h"
#include "../src/mp3.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <fstream>
#include <map>
#include <utility>
#include <vector>

using namespace salas;

namespace {

int conectar(const std::string &host, int puerto) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    sockaddr_in dir{};
    dir.sin_family = AF_INET;
    dir.sin_port = htons(static_cast<uint16_t>(puerto));
    if (::inet_pton(AF_INET, host.c_str(), &dir.sin_addr) != 1) return -1;
    if (::connect(fd, reinterpret_cast<sockaddr *>(&dir), sizeof(dir)) < 0) return -1;
    return fd;
}

bool leer_linea(int fd, std::string &linea, int milisegundos) {
    linea.clear();
    auto limite = std::chrono::steady_clock::now() + std::chrono::milliseconds(milisegundos);
    while (true) {
        auto restante = std::chrono::duration_cast<std::chrono::milliseconds>(
            limite - std::chrono::steady_clock::now()).count();
        if (restante <= 0) return false;
        pollfd p{fd, POLLIN, 0};
        if (::poll(&p, 1, static_cast<int>(restante)) <= 0) return false;
        char c;
        ssize_t n = ::recv(fd, &c, 1, 0);
        if (n <= 0) return false;
        if (c == '\n') return true;
        linea.push_back(c);
    }
}

void enviar(int fd, const std::string &linea) {
    std::string datos = linea + "\n";
    size_t enviado = 0;
    while (enviado < datos.size()) {
        ssize_t n = ::send(fd, datos.data() + enviado, datos.size() - enviado, MSG_NOSIGNAL);
        if (n <= 0) return;
        enviado += static_cast<size_t>(n);
    }
}

} // namespace

int main(int argc, char **argv) {
    std::string control = "127.0.0.1:19444";
    std::string sala = "prueba";
    std::string secreto = "-";
    std::string crear;
    std::string codigo;
    std::string codec = "pcm16";
    int amplitud = 1000;
    int derecha = -1;
    int segundos = 2;
    double retraso = 0.0;
    std::string nombre;
    std::string usuario, clave;
    std::string archivo_ruta, archivo_destino;
    double archivo_retraso = 1.0;
    std::vector<std::pair<double, std::string>> ordenes;

    for (int i = 1; i + 1 < argc; ++i) {
        std::string a = argv[i];
        if (a == "--control") control = argv[i + 1];
        else if (a == "--sala") sala = argv[i + 1];
        else if (a == "--secreto") secreto = argv[i + 1];
        else if (a == "--crear") crear = argv[i + 1];
        else if (a == "--codigo") codigo = argv[i + 1];
        else if (a == "--codec") codec = argv[i + 1];
        else if (a == "--amplitud") amplitud = std::atoi(argv[i + 1]);
        else if (a == "--derecha") derecha = std::atoi(argv[i + 1]);
        else if (a == "--segundos") segundos = std::atoi(argv[i + 1]);
        else if (a == "--retraso") retraso = std::atof(argv[i + 1]);
        else if (a == "--nombre") nombre = argv[i + 1];
        else if (a == "--usuario") usuario = argv[i + 1];
        else if (a == "--clave") clave = argv[i + 1];
        else if (a == "--enviar-archivo") { archivo_ruta = argv[i + 1]; if (i + 2 < argc) archivo_destino = argv[i + 2]; }
        else if (a == "--archivo-retraso") archivo_retraso = std::atof(argv[i + 1]);
        else if (a == "--orden") {
            std::string v = argv[i + 1];
            size_t dos_puntos = v.find(':');
            double t = 0.6;
            std::string texto = v;
            if (dos_puntos != std::string::npos && dos_puntos < 6) {
                t = std::atof(v.substr(0, dos_puntos).c_str());
                texto = v.substr(dos_puntos + 1);
            }
            ordenes.push_back({t, texto});
        }
    }

    std::map<std::string, size_t> recibidos_archivo;
    auto manejar_linea = [&](const std::string &l) {
        if (l.empty()) return;
        if (l.rfind("TROZO ", 0) == 0) {
            size_t sp1 = l.find(' ', 6);
            std::string id = l.substr(6, sp1 == std::string::npos ? std::string::npos : sp1 - 6);
            std::string datos;
            if (sp1 != std::string::npos && b64url_decode(l.substr(sp1 + 1), datos))
                recibidos_archivo[id] += datos.size();
            return;
        }
        if (l.rfind("FIN ", 0) == 0) {
            std::string id = l.substr(4);
            size_t sp = id.find(' ');
            if (sp != std::string::npos) id = id.substr(0, sp);
            std::cout << "ARCHIVO_RECIBIDO " << id << " " << recibidos_archivo[id] << "\n";
            return;
        }
        std::cout << "RECIBIDO " << l.substr(0, 70) << "\n";
    };

    size_t dos = control.find(':');
    std::string host = control.substr(0, dos);
    int puerto = std::atoi(control.substr(dos + 1).c_str());

    int fd = conectar(host, puerto);
    if (fd < 0) { std::cerr << "no puedo conectar al control\n"; return 1; }

    enviar(fd, "HOLA 1");
    std::string linea;
    if (!leer_linea(fd, linea, 3000) || linea.rfind("BIEN", 0) != 0) {
        std::cerr << "saludo rechazado: " << linea << "\n";
        return 1;
    }
    std::vector<std::string> p;
    {
        std::string cur;
        for (char c : linea) {
            if (c == ' ') { if (!cur.empty()) { p.push_back(cur); cur.clear(); } }
            else cur.push_back(c);
        }
        if (!cur.empty()) p.push_back(cur);
    }
    uint32_t sesion = static_cast<uint32_t>(std::stoul(p[1]));
    int puerto_audio = std::atoi(p[2].c_str());
    std::cout << "SESION " << sesion << "\n" << std::flush;

    if (!usuario.empty()) {
        enviar(fd, "ENTRAR " + usuario + " " + clave);
        std::string r;
        if (leer_linea(fd, r, 4000)) std::cout << "CUENTA " << r << "\n";
        if (r.rfind("BIEN", 0) != 0) { std::cerr << "no puedo entrar como " << usuario << ": " << r << "\n"; return 4; }
    }

    if (!nombre.empty()) {
        enviar(fd, "NOMBRE " + nombre);
        leer_linea(fd, linea, 1000);
    }

    if (!crear.empty()) {
        enviar(fd, "CREAR " + sala + " " + crear + " " + codec +
                       (codigo.empty() ? "" : " " + codigo));
        if (!leer_linea(fd, linea, 3000)) { std::cerr << "sin respuesta a CREAR\n"; return 1; }
        if (linea.rfind("PENDIENTE", 0) == 0) {
            std::cout << linea << "\n";
            return 0;
        }
        if (linea.rfind("HECHA", 0) != 0) { std::cerr << "crear fallo: " << linea << "\n"; return 1; }
    }

    enviar(fd, "SALA " + sala + " " + (secreto.empty() ? "-" : secreto));
    {
        auto limite = std::chrono::steady_clock::now() + std::chrono::seconds(6);
        while (std::chrono::steady_clock::now() < limite) {
            if (!leer_linea(fd, linea, 3000)) { std::cerr << "sin respuesta a SALA\n"; return 1; }
            if (linea.rfind("DENTRO", 0) == 0 || linea.rfind("ERROR", 0) == 0) break;
            manejar_linea(linea);
        }
    }
    if (linea.rfind("DENTRO", 0) != 0) {
        std::cout << "ERROR " << linea << "\n";
        return 3;
    }

    uint8_t c;
    if (!codec_desde_nombre(codec, c)) c = PCM16K;
    bool es_mp3 = (c == MP3);
    size_t por_canal = es_mp3 ? 320 : muestras_por_paquete(c);
    int can = es_mp3 ? 2 : canales(c);
    size_t valores = por_canal * static_cast<size_t>(can);
    if (derecha < 0) derecha = amplitud;

    std::vector<int16_t> tono(valores);
    for (size_t i = 0; i < valores; ++i) {
        bool es_derecha = (can == 2) && (i % 2 == 1);
        tono[i] = static_cast<int16_t>(es_derecha ? derecha : amplitud);
    }

    CodificadorMp3 codificador;
    DecodificadorMp3 decodificador;
    if (es_mp3) {
        if (!codificador.abrir(16000, 2, 32) || !decodificador.abrir()) {
            std::cerr << "no puedo abrir los codecs mp3\n";
            return 1;
        }
    }

    int udp = ::socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in destino{};
    destino.sin_family = AF_INET;
    destino.sin_port = htons(static_cast<uint16_t>(puerto_audio));
    ::inet_pton(AF_INET, host.c_str(), &destino.sin_addr);

    uint32_t seq = 0;
    int enviados = 0, recibidos = 0, pico = 0, pico_der = 0;
    long bytes_env = 0, bytes_rec = 0;
    std::vector<int16_t> pcm_recibido;

    bool archivo_hecho = archivo_ruta.empty();
    std::string resto_linea;
    auto inicio = std::chrono::steady_clock::now();
    auto fin = inicio + std::chrono::seconds(segundos);
    auto siguiente = inicio + std::chrono::milliseconds(static_cast<int>(retraso * 1000));
    bool expulsado = false;

    while (std::chrono::steady_clock::now() < fin) {
        auto ahora = std::chrono::steady_clock::now();
        double transcurrido =
            std::chrono::duration_cast<std::chrono::milliseconds>(ahora - inicio).count() / 1000.0;
        for (size_t i = 0; i < ordenes.size();) {
            if (ordenes[i].first <= transcurrido) {
                enviar(fd, ordenes[i].second);
                std::string respuesta;
                if (leer_linea(fd, respuesta, 800)) std::cout << "ORDEN " << respuesta << "\n";
                ordenes.erase(ordenes.begin() + static_cast<long>(i));
            } else {
                ++i;
            }
        }
        if (!archivo_hecho && transcurrido >= archivo_retraso) {
            archivo_hecho = true;
            std::ifstream f(archivo_ruta, std::ios::binary);
            if (!f) {
                std::cout << "ENVIO_ERROR no-puedo-abrir\n";
            } else {
                std::vector<char> todo((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                size_t pos_barra = archivo_ruta.find_last_of('/');
                std::string nombre = pos_barra == std::string::npos ? archivo_ruta : archivo_ruta.substr(pos_barra + 1);
                enviar(fd, "ARCHIVO " + nombre + " " + archivo_destino + " " + std::to_string(todo.size()));
                std::string respuesta;
                if (!leer_linea(fd, respuesta, 2000) || respuesta.rfind("LISTO", 0) != 0) {
                    std::cout << "ENVIO_ERROR " << respuesta << "\n";
                } else {
                    std::string id = respuesta.substr(6);
                    size_t trozo = 32 * 1024, enviado_total = 0;
                    while (enviado_total < todo.size()) {
                        size_t n = std::min(trozo, todo.size() - enviado_total);
                        std::string datos(todo.data() + enviado_total, n);
                        enviar(fd, "TROZO " + id + " " + b64url_encode(datos));
                        std::string r;
                        if (!leer_linea(fd, r, 2000)) break;
                        enviado_total += n;
                    }
                    enviar(fd, "FIN " + id);
                    std::string fin;
                    leer_linea(fd, fin, 2000);
                    std::cout << "ENVIADO " << enviado_total << " " << fin << "\n";
                }
            }
        }
        if (ahora >= siguiente) {
            unsigned char carga[2048];
            int bytes = 0;
            if (es_mp3) {
                bytes = codificador.codificar(tono.data(), static_cast<int>(por_canal), carga,
                                              static_cast<int>(sizeof(carga)));
            } else {
                std::memcpy(carga, tono.data(), valores * 2);
                bytes = static_cast<int>(valores * 2);
            }
            if (bytes > 0) {
                uint8_t paquete[CABECERA + 2048];
                std::memcpy(paquete, MAGIA, 4);
                paquete[4] = 1;
                paquete[5] = c;
                paquete[6] = 0;
                paquete[7] = 0;
                escribir_u32(paquete + 8, sesion);
                escribir_u32(paquete + 12, ++seq);
                std::memcpy(paquete + CABECERA, carga, static_cast<size_t>(bytes));
                ::sendto(udp, paquete, CABECERA + static_cast<size_t>(bytes), 0,
                         reinterpret_cast<sockaddr *>(&destino), sizeof(destino));
                enviados++;
                bytes_env += bytes;
            }
            siguiente += std::chrono::milliseconds(20);
        }

        pollfd pfd[2];
        pfd[0] = {udp, POLLIN, 0};
        pfd[1] = {fd, POLLIN, 0};
        if (::poll(pfd, 2, 5) > 0 && (pfd[1].revents & (POLLIN | POLLHUP))) {
            char buf[65536];
            ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
            if (n > 0) {
                resto_linea.append(buf, static_cast<size_t>(n));
                size_t pos;
                while ((pos = resto_linea.find('\n')) != std::string::npos) {
                    std::string l = resto_linea.substr(0, pos);
                    resto_linea.erase(0, pos + 1);
                    if (l.empty()) continue;
                    if (l.find("EXPULSADO") != std::string::npos) { expulsado = true; continue; }
                    manejar_linea(l);
                }
                if (expulsado) break;
            }
        }
        if (::poll(pfd, 2, 0) > 0 && (pfd[0].revents & POLLIN)) {
            uint8_t buf[4096];
            ssize_t n = ::recv(udp, buf, sizeof(buf), 0);
            if (n >= static_cast<ssize_t>(CABECERA) && std::memcmp(buf, MAGIA, 4) == 0) {
                recibidos++;
                size_t largo = static_cast<size_t>(n) - CABECERA;
                bytes_rec += static_cast<long>(largo);
                const int16_t *m = nullptr;
                size_t cuantos = 0;
                if (es_mp3) {
                    pcm_recibido.clear();
                    decodificador.decodificar(buf + CABECERA, largo, pcm_recibido);
                    m = pcm_recibido.data();
                    cuantos = pcm_recibido.size();
                } else {
                    m = reinterpret_cast<const int16_t *>(buf + CABECERA);
                    cuantos = largo / 2;
                }
                for (size_t i = 0; i < cuantos; ++i) {
                    int v = m[i] < 0 ? -m[i] : m[i];
                    if (can == 2 && (i % 2 == 1)) { if (v > pico_der) pico_der = v; }
                    else if (v > pico) pico = v;
                }
            }
        }
    }

    if (expulsado) std::cout << "EXPULSADO\n";
    std::cout << "RESULTADO max=" << pico << " maxder=" << pico_der << " enviados=" << enviados
              << " recibidos=" << recibidos << " bytes_env=" << bytes_env
              << " bytes_rec=" << bytes_rec << " sesion=" << sesion << "\n";
    enviar(fd, "SALIR");
    ::close(fd);
    ::close(udp);
    if (es_mp3) { codificador.soltar(); decodificador.cerrar(); }
    return 0;
}
