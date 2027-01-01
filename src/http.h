// http.h - servidor HTTP minimo para la web de Servicios de Radio Talk.
//
// Sirve para lo que necesita la web de la fase 2 sin meter nginx ni PHP: la
// activacion de cuentas, la pagina del invitado y el panel salen del mismo
// programa que las salas. Aqui solo estan las piezas del protocolo HTTP; cada
// pagina la escribe servidor.cpp.

#pragma once

#include "comun.h"
#include "redes.h"

#include <cstddef>
#include <cstring>
#include <string>

#ifdef SRSALAS_TLS
#include <openssl/ssl.h>
#endif

namespace salas {

// Abre el puerto de la web. Devuelve false si no puede (puerto ocupado, etc.).
inline bool http_abrir(int puerto, socket_t &fd) {
    fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd == SOCKET_INVALIDO) return false;
    opcion_socket(fd, SOL_SOCKET, SO_REUSEADDR, 1);
    sockaddr_in dir{};
    dir.sin_family = AF_INET;
    dir.sin_addr.s_addr = htonl(INADDR_ANY);
    dir.sin_port = htons(static_cast<uint16_t>(puerto));
    if (::bind(fd, reinterpret_cast<sockaddr *>(&dir), static_cast<int>(sizeof(dir))) != 0) {
        cerrar_socket(fd);
        fd = SOCKET_INVALIDO;
        return false;
    }
    if (::listen(fd, 32) != 0) {
        cerrar_socket(fd);
        fd = SOCKET_INVALIDO;
        return false;
    }
    return true;
}

// Canal de la web: el socket de siempre y, cuando el servidor lleva
// certificado, la sesion TLS por encima. Todo lo que lee y escribe la web pasa
// por aqui, asi las paginas son las mismas con https y sin el.
struct CanalHttp {
    socket_t fd = SOCKET_INVALIDO;
#ifdef SRSALAS_TLS
    SSL *tls = nullptr;
#endif
};

inline ssize_t canal_leer(CanalHttp &canal, char *datos, size_t largo) {
#ifdef SRSALAS_TLS
    if (canal.tls) {
        int leidos = SSL_read(canal.tls, datos, static_cast<int>(largo));
        if (leidos > 0) return leidos;
        return SSL_get_error(canal.tls, leidos) == SSL_ERROR_ZERO_RETURN ? 0 : -1;
    }
#endif
    return ::recv(canal.fd, datos, largo, 0);
}

#ifdef SRSALAS_TLS
// Certificado y clave de la web. Se carga una vez al arrancar.
struct TlsWeb {
    SSL_CTX *contexto = nullptr;
};

inline bool tls_abrir(TlsWeb &tls, const std::string &certificado, const std::string &clave) {
    tls.contexto = SSL_CTX_new(TLS_server_method());
    if (!tls.contexto) return false;
    SSL_CTX_set_min_proto_version(tls.contexto, TLS1_2_VERSION);
    if (SSL_CTX_use_certificate_chain_file(tls.contexto, certificado.c_str()) != 1) return false;
    if (SSL_CTX_use_PrivateKey_file(tls.contexto, clave.c_str(), SSL_FILETYPE_PEM) != 1) return false;
    return SSL_CTX_check_private_key(tls.contexto) == 1;
}

inline bool tls_aceptar(TlsWeb &tls, CanalHttp &canal) {
    if (!tls.contexto) return true;
    canal.tls = SSL_new(tls.contexto);
    if (!canal.tls) return false;
    SSL_set_fd(canal.tls, static_cast<int>(canal.fd));
    return SSL_accept(canal.tls) == 1;
}
#endif

inline void canal_cerrar(CanalHttp &canal) {
#ifdef SRSALAS_TLS
    if (canal.tls) {
        SSL_shutdown(canal.tls);
        SSL_free(canal.tls);
        canal.tls = nullptr;
    }
#endif
    if (canal.fd != SOCKET_INVALIDO) cerrar_socket(canal.fd);
    canal.fd = SOCKET_INVALIDO;
}

struct PeticionHttp {
    std::string crudo;   // la peticion entera, que el WebSocket necesita
    std::string metodo;
    std::string ruta;
    std::string consulta;
};

inline std::string url_decodificar(const std::string &texto) {
    std::string salida;
    for (size_t i = 0; i < texto.size(); ++i) {
        if (texto[i] == '+') {
            salida.push_back(' ');
        } else if (texto[i] == '%' && i + 2 < texto.size()) {
            auto valor = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int alto = valor(texto[i + 1]), bajo = valor(texto[i + 2]);
            if (alto >= 0 && bajo >= 0) {
                salida.push_back(static_cast<char>(alto * 16 + bajo));
                i += 2;
            } else {
                salida.push_back(texto[i]);
            }
        } else {
            salida.push_back(texto[i]);
        }
    }
    return salida;
}

// Lee la peticion (una peticion GET cabe en un paquete, pero se intenta tres veces).
inline PeticionHttp http_leer_peticion(CanalHttp &canal) {
    PeticionHttp p;
    std::string datos;
    char buf[4096];
    for (int intento = 0; intento < 3; ++intento) {
        ssize_t n = canal_leer(canal, buf, sizeof(buf));
        if (n <= 0) break;
        datos.append(buf, static_cast<size_t>(n));
        if (datos.find("\r\n\r\n") != std::string::npos || datos.size() > 8192) break;
    }
    p.crudo = datos;
    size_t fin = datos.find("\r\n");
    std::string linea = datos.substr(0, fin == std::string::npos ? datos.size() : fin);
    size_t primero = linea.find(' ');
    if (primero == std::string::npos) return p;
    p.metodo = linea.substr(0, primero);
    size_t segundo = linea.find(' ', primero + 1);
    std::string destino = linea.substr(primero + 1,
                                       segundo == std::string::npos ? std::string::npos
                                                                    : segundo - primero - 1);
    size_t interrogacion = destino.find('?');
    p.ruta = destino.substr(0, interrogacion);
    if (interrogacion != std::string::npos) p.consulta = destino.substr(interrogacion + 1);
    return p;
}

// Valor de un parametro de la consulta (?a=1&b=2).
inline std::string parametro(const std::string &consulta, const std::string &nombre) {
    size_t pos = 0;
    while (pos < consulta.size()) {
        size_t fin = consulta.find('&', pos);
        std::string trozo = consulta.substr(pos, fin == std::string::npos ? std::string::npos
                                                                          : fin - pos);
        size_t igual = trozo.find('=');
        if (igual != std::string::npos && trozo.substr(0, igual) == nombre)
            return url_decodificar(trozo.substr(igual + 1));
        if (fin == std::string::npos) break;
        pos = fin + 1;
    }
    return std::string();
}

inline void http_responder(CanalHttp &canal, int codigo, const std::string &tipo,
                           const std::string &cuerpo) {
    const char *estado = "200 OK";
    if (codigo == 404) estado = "404 Not Found";
    else if (codigo == 400) estado = "400 Bad Request";
    else if (codigo == 405) estado = "405 Method Not Allowed";
    std::string todo = "HTTP/1.1 " + std::string(estado) + "\r\nContent-Type: " + tipo +
                       "\r\nContent-Length: " + std::to_string(cuerpo.size()) +
                       "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + cuerpo;
    size_t enviado = 0;
    while (enviado < todo.size()) {
        ssize_t n;
#ifdef SRSALAS_TLS
        if (canal.tls)
            n = SSL_write(canal.tls, todo.data() + enviado,
                          static_cast<int>(todo.size() - enviado));
        else
#endif
            n = ::send(canal.fd, todo.data() + enviado, todo.size() - enviado, SIN_SIGPIPE);
        if (n <= 0) break;
        enviado += static_cast<size_t>(n);
    }
}

// ---------- WebSocket ----------
//
// La pagina del invitado recibe el audio por WebSocket, que es lo unico que
// hablan todos los navegadores sin montar WebRTC.

inline std::string cabecera_http(const std::string &peticion, const std::string &nombre) {
    std::string buscar = nombre + ":";
    size_t pos = 0;
    while (pos < peticion.size()) {
        size_t fin = peticion.find("\r\n", pos);
        std::string linea = peticion.substr(pos, fin == std::string::npos ? std::string::npos
                                                                          : fin - pos);
        if (linea.size() > buscar.size()) {
            bool igual = true;
            for (size_t i = 0; i < buscar.size(); ++i) {
                char a = linea[i], b = buscar[i];
                if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
                if (a != b) { igual = false; break; }
            }
            if (igual) {
                size_t ini = buscar.size();
                while (ini < linea.size() && (linea[ini] == ' ' || linea[ini] == '\t')) ++ini;
                return linea.substr(ini);
            }
        }
        if (fin == std::string::npos) break;
        pos = fin + 2;
    }
    return std::string();
}

// Contesta el saludo del navegador y deja el canal abierto.
inline bool ws_aceptar(CanalHttp &canal, const std::string &peticion) {
    std::string clave = cabecera_http(peticion, "Sec-WebSocket-Key");
    if (clave.empty()) return false;
    std::string aceptado = b64_encode(sha1(clave + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
    std::string respuesta = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                            "Connection: Upgrade\r\nSec-WebSocket-Accept: " + aceptado + "\r\n\r\n";
    size_t enviado = 0;
    while (enviado < respuesta.size()) {
        ssize_t n;
#ifdef SRSALAS_TLS
        if (canal.tls)
            n = SSL_write(canal.tls, respuesta.data() + enviado,
                          static_cast<int>(respuesta.size() - enviado));
        else
#endif
            n = ::send(canal.fd, respuesta.data() + enviado, respuesta.size() - enviado, SIN_SIGPIPE);
        if (n <= 0) return false;
        enviado += static_cast<size_t>(n);
    }
    return true;
}

inline bool canal_enviar(CanalHttp &canal, const std::string &datos) {
    size_t enviado = 0;
    while (enviado < datos.size()) {
        ssize_t n;
#ifdef SRSALAS_TLS
        if (canal.tls)
            n = SSL_write(canal.tls, datos.data() + enviado, static_cast<int>(datos.size() - enviado));
        else
#endif
            n = ::send(canal.fd, datos.data() + enviado, datos.size() - enviado, SIN_SIGPIPE);
        if (n <= 0) return false;
        enviado += static_cast<size_t>(n);
    }
    return true;
}

// Una trama de WebSocket desde el servidor (sin mascara).
inline std::string ws_trama(const std::string &datos, uint8_t tipo) {
    std::string t;
    t.push_back(static_cast<char>(0x80 | tipo));
    size_t n = datos.size();
    if (n < 126) {
        t.push_back(static_cast<char>(n));
    } else if (n < 65536) {
        t.push_back(static_cast<char>(126));
        t.push_back(static_cast<char>((n >> 8) & 0xFF));
        t.push_back(static_cast<char>(n & 0xFF));
    } else {
        t.push_back(static_cast<char>(127));
        for (int i = 7; i >= 0; --i) t.push_back(static_cast<char>((static_cast<uint64_t>(n) >> (i * 8)) & 0xFF));
    }
    t += datos;
    return t;
}

// Página sencilla y accesible: letra grande, sin adornos y sin nada que el lector
// de pantalla tenga que saltarse.
inline std::string pagina_html(const std::string &titulo, const std::string &cuerpo) {
    return "<!DOCTYPE html>\n<html lang=\"es\">\n<head>\n<meta charset=\"utf-8\">\n"
           "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
           "<title>" + titulo + " - Servicios de Radio Talk</title>\n"
           "<style>body{font-family:system-ui,sans-serif;font-size:1.25rem;line-height:1.6;"
           "max-width:38rem;margin:2rem auto;padding:0 1rem;color:#111;background:#fff}"
           "h1{font-size:1.8rem}a{color:#0b5}button,input{font-size:1.1rem;padding:.6rem;"
           "margin:.3rem 0}label{display:block;margin-top:1rem}</style>\n</head>\n<body>\n"
           "<h1>" + titulo + "</h1>\n" + cuerpo + "\n</body>\n</html>\n";
}

} // namespace salas
