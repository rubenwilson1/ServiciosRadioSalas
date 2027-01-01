// comun.h - piezas compartidas de Salas (Servicios de Radio)
// SHA-256, HMAC, base64url, enlaces de sala y cabecera del audio.
// Cabecera con funciones inline: se incluye en varios programas sin libreria.

#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

namespace salas {

// ---------- SHA-256 ----------

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

inline std::array<uint8_t, 32> sha256(const std::string &data) {
    static const uint32_t K[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
        0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
        0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
        0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
        0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
        0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                     0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    std::string msg = data;
    uint64_t bitlen = static_cast<uint64_t>(data.size()) * 8ULL;
    msg.push_back(static_cast<char>(0x80));
    while (msg.size() % 64 != 56) msg.push_back(static_cast<char>(0x00));
    for (int i = 7; i >= 0; --i)
        msg.push_back(static_cast<char>((bitlen >> (i * 8)) & 0xff));

    for (size_t off = 0; off < msg.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(static_cast<uint8_t>(msg[off + i * 4])) << 24) |
                   (static_cast<uint32_t>(static_cast<uint8_t>(msg[off + i * 4 + 1])) << 16) |
                   (static_cast<uint32_t>(static_cast<uint8_t>(msg[off + i * 4 + 2])) << 8) |
                   (static_cast<uint32_t>(static_cast<uint8_t>(msg[off + i * 4 + 3])));
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    std::array<uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i) {
        out[i * 4] = static_cast<uint8_t>((h[i] >> 24) & 0xff);
        out[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xff);
        out[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xff);
        out[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xff);
    }
    return out;
}

inline std::string to_hex(const uint8_t *p, size_t n) {
    static const char *d = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        s.push_back(d[(p[i] >> 4) & 0xf]);
        s.push_back(d[p[i] & 0xf]);
    }
    return s;
}

inline std::array<uint8_t, 32> hmac_sha256(const std::string &key, const std::string &msg) {
    std::string k = key;
    if (k.size() > 64) {
        auto h = sha256(k);
        k.assign(reinterpret_cast<const char *>(h.data()), h.size());
    }
    k.resize(64, '\0');
    std::string inner(64, '\0'), outer(64, '\0');
    for (size_t i = 0; i < 64; ++i) {
        inner[i] = static_cast<char>(static_cast<uint8_t>(k[i]) ^ 0x36);
        outer[i] = static_cast<char>(static_cast<uint8_t>(k[i]) ^ 0x5c);
    }
    auto h1 = sha256(inner + msg);
    std::string h1s(reinterpret_cast<const char *>(h1.data()), h1.size());
    return sha256(outer + h1s);
}

// ---------- SHA-1 y base64 normal (los pide el WebSocket) ----------

inline std::string sha1(const std::string &in) {
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::string m = in;
    uint64_t bits = static_cast<uint64_t>(in.size()) * 8;
    m.push_back(static_cast<char>(0x80));
    while (m.size() % 64 != 56) m.push_back('\0');
    for (int i = 7; i >= 0; --i) m.push_back(static_cast<char>((bits >> (i * 8)) & 0xFF));
    for (size_t bloque = 0; bloque < m.size(); bloque += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            const unsigned char *q = reinterpret_cast<const unsigned char *>(m.data() + bloque + i * 4);
            w[i] = (static_cast<uint32_t>(q[0]) << 24) | (static_cast<uint32_t>(q[1]) << 16) |
                   (static_cast<uint32_t>(q[2]) << 8) | static_cast<uint32_t>(q[3]);
        }
        for (int i = 16; i < 80; ++i) {
            uint32_t v = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
            w[i] = (v << 1) | (v >> 31);
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | ((~b) & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            uint32_t t = ((a << 5) | (a >> 27)) + f + e + k + w[i];
            e = d; d = c; c = (b << 30) | (b >> 2); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string salida;
    for (int i = 0; i < 5; ++i)
        for (int j = 3; j >= 0; --j)
            salida.push_back(static_cast<char>((h[i] >> (j * 8)) & 0xFF));
    return salida;
}

inline std::string b64_encode(const std::string &in) {
    static const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string salida;
    size_t i = 0;
    while (i + 2 < in.size()) {
        uint32_t v = (static_cast<uint8_t>(in[i]) << 16) | (static_cast<uint8_t>(in[i + 1]) << 8) |
                     static_cast<uint8_t>(in[i + 2]);
        salida.push_back(t[(v >> 18) & 63]);
        salida.push_back(t[(v >> 12) & 63]);
        salida.push_back(t[(v >> 6) & 63]);
        salida.push_back(t[v & 63]);
        i += 3;
    }
    if (i + 1 == in.size()) {
        uint32_t v = static_cast<uint8_t>(in[i]) << 16;
        salida.push_back(t[(v >> 18) & 63]);
        salida.push_back(t[(v >> 12) & 63]);
        salida += "==";
    } else if (i + 2 == in.size()) {
        uint32_t v = (static_cast<uint8_t>(in[i]) << 16) | (static_cast<uint8_t>(in[i + 1]) << 8);
        salida.push_back(t[(v >> 18) & 63]);
        salida.push_back(t[(v >> 12) & 63]);
        salida.push_back(t[(v >> 6) & 63]);
        salida.push_back('=');
    }
    return salida;
}

// ---------- base64url ----------

inline std::string b64url_encode(const std::string &in) {
    static const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    size_t i = 0;
    while (i + 2 < in.size()) {
        uint32_t n = (static_cast<uint8_t>(in[i]) << 16) |
                     (static_cast<uint8_t>(in[i + 1]) << 8) |
                     static_cast<uint8_t>(in[i + 2]);
        out.push_back(t[(n >> 18) & 63]);
        out.push_back(t[(n >> 12) & 63]);
        out.push_back(t[(n >> 6) & 63]);
        out.push_back(t[n & 63]);
        i += 3;
    }
    if (i + 1 == in.size()) {
        uint32_t n = static_cast<uint32_t>(static_cast<uint8_t>(in[i])) << 16;
        out.push_back(t[(n >> 18) & 63]);
        out.push_back(t[(n >> 12) & 63]);
    } else if (i + 2 == in.size()) {
        uint32_t n = (static_cast<uint32_t>(static_cast<uint8_t>(in[i])) << 16) |
                     (static_cast<uint32_t>(static_cast<uint8_t>(in[i + 1])) << 8);
        out.push_back(t[(n >> 18) & 63]);
        out.push_back(t[(n >> 12) & 63]);
        out.push_back(t[(n >> 6) & 63]);
    }
    return out;
}

inline int b64url_val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '-') return 62;
    if (c == '_') return 63;
    return -1;
}

inline bool b64url_decode(const std::string &in, std::string &out) {
    out.clear();
    uint32_t buf = 0;
    int bits = 0;
    for (char c : in) {
        if (c == '=') continue;  // se acepta el relleno y se ignora
        int v = b64url_val(c);
        if (v < 0) return false;
        buf = (buf << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buf >> bits) & 0xff));
        }
    }
    return true;
}

inline bool constante_igual(const std::string &a, const std::string &b) {
    if (a.size() != b.size()) return false;
    unsigned char r = 0;
    for (size_t i = 0; i < a.size(); ++i)
        r |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    return r == 0;
}

// ---------- enlaces de sala ----------

struct DatosEnlace {
    std::string sala;
    char rol = 'i';   // i invitado, m moderador, o oyente
    char modo = 'x';  // p publica, x privada
    long long exp = 0; // 0 = sin caducidad
};

inline std::string firmar(const std::string &secreto, const std::string &payload_b64) {
    auto mac = hmac_sha256(secreto, payload_b64);
    return b64url_encode(std::string(reinterpret_cast<const char *>(mac.data()), mac.size()));
}

inline std::string crear_token(const std::string &secreto, const DatosEnlace &d, const std::string &nonce) {
    std::string payload = "v1|" + d.sala + "|" + d.rol + "|" + d.modo + "|" +
                          std::to_string(d.exp) + "|" + nonce;
    std::string pb = b64url_encode(payload);
    return pb + "." + firmar(secreto, pb);
}

// Devuelve true y rellena d si el token es valido para esa sala y no ha caducado.
inline bool verificar_token(const std::string &secreto, const std::string &token,
                            const std::string &sala_esperada, long long ahora, DatosEnlace &d) {
    size_t punto = token.find('.');
    if (punto == std::string::npos) return false;
    std::string pb = token.substr(0, punto);
    std::string firma = token.substr(punto + 1);
    if (!constante_igual(firma, firmar(secreto, pb))) return false;

    std::string payload;
    if (!b64url_decode(pb, payload)) return false;

    std::vector<std::string> f;
    std::string cur;
    for (char c : payload) {
        if (c == '|') { f.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    f.push_back(cur);
    if (f.size() != 6 || f[0] != "v1") return false;
    if (!sala_esperada.empty() && f[1] != sala_esperada) return false;

    d.sala = f[1];
    d.rol = f[2].empty() ? 'i' : f[2][0];
    d.modo = f[3].empty() ? 'x' : f[3][0];
    try { d.exp = std::stoll(f[4]); } catch (...) { return false; }
    if (d.exp != 0 && ahora >= d.exp) return false;
    return true;
}

// ---------- activacion de cuentas ----------

inline std::string crear_token_activacion(const std::string &secreto, const std::string &usuario,
                                          long long exp, const std::string &nonce) {
    std::string payload = "act1|" + usuario + "|" + std::to_string(exp) + "|" + nonce;
    std::string pb = b64url_encode(payload);
    return pb + "." + firmar(secreto, pb);
}

inline bool verificar_token_activacion(const std::string &secreto, const std::string &token,
                                       long long ahora, std::string &usuario) {
    size_t punto = token.find('.');
    if (punto == std::string::npos) return false;
    std::string pb = token.substr(0, punto);
    if (!constante_igual(token.substr(punto + 1), firmar(secreto, pb))) return false;
    std::string payload;
    if (!b64url_decode(pb, payload)) return false;
    std::vector<std::string> f;
    std::string cur;
    for (char c : payload) {
        if (c == '|') { f.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    f.push_back(cur);
    if (f.size() != 4 || f[0] != "act1") return false;
    long long exp = 0;
    try { exp = std::stoll(f[2]); } catch (...) { return false; }
    if (exp != 0 && ahora >= exp) return false;
    usuario = f[1];
    return true;
}

// ---------- audio ----------

static const size_t CABECERA = 16;
static const char MAGIA[5] = "SRA1";
enum Codec : uint8_t { PCM16K = 1, PCM48K = 2, MP3 = 3, PCM16E = 4, PCM48E = 5 };

inline void escribir_u32(uint8_t *p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xff);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xff);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xff);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xff);
}
inline uint32_t leer_u32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

// 20 ms por paquete
inline size_t muestras_por_paquete(uint8_t codec) {
    if (codec == PCM16K || codec == PCM16E) return 320;  // 16000 * 0,02
    if (codec == PCM48K || codec == PCM48E) return 960;  // 48000 * 0,02
    return 0;
}

inline int canales(uint8_t codec) {
    return (codec == PCM16E || codec == PCM48E) ? 2 : 1;
}

// Muestras totales del paquete, contando los dos canales si es estereo.
inline size_t valores_por_paquete(uint8_t codec) {
    return muestras_por_paquete(codec) * static_cast<size_t>(canales(codec));
}

inline size_t bytes_pcm(uint8_t codec) { return valores_por_paquete(codec) * 2; }

inline uint32_t kbps_pcm(uint8_t codec) {
    if (codec == PCM16K) return 16000 * 16 / 1000;  // 256
    if (codec == PCM16E) return 16000 * 16 * 2 / 1000;  // 512
    if (codec == PCM48K) return 48000 * 16 / 1000;  // 768
    if (codec == PCM48E) return 48000 * 16 * 2 / 1000;  // 1536
    return 0;
}

inline std::string nombre_codec(uint8_t c) {
    if (c == PCM16K) return "pcm16";
    if (c == PCM48K) return "pcm48";
    if (c == PCM16E) return "pcm16e";
    if (c == PCM48E) return "pcm48e";
    if (c == MP3) return "mp3";
    return "desconocido";
}

inline bool codec_desde_nombre(const std::string &s, uint8_t &c) {
    if (s == "pcm16") { c = PCM16K; return true; }
    if (s == "pcm48") { c = PCM48K; return true; }
    if (s == "pcm16e" || s == "pcm16estereo" || s == "pcm16e-est") { c = PCM16E; return true; }
    if (s == "pcm48e" || s == "pcm48estereo" || s == "pcm48e-est") { c = PCM48E; return true; }
    if (s == "mp3") { c = MP3; return true; }
    return false;
}

} // namespace salas
