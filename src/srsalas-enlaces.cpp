// srsalas-enlaces
// Generador y verificador de enlaces de sala para "Salas" (Servicios de Radio).
// C++17, sin dependencias externas.
//
//   srsalas-enlaces crear --sala danza --rol invitado --caduca 24h
//       --base https://salas.serviciosderadio.com --secreto-file /etc/srsalas/clave
//   srsalas-enlaces verificar --url "https://salas.../s/danza?t=..." --secreto-file /etc/srsalas/clave
//   srsalas-enlaces codigo
//
// El enlace no necesita base de datos: el servidor lo valida recalculando el sello.
// Caducidad 0 = sin caducidad. El nonce permite revocar un enlace concreto.

#include "comun.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace salas;

namespace {

std::string leer_archivo(const std::string &ruta, bool &ok) {
    std::ifstream f(ruta, std::ios::binary);
    if (!f) { ok = false; return {}; }
    std::ostringstream ss;
    ss << f.rdbuf();
    ok = true;
    std::string s = ss.str();
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' '))
        s.pop_back();
    return s;
}

std::string iso_utc(long long epoch) {
    time_t t = static_cast<time_t>(epoch);
    struct tm tmv;
    gmtime_r(&t, &tmv);
    char buf[48];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    return buf;
}

std::string minusculas(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool sala_valida(const std::string &s) {
    if (s.size() < 2 || s.size() > 48) return false;
    if (s.front() == '-' || s.back() == '-') return false;
    for (char c : s) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}

std::string rol_codigo(const std::string &r) {
    if (r == "invitado") return "i";
    if (r == "moderador") return "m";
    if (r == "oyente") return "o";
    return "";
}

std::string rol_nombre(char c) {
    if (c == 'i') return "invitado";
    if (c == 'm') return "moderador";
    if (c == 'o') return "oyente";
    return "desconocido";
}

std::string modo_codigo(const std::string &m) {
    if (m == "publica" || m == "pública") return "p";
    if (m == "privada") return "x";
    return "";
}

std::string modo_nombre(char c) {
    if (c == 'p') return "publica";
    if (c == 'x') return "privada";
    return "desconocido";
}

bool parse_duracion(const std::string &s, long long &seg) {
    if (s.empty()) return false;
    char unidad = s.back();
    std::string num = s;
    long long mult = 1;
    if (unidad == 's') { mult = 1; num = s.substr(0, s.size() - 1); }
    else if (unidad == 'm') { mult = 60; num = s.substr(0, s.size() - 1); }
    else if (unidad == 'h') { mult = 3600; num = s.substr(0, s.size() - 1); }
    else if (unidad == 'd') { mult = 86400; num = s.substr(0, s.size() - 1); }
    if (num.empty()) return false;
    for (char c : num) if (c < '0' || c > '9') return false;
    seg = std::stoll(num) * mult;
    return true;
}

std::string nonce_hex(size_t bytes) {
    std::random_device rd;
    std::string raw;
    for (size_t i = 0; i < bytes; ++i) raw.push_back(static_cast<char>(rd() & 0xff));
    return to_hex(reinterpret_cast<const uint8_t *>(raw.data()), raw.size());
}

void uso() {
    std::cout <<
        "srsalas-enlaces: generador y verificador de enlaces de sala\n"
        "\n"
        "  srsalas-enlaces crear --sala NOMBRE --rol invitado|moderador|oyente\n"
        "      [--modo publica|privada] [--caduca 24h|90m|7d] [--sin-caducidad]\n"
        "      [--base URL] [--secreto-file RUTA]\n"
        "  srsalas-enlaces verificar --url URL_O_TOKEN [--secreto-file RUTA]\n"
        "  srsalas-enlaces codigo [--longitud 6]\n"
        "\n"
        "El secreto tambien puede venir en la variable SRSALAS_SECRETO.\n"
        "Pruebas: --ahora EPOCH fija el reloj.\n";
}

bool partir_url(const std::string &url, std::string &sala, std::string &token) {
    std::string u = url;
    size_t q = u.find("?t=");
    if (q == std::string::npos) { token = u; sala.clear(); return true; }
    token = u.substr(q + 3);
    size_t amp = token.find('&');
    if (amp != std::string::npos) token = token.substr(0, amp);
    std::string base = u.substr(0, q);
    size_t pos = base.find("/s/");
    if (pos != std::string::npos) {
        sala = base.substr(pos + 3);
        size_t barra = sala.find('/');
        if (barra != std::string::npos) sala = sala.substr(0, barra);
    }
    return !token.empty();
}

std::string secreto_de(int argc, char **argv) {
    std::string ruta;
    for (int i = 2; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--secreto-file") ruta = argv[i + 1];
    if (!ruta.empty()) {
        bool ok = false;
        std::string s = leer_archivo(ruta, ok);
        if (!ok) { std::cerr << "error: no puedo leer el secreto en " << ruta << "\n"; exit(2); }
        if (s.size() < 16) { std::cerr << "error: el secreto es demasiado corto (minimo 16 bytes)\n"; exit(2); }
        return s;
    }
    const char *env = std::getenv("SRSALAS_SECRETO");
    if (env && *env) return std::string(env);
    std::cerr << "error: falta --secreto-file o SRSALAS_SECRETO\n";
    exit(2);
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) { uso(); return 2; }
    std::string cmd = argv[1];
    if (cmd == "--help" || cmd == "-h" || cmd == "ayuda") { uso(); return 0; }

    long long ahora = static_cast<long long>(time(nullptr));
    for (int i = 2; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--ahora") ahora = std::stoll(argv[i + 1]);

    if (cmd == "codigo") {
        int len = 6;
        for (int i = 2; i + 1 < argc; ++i)
            if (std::string(argv[i]) == "--longitud") len = std::stoi(argv[i + 1]);
        // Alfabeto sin caracteres que se confunden al dictar: 0/O, 1/l/I, 5/S.
        static const char *alf = "23456789abcdefghjkmnpqrtuvwxyz";
        const size_t n_alf = std::strlen(alf);
        std::random_device rd;
        std::string c;
        for (int i = 0; i < len; ++i) c.push_back(alf[rd() % n_alf]);
        std::cout << c << "\n";
        return 0;
    }

    std::string secreto = secreto_de(argc, argv);

    if (cmd == "crear") {
        std::string sala, rol, modo = "privada", caduca, base = "https://salas.serviciosderadio.com";
        bool sin_caducidad = false;
        for (int i = 2; i + 1 < argc; ++i) {
            std::string a = argv[i];
            if (a == "--sala") sala = minusculas(argv[i + 1]);
            else if (a == "--rol") rol = minusculas(argv[i + 1]);
            else if (a == "--modo") modo = minusculas(argv[i + 1]);
            else if (a == "--caduca") caduca = argv[i + 1];
            else if (a == "--base") base = argv[i + 1];
        }
        for (int i = 2; i < argc; ++i)
            if (std::string(argv[i]) == "--sin-caducidad") sin_caducidad = true;

        if (!sala_valida(sala)) {
            std::cerr << "error: sala no valida (minusculas, numeros y guiones, 2-48)\n";
            return 2;
        }
        std::string rc = rol_codigo(rol);
        if (rc.empty()) { std::cerr << "error: rol no valido\n"; return 2; }
        std::string mc = modo_codigo(modo);
        if (mc.empty()) { std::cerr << "error: modo no valido\n"; return 2; }

        DatosEnlace d;
        d.sala = sala;
        d.rol = rc[0];
        d.modo = mc[0];
        d.exp = 0;
        if (!sin_caducidad) {
            if (caduca.empty()) caduca = "24h";
            long long seg = 0;
            if (!parse_duracion(caduca, seg)) { std::cerr << "error: caducidad no valida\n"; return 2; }
            d.exp = ahora + seg;
        }

        std::string token = crear_token(secreto, d, nonce_hex(6));
        std::string base_limpia = base;
        while (!base_limpia.empty() && base_limpia.back() == '/') base_limpia.pop_back();

        std::cout << "enlace: " << base_limpia << "/s/" << sala << "?t=" << token << "\n";
        // El mismo enlace en formato de aplicacion: si la tiene instalada, la abre;
        // si no, el sistema cae en la web.
        std::cout << "enlace-app: salas://sala/" << sala << "?t=" << token << "\n";
        std::cout << "sala: " << sala << "\n";
        std::cout << "rol: " << rol_nombre(d.rol) << "\n";
        std::cout << "modo: " << modo_nombre(d.modo) << "\n";
        if (d.exp == 0) std::cout << "caduca: sin caducidad\n";
        else std::cout << "caduca: " << iso_utc(d.exp) << "\n";
        return 0;
    }

    if (cmd == "verificar") {
        std::string url;
        for (int i = 2; i + 1 < argc; ++i)
            if (std::string(argv[i]) == "--url") url = argv[i + 1];
        if (url.empty()) { std::cerr << "error: falta --url\n"; return 2; }

        std::string sala_url, token;
        if (!partir_url(url, sala_url, token)) { std::cout << "invalido: enlace sin token\n"; return 1; }

        DatosEnlace d;
        size_t punto = token.find('.');
        if (punto == std::string::npos) { std::cout << "invalido: formato\n"; return 1; }
        if (!verificar_token(secreto, token, sala_url, ahora, d)) {
            // Distinguir firma de caducidad ayuda a diagnosticar.
            std::string pb = token.substr(0, punto);
            std::string firma = token.substr(punto + 1);
            if (!constante_igual(firma, firmar(secreto, pb))) { std::cout << "invalido: firma\n"; return 1; }
            DatosEnlace d2;
            if (!verificar_token(secreto, token, "", 0, d2)) { std::cout << "invalido: formato\n"; return 1; }
            if (!sala_url.empty() && sala_url != d2.sala) { std::cout << "invalido: sala no coincide\n"; return 1; }
            std::cout << "invalido: caducado\n";
            return 1;
        }

        std::cout << "valido\n";
        std::cout << "sala: " << d.sala << "\n";
        std::cout << "rol: " << rol_nombre(d.rol) << "\n";
        std::cout << "modo: " << modo_nombre(d.modo) << "\n";
        if (d.exp == 0) std::cout << "caduca: sin caducidad\n";
        else std::cout << "caduca: " << iso_utc(d.exp) << "\n";
        return 0;
    }

    uso();
    return 2;
}
