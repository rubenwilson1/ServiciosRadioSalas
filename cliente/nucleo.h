// nucleo.h - nucleo del cliente de Salas (Servicios de Radio).
//
// Esto es lo que usara la aplicacion de Windows: hablar con el servidor, entrar,
// listar salas, mandar y recibir audio, chat y archivos. No toca tarjetas de sonido
// ni interfaz: eso lo pone encima la capa de Windows (WASAPI o WinMM) y wxWidgets.
//
// Pensado para probarse en cualquier sistema con un programa de consola.

#pragma once

#include "../src/comun.h"

#include "../src/redes.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace salas {

class Cliente {
public:
    using Aviso = std::function<void(const std::string &linea)>;

    ~Cliente() { cerrar(); }

    bool conectar(const std::string &host, int puerto) {
        iniciar_redes();
        host_ = host;
        fd_ = static_cast<socket_t>(::socket(AF_INET, SOCK_STREAM, 0));
        if (fd_ == SOCKET_INVALIDO) return false;
        sockaddr_in dir{};
        dir.sin_family = AF_INET;
        dir.sin_port = htons(static_cast<uint16_t>(puerto));
        // Vale un nombre (pruebas.serviciosderadio.com) o una IP.
        if (!resolver(host, dir.sin_addr)) return false;
        if (::connect(fd_, reinterpret_cast<sockaddr *>(&dir), sizeof(dir)) < 0) return false;
        if (!orden("HOLA 1", respuesta_) || respuesta_.rfind("BIEN", 0) != 0) return false;
        auto p = trocear(respuesta_);
        if (p.size() < 3) return false;
        sesion_ = static_cast<uint32_t>(std::stoul(p[1]));
        puerto_audio_ = std::atoi(p[2].c_str());
        udp_ = static_cast<socket_t>(::socket(AF_INET, SOCK_DGRAM, 0));
        destino_.sin_family = AF_INET;
        destino_.sin_port = htons(static_cast<uint16_t>(puerto_audio_));
        if (!resolver(host, destino_.sin_addr)) return false;
        return udp_ != SOCKET_INVALIDO;
    }

    bool entrar(const std::string &usuario, const std::string &clave) {
        if (!orden("ENTRAR " + usuario + " " + clave, respuesta_)) return false;
        if (respuesta_.rfind("BIEN", 0) != 0) return false;
        usuario_ = usuario;
        administrador_ = respuesta_.find(" administrador") != std::string::npos;
        return true;
    }

    bool administrador() const { return administrador_; }

    bool crear(const std::string &sala, bool publica, const std::string &codec = "pcm16e",
               const std::string &codigo = "") {
        if (!orden("CREAR " + sala + " " + (publica ? "publica" : "privada") + " " + codec +
                       (codigo.empty() ? "" : " " + codigo), respuesta_))
            return false;
        return respuesta_.rfind("HECHA", 0) == 0;
    }

    bool unirse(const std::string &sala, const std::string &secreto = "-") {
        if (!orden("SALA " + sala + " " + secreto, respuesta_)) return false;
        if (respuesta_.rfind("DENTRO", 0) != 0) return false;
        auto p = trocear(respuesta_);
        if (p.size() >= 3) codec_ = p[2];
        sala_ = sala;
        return true;
    }

    // Devuelve las lineas de LISTAR sin la cabecera.
    std::vector<std::string> listar() {
        std::vector<std::string> salas;
        if (!orden("LISTAR", respuesta_)) return salas;
        auto p = trocear(respuesta_);
        if (p.size() < 2) return salas;
        int n = std::atoi(p[1].c_str());
        for (int i = 0; i < n; ++i) {
            std::string l;
            if (!leer_linea(l, 2000)) break;
            salas.push_back(l);
        }
        return salas;
    }

    // ---------- cuentas (solo el administrador) ----------

    // Alta de una cuenta. La cuenta queda pendiente y devuelve su enlace de activacion.
    bool alta(const std::string &usuario, const std::string &clave, bool administrador,
              std::string &enlace) {
        enlace.clear();
        if (!orden("ALTA " + usuario + " " + clave +
                       (administrador ? " administrador" : " usuario"),
                   respuesta_))
            return false;
        if (respuesta_.rfind("BIEN", 0) != 0) return false;
        size_t pos = respuesta_.find("activar ");
        if (pos != std::string::npos) enlace = respuesta_.substr(pos + 8);
        return true;
    }

    bool estado(const std::string &usuario, bool activada) {
        return orden("ESTADO " + usuario + " " + (activada ? "activada" : "pendiente"),
                     respuesta_) &&
               respuesta_.rfind("BIEN", 0) == 0;
    }

    bool permiso(const std::string &usuario, bool crear) {
        return orden("PERMISO " + usuario + " " + (crear ? "crear" : "no-crear"), respuesta_) &&
               respuesta_.rfind("BIEN", 0) == 0;
    }

    bool cuota(const std::string &usuario, int megas) {
        return orden("CUOTA " + usuario + " " + std::to_string(megas), respuesta_) &&
               respuesta_.rfind("BIEN", 0) == 0;
    }

    bool baja(const std::string &usuario) {
        return orden("BAJA " + usuario, respuesta_) && respuesta_.rfind("BIEN", 0) == 0;
    }

    // Lista de cuentas, una linea por cuenta tal como las manda el servidor.
    std::vector<std::string> cuentas() {
        std::vector<std::string> lista;
        if (!orden("CUENTAS", respuesta_)) return lista;
        if (respuesta_.rfind("ERROR", 0) == 0) return lista;
        if (respuesta_ == "FIN") return lista;
        lista.push_back(respuesta_);
        std::string linea;
        while (leer_linea(linea, 3000)) {
            if (linea == "FIN") break;
            lista.push_back(linea);
        }
        return lista;
    }

    // ---------- enlaces ----------

    // Pide al servidor el enlace de invitacion de una sala. El servidor lo firma
    // con su secreto, asi que la aplicacion no necesita tenerlo.
    bool enlace(const std::string &sala, const std::string &rol, const std::string &caduca,
                std::string &web, std::string &aplicacion) {
        web.clear();
        aplicacion.clear();
        if (!orden("ENLACE " + sala + " " + rol + " " + caduca, respuesta_)) return false;
        if (respuesta_.rfind("BIEN", 0) != 0) return false;
        auto p = trocear(respuesta_);  // BIEN enlace <web> <aplicacion>
        if (p.size() < 4) return false;
        web = p[2];
        aplicacion = p[3];
        return true;
    }

    bool chat(const std::string &texto) { return orden("CHAT " + texto, respuesta_); }
    bool privado(const std::string &usuario, const std::string &texto) {
        return orden("PRIVADO " + usuario + " " + texto, respuesta_) &&
               respuesta_.rfind("BIEN", 0) == 0;
    }

    // Manda un archivo por trozos a "sala" o a un usuario.
    bool enviar_archivo(const std::string &nombre, const std::string &destino,
                        const std::vector<char> &datos) {
        if (!orden("ARCHIVO " + nombre + " " + destino + " " + std::to_string(datos.size()),
                   respuesta_))
            return false;
        if (respuesta_.rfind("LISTO", 0) != 0) return false;
        std::string id = respuesta_.substr(6);
        size_t enviado = 0;
        const size_t trozo = 32 * 1024;
        while (enviado < datos.size()) {
            size_t n = std::min(trozo, datos.size() - enviado);
            std::string parte(datos.data() + enviado, n);
            if (!orden("TROZO " + id + " " + b64url_encode(parte), respuesta_)) return false;
            if (respuesta_.rfind("BIEN", 0) != 0) return false;
            enviado += n;
        }
        return orden("FIN " + id, respuesta_) && respuesta_.rfind("BIEN", 0) == 0;
    }

    // Audio: manda un paquete de 20 ms de PCM (entrelazado si es estereo).
    bool enviar_audio(const int16_t *muestras, size_t valores) {
        uint8_t codec = PCM16E;
        if (codec_ == "pcm16") codec = PCM16K;
        else if (codec_ == "pcm48") codec = PCM48K;
        else if (codec_ == "pcm48e") codec = PCM48E;
        uint8_t paquete[CABECERA + 4096];
        std::memcpy(paquete, MAGIA, 4);
        paquete[4] = 1;
        paquete[5] = codec;
        paquete[6] = 0;
        paquete[7] = 0;
        escribir_u32(paquete + 8, sesion_);
        escribir_u32(paquete + 12, ++secuencia_);
        size_t bytes = valores * 2;
        if (bytes > 4096) return false;
        std::memcpy(paquete + CABECERA, muestras, bytes);
        return ::sendto(udp_, reinterpret_cast<const char *>(paquete), CABECERA + bytes, 0,
                        reinterpret_cast<sockaddr *>(&destino_), sizeof(destino_)) > 0;
    }

    // Recoge lo que llegue (audio y lineas de control). No bloquea.
    void atender(const Aviso &aviso) {
        for (int vuelta = 0; vuelta < 8; ++vuelta) {
            pollfd p[2];
            p[0] = {udp_, POLLIN, 0};
            p[1] = {fd_, POLLIN, 0};
            if (esperar(p, 2, 0) <= 0) return;
            if (p[0].revents & POLLIN) {
                uint8_t buf[8192];
                ssize_t n = ::recv(udp_, reinterpret_cast<char *>(buf), sizeof(buf), 0);
                if (n >= static_cast<ssize_t>(CABECERA) && std::memcmp(buf, MAGIA, 4) == 0 &&
                    audio_) {
                    audio_(reinterpret_cast<const int16_t *>(buf + CABECERA),
                           (static_cast<size_t>(n) - CABECERA) / 2);
                }
            }
            if (p[1].revents & (POLLIN | POLLHUP)) {
                char buf[65536];
                ssize_t n = ::recv(fd_, buf, sizeof(buf), 0);
                if (n <= 0) { fd_ = SOCKET_INVALIDO; return; }
                resto_.append(buf, static_cast<size_t>(n));
                size_t pos;
                while ((pos = resto_.find('\n')) != std::string::npos) {
                    std::string l = resto_.substr(0, pos);
                    resto_.erase(0, pos + 1);
                    if (!l.empty() && aviso) aviso(l);
                }
            }
        }
    }

    void al_recibir_audio(std::function<void(const int16_t *, size_t)> f) { audio_ = std::move(f); }
    void cerrar() {
        if (fd_ != SOCKET_INVALIDO) { orden("SALIR", respuesta_); cerrar_socket(fd_); fd_ = SOCKET_INVALIDO; }
        if (udp_ != SOCKET_INVALIDO) { cerrar_socket(udp_); udp_ = SOCKET_INVALIDO; }
    }

    uint32_t sesion() const { return sesion_; }
    const std::string &ultima_respuesta() const { return respuesta_; }
    const std::string &codec() const { return codec_; }

private:
    // Traduce el nombre del servidor a una dirección. Antes solo valía una IP,
    // que es lo que dejaba fuera a quien escribía el nombre del dominio.
    static bool resolver(const std::string &host, in_addr &salida) {
        addrinfo pistas{};
        pistas.ai_family = AF_INET;
        pistas.ai_socktype = SOCK_STREAM;
        addrinfo *lista = nullptr;
        if (::getaddrinfo(host.c_str(), nullptr, &pistas, &lista) != 0 || lista == nullptr)
            return false;
        salida = reinterpret_cast<sockaddr_in *>(lista->ai_addr)->sin_addr;
        ::freeaddrinfo(lista);
        return true;
    }

    bool orden(const std::string &linea, std::string &respuesta) {
        if (fd_ == SOCKET_INVALIDO) return false;
        std::string datos = linea + "\n";
        size_t enviado = 0;
        while (enviado < datos.size()) {
            ssize_t n = ::send(fd_, datos.data() + enviado, datos.size() - enviado, SIN_SIGPIPE);
            if (n <= 0) return false;
            enviado += static_cast<size_t>(n);
        }
        return leer_linea(respuesta, 3000);
    }

    bool leer_linea(std::string &linea, int milisegundos) {
        linea.clear();
        auto limite = std::chrono::steady_clock::now() + std::chrono::milliseconds(milisegundos);
        while (true) {
            auto restante = std::chrono::duration_cast<std::chrono::milliseconds>(
                limite - std::chrono::steady_clock::now()).count();
            if (restante <= 0) return false;
            pollfd p{fd_, POLLIN, 0};
            if (esperar(&p, 1, static_cast<int>(restante)) <= 0) return false;
            char c;
            ssize_t n = ::recv(fd_, &c, 1, 0);
            if (n <= 0) return false;
            if (c == '\n') return true;
            linea.push_back(c);
        }
    }

    static std::vector<std::string> trocear(const std::string &linea) {
        std::vector<std::string> p;
        std::string cur;
        for (char c : linea) {
            if (c == ' ') { if (!cur.empty()) { p.push_back(cur); cur.clear(); } }
            else cur.push_back(c);
        }
        if (!cur.empty()) p.push_back(cur);
        return p;
    }

    static constexpr socket_t SOCKET_INVALIDO =
#ifdef _WIN32
        INVALID_SOCKET;
#else
        -1;
#endif
    socket_t fd_ = SOCKET_INVALIDO;
    socket_t udp_ = SOCKET_INVALIDO;
    int puerto_audio_ = 0;
    uint32_t sesion_ = 0;
    uint32_t secuencia_ = 0;
    std::string host_;
    std::string usuario_;
    bool administrador_ = false;
    std::string sala_;
    std::string codec_ = "pcm16e";
    std::string resto_;
    std::string respuesta_;
    sockaddr_in destino_{};
    std::function<void(const int16_t *, size_t)> audio_;
};

} // namespace salas
