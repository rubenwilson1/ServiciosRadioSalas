// srsalas-servidor
// Servidor de salas de audio de Servicios de Radio (fase 1).
//
// - Control por TCP, texto, una orden por linea.
// - Audio por UDP, paquetes de 20 ms, PCM 16 kHz (por defecto) o 48 kHz.
// - El servidor mezcla: cada persona manda un flujo y recibe una sola mezcla.
//
// Uso:
//   srsalas-servidor --control 9444 --audio 9445 --secreto-file /etc/srsalas/clave
//
// Ordenes del cliente:
//   HOLA 1                          -> BIEN <sesion> <puerto-audio> <codecs>
//   ADMIN <clave>                   -> BIEN administrador / ERROR sin-permiso
//   ENTRAR <usuario> <clave>        -> BIEN <usuario> [administrador] / ERROR credenciales
//   ALTA <usuario> <clave> [administrador|usuario]  (solo administrador) -> BIEN alta
//   BAJA <usuario>                  (solo administrador) -> BIEN baja
//   CUENTAS                         (solo administrador) -> CUENTA <usuario> <rol> <estado> <permiso> <usado>de<cuota> ... FIN
//   CUOTA <usuario> <megas>         (solo administrador) -> BIEN cuota <usuario> <megas>MB
//   (lo privado que llega a un usuario desconectado se guarda y se entrega al entrar)
//   ACTIVAR <token>                 -> BIEN activada <usuario> / ERROR token
//   ESTADO <usuario> <activada|pendiente>  (solo administrador) -> BIEN estado
//   PERMISO <usuario> <crear|no-crear>     (solo administrador) -> BIEN permiso
//   CREAR <sala> <publica|privada> [pcm16|pcm16e|pcm48|pcm48e] [codigo] -> HECHA <sala> <codigo|->
//   SALA <sala> <codigo|->          -> DENTRO <sala> <codec> <personas>
//   NOMBRE <texto>                  -> BIEN
//   LISTAR                          -> SALAS <n> y una linea por sala
//   ESTADISTICAS                    -> una linea por sala con kbps por oyente
//   SOLICITUDES                     (solo administrador) -> SOLICITUD <sala> <usuario> ... FIN
//   APROBAR <sala>                  (solo administrador) -> BIEN aprobada <sala>
//   RECHAZAR <sala>                 (solo administrador) -> BIEN rechazada <sala>
//   CHAT <texto>                    -> a los de tu sala: CHAT <sala> <nombre> <texto>
//   PRIVADO <usuario> <texto>       -> al destinatario: PRIVADO <de> <texto>
//   ARCHIVO <nombre> <sala|usuario> <base64>  -> al destinatario: ARCHIVO <de> <nombre> <bytes> <base64>
//   USUARIOS                        -> USUARIOS <n> <nombre>[,<nombre>...]
//                                      (solo los de tu sala; el administrador ve a todos con su sala)
//   NIVELES <sala>                  -> NIVEL <sesion> <nombre> <nivel 0-32767> ... FIN
//   MODERAR <sala> <silenciar|devolver|expulsar|moderador|quitar-moderador> <sesion>
//                                   -> BIEN / ERROR sin-permiso
//   SALIR                           -> ADIOST

#include "comun.h"
#include "http.h"
#ifdef SRSALAS_SIN_MP3
#include "mp3-nulo.h"
#else
#include "mp3.h"
#endif
#include "redes.h"

#include <chrono>
#include <filesystem>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace salas;

namespace {

struct Miembro {
    socket_t fd = SOCKET_INVALIDO;
    uint32_t sesion = 0;
    std::string nombre;
    std::string ip;
    std::string sala;
    std::string entrada;          // lo que llega sin nueva linea
    bool en_sala = false;
    sockaddr_in origen{};
    bool origen_conocido = false;
    DecodificadorMp3 decodificador;
    std::vector<int16_t> pcm_mp3;
    CodificadorMp3 codificador;
    bool administrador = false;   // clave de administracion del servicio
    std::string usuario;          // cuenta registrada, si la hay
    bool moderador = false;
    std::string sala_creada;      // la privada que creo, si creo alguna
    bool silenciado = false;
    double nivel = 0.0;
    uint32_t ultima_seq = 0;
    bool tiene_frame = false;
    std::vector<int16_t> frame;
    std::chrono::steady_clock::time_point ultimo_frame{};
};

struct Sala {
    std::string nombre;
    std::string dueno;   // usuario que la pidio y tiene permiso del administrador
    bool publica = true;
    std::string codigo;
    uint8_t codec = PCM16E;
    std::vector<std::shared_ptr<Miembro>> miembros;
};

struct Cuenta {
    std::string sal;
    std::string hash;
    bool admin = false;
    bool activada = false;
    bool puede_crear = false;   // permiso para crear salas, lo da el administrador
    long long cuota_bytes = 20LL * 1024 * 1024;  // cuota de archivos, 20 MB por defecto
    long long usado_bytes = 0;
};

struct Transferencia {
    std::string id;
    std::string de;
    std::string destino;   // "sala" o un usuario
    std::string nombre;
    size_t total = 0;
    size_t recibido = 0;
    std::string ruta;
    bool en_cola = false;  // el destinatario estaba desconectado
};

// Quien escucha desde la pagina web. De momento solo escucha: el microfono
// del navegador es el paso siguiente.
struct Invitado {
    CanalHttp canal;
    std::string sala;
    std::string nombre;
    std::string cola;    // tramas ya montadas que faltan por salir
    bool muerto = false;
};

struct Servidor {
    socket_t fd_control = SOCKET_INVALIDO;
    socket_t fd_audio = SOCKET_INVALIDO;
    socket_t fd_web = SOCKET_INVALIDO;
    std::string web_certificado;
    std::string web_clave;
#ifdef SRSALAS_TLS
    TlsWeb tls;
#endif
    uint16_t puerto_audio = 0;
    std::string secreto;
    size_t maximo_por_sala = 32;
    std::string clave_admin;
    std::map<std::string, Cuenta> cuentas;
    std::map<std::string, std::string> solicitudes;  // sala privada -> usuario que la pide
    // Lo que llega para un usuario desconectado se guarda y se entrega al entrar.
    std::map<std::string, std::vector<std::string>> pendientes;
    std::map<std::string, Transferencia> transferencias;
    std::string spool = "/tmp/salas-spool";
    std::string ruta_cuentas;
    std::string base_url = "https://salas.serviciosderadio.com";
    std::map<std::string, std::shared_ptr<Sala>> salas;
    std::map<socket_t, std::shared_ptr<Invitado>> invitados;
    std::map<socket_t, std::shared_ptr<Miembro>> miembros;
    uint32_t siguiente_sesion = 1;
    uint32_t tick = 0;
    bool seguir = true;
};

std::string minusculas(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string leer_archivo(const std::string &ruta, bool &ok) {
    std::ifstream f(ruta, std::ios::binary);
    if (!f) { ok = false; return {}; }
    std::ostringstream ss;
    ss << f.rdbuf();
    ok = true;
    std::string s = ss.str();
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

void responder(Miembro &m, const std::string &linea) {
    std::string datos = linea + "\n";
    size_t enviado = 0;
    while (enviado < datos.size()) {
        int n = static_cast<int>(::send(m.fd, datos.data() + enviado,
                                         static_cast<int>(datos.size() - enviado), SIN_SIGPIPE));
        if (n <= 0) return;
        enviado += static_cast<size_t>(n);
    }
}

std::vector<std::string> partir(const std::string &linea) {
    std::vector<std::string> p;
    std::string cur;
    for (char c : linea) {
        if (c == ' ' || c == '\t') {
            if (!cur.empty()) { p.push_back(cur); cur.clear(); }
        } else cur.push_back(c);
    }
    if (!cur.empty()) p.push_back(cur);
    return p;
}

std::string hex_aleatorio(size_t bytes) {
    std::random_device rd;
    std::string raw;
    for (size_t i = 0; i < bytes; ++i) raw.push_back(static_cast<char>(rd() & 0xff));
    return to_hex(reinterpret_cast<const uint8_t *>(raw.data()), raw.size());
}

// Caducidad de un enlace: 90m, 24h, 7d, 0 = sin caducidad (lo decide quien llama).
bool duracion_segundos(const std::string &texto, long long &segundos) {
    if (texto.size() < 2) return false;
    char unidad = texto.back();
    long long multiplicador = 0;
    if (unidad == 's') multiplicador = 1;
    else if (unidad == 'm') multiplicador = 60;
    else if (unidad == 'h') multiplicador = 3600;
    else if (unidad == 'd') multiplicador = 86400;
    else return false;
    std::string numero = texto.substr(0, texto.size() - 1);
    if (numero.empty()) return false;
    for (char c : numero)
        if (c < '0' || c > '9') return false;
    segundos = std::stoll(numero) * multiplicador;
    return true;
}

std::string codigo_sala() {
    static const char *alf = "23456789abcdefghjkmnpqrtuvwxyz";
    std::random_device rd;
    std::string c;
    for (int i = 0; i < 6; ++i) c.push_back(alf[rd() % std::strlen(alf)]);
    return c;
}

bool sala_valida(const std::string &s) {
    if (s.size() < 2 || s.size() > 48) return false;
    if (s.front() == '-' || s.back() == '-') return false;
    for (char c : s) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}

std::string ip_de(const sockaddr_in &a) {
    char buf[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, &a.sin_addr, buf, sizeof(buf));
    return buf;
}

void salir_de_sala(Servidor &s, Miembro &m) {
    if (!m.en_sala) return;
    auto it = s.salas.find(m.sala);
    if (it != s.salas.end()) {
        auto &v = it->second->miembros;
        for (size_t i = 0; i < v.size(); ++i) {
            if (v[i].get() == &m) { v.erase(v.begin() + static_cast<long>(i)); break; }
        }
        if (v.empty() && it->second->publica) {
            // Las publicas creadas al vuelo se quedan; las privadas tambien, por ahora.
        }
    }
    m.en_sala = false;
    m.sala.clear();
    m.tiene_frame = false;
}

bool usuario_valido(const std::string &u) {
    if (u.size() < 3 || u.size() > 32) return false;
    for (char c : u) {
        bool bien = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        if (!bien) return false;
    }
    return true;
}

std::string hash_clave(const std::string &sal, const std::string &clave) {
    auto h = sha256(sal + clave);
    return to_hex(h.data(), h.size());
}

void guardar_cuentas(Servidor &s) {
    if (s.ruta_cuentas.empty()) return;
    std::string temporal = s.ruta_cuentas + ".tmp";
    std::ofstream f(temporal, std::ios::trunc);
    if (!f) return;
    for (auto &par : s.cuentas)
        f << par.first << " " << par.second.sal << " " << par.second.hash << " "
          << (par.second.admin ? 1 : 0) << " " << (par.second.activada ? 1 : 0) << " "
          << (par.second.puede_crear ? 1 : 0) << " " << par.second.cuota_bytes << " "
          << par.second.usado_bytes << "\n";
    f.close();
    std::error_code ec;
    std::filesystem::rename(temporal, s.ruta_cuentas, ec);
    if (ec) {   // en Windows rename no sobrescribe
        std::filesystem::remove(s.ruta_cuentas, ec);
        std::filesystem::rename(temporal, s.ruta_cuentas, ec);
    }
}

// Clave facil de leer y de teclear, sin letras que se confunden (l, i, o, 0, 1).
std::string clave_legible() {
    static const char *abecedario = "abcdefghjkmnpqrstuvwxyz23456789";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<size_t> d(0, std::strlen(abecedario) - 1);
    std::string clave;
    for (int i = 0; i < 8; ++i) {
        clave.push_back(abecedario[d(gen)]);
        if (i == 3) clave.push_back('-');
    }
    return clave;
}

void anotar(const std::string &ruta, const std::string &texto) {
    if (ruta.empty()) return;
    std::ofstream f(ruta, std::ios::app);
    if (f) f << texto << "\n";
}

// Primera vez que arranca: crea la cuenta de administrador y deja la clave
// en admin-inicial.txt, al lado del fichero de cuentas.
void crear_admin_inicial(Servidor &s, const std::string &ruta_log) {
    if (!s.cuentas.empty() || s.ruta_cuentas.empty()) return;
    std::string clave = clave_legible();
    Cuenta c;
    c.sal = hex_aleatorio(8);
    c.hash = hash_clave(c.sal, clave);
    c.admin = true;
    c.activada = true;
    c.puede_crear = true;
    s.cuentas["admin"] = c;
    guardar_cuentas(s);
    std::filesystem::path base(s.ruta_cuentas);
    std::ofstream f(base.parent_path() / "admin-inicial.txt", std::ios::trunc);
    if (f) f << "usuario=admin\nclave=" << clave << "\n";
    anotar(ruta_log, "cuenta de administrador creada: usuario admin");
}

void cargar_cuentas(Servidor &s) {
    if (s.ruta_cuentas.empty()) return;
    std::ifstream f(s.ruta_cuentas);
    std::string u, sal, hash;
    int admin = 0, activada = 0, crear = 0;
    long long cuota = 0, usado = 0;
    while (f >> u >> sal >> hash >> admin >> activada >> crear >> cuota >> usado) {
        Cuenta c;
        c.sal = sal;
        c.hash = hash;
        c.admin = admin != 0;
        c.activada = activada != 0;
        c.puede_crear = crear != 0;
        if (cuota > 0) c.cuota_bytes = cuota;
        c.usado_bytes = usado;
        s.cuentas[u] = c;
    }
}

std::string ruta_salas(const Servidor &s) { return s.spool + "/salas.txt"; }

void guardar_salas(Servidor &s) {
    std::ofstream f(ruta_salas(s), std::ios::trunc);
    if (!f) return;
    for (auto &par : s.salas) {
        auto &sala = par.second;
        f << sala->nombre << " " << (sala->publica ? 1 : 0) << " " << int(sala->codec) << " "
          << (sala->dueno.empty() ? "-" : sala->dueno) << " "
          << (sala->codigo.empty() ? "-" : sala->codigo) << "\n";
    }
}

void cargar_salas(Servidor &s) {
    std::ifstream f(ruta_salas(s));
    if (!f) return;
    std::string nombre, dueno, codigo;
    int publica = 0, codec = 0;
    while (f >> nombre >> publica >> codec >> dueno >> codigo) {
        auto sala = std::make_shared<Sala>();
        sala->nombre = nombre;
        sala->publica = publica != 0;
        sala->codec = static_cast<uint8_t>(codec);
        sala->dueno = (dueno == "-") ? "" : dueno;
        sala->codigo = (codigo == "-") ? "" : codigo;
        s.salas[nombre] = sala;
    }
}

std::string ruta_cola(const Servidor &s, const std::string &usuario) {
    return s.spool + "/pendientes/" + usuario + ".cola";
}

void anotar_pendiente(Servidor &s, const std::string &usuario, const std::string &linea) {
    s.pendientes[usuario].push_back(linea);   // en memoria, para entregar al entrar
    std::ofstream f(ruta_cola(s, usuario), std::ios::app);
    if (f) f << linea << "\n";                // y en disco, para sobrevivir a un reinicio
}

void cargar_pendientes(Servidor &s) {
    std::error_code ec;
    std::filesystem::create_directories(s.spool + "/pendientes", ec);
    for (auto &entrada : std::filesystem::directory_iterator(s.spool + "/pendientes", ec)) {
        std::string ruta = entrada.path().string();
        if (ruta.size() < 5 || ruta.substr(ruta.size() - 5) != ".cola") continue;
        std::string usuario = entrada.path().stem().string();
        std::ifstream f(ruta);
        std::string l;
        while (std::getline(f, l)) if (!l.empty()) s.pendientes[usuario].push_back(l);
    }
}

void borrar_cola(const Servidor &s, const std::string &usuario) {
    std::error_code ec;
    std::filesystem::remove(ruta_cola(s, usuario), ec);
}

// Entrega una linea a un usuario: a todas sus conexiones si esta vivo; si no, a la cola.
// Devuelve true si se entrego en el momento.
bool entregar_a_usuario(Servidor &s, const std::string &usuario, const std::string &linea,
                        bool a_la_cola = true) {
    bool vivo = false;
    for (auto &par : s.miembros) {
        if (par.second->usuario == usuario && par.second->fd != SOCKET_INVALIDO) {
            responder(*par.second, linea);
            vivo = true;
        }
    }
    if (!vivo && a_la_cola) anotar_pendiente(s, usuario, linea);
    return vivo;
}

void entregar_a_sala(Servidor &s, const std::string &sala, const std::string &linea,
                     const Miembro *excepto = nullptr) {
    auto it = s.salas.find(sala);
    if (it == s.salas.end()) return;
    for (auto &mi : it->second->miembros)
        if (mi.get() != excepto) responder(*mi, linea);
}

std::string id_transferencia() { return hex_aleatorio(8); }

void atender_orden(Servidor &s, Miembro &m, const std::string &linea) {
    auto p = partir(linea);
    if (p.empty()) return;
    std::string orden = minusculas(p[0]);

    if (orden == "hola") {
        responder(m, "BIEN " + std::to_string(m.sesion) + " " + std::to_string(s.puerto_audio) +
                         " pcm16 pcm48");
        return;
    }
    if (orden == "admin") {
        if (!s.clave_admin.empty() && p.size() > 1 && p[1] == s.clave_admin) {
            m.administrador = true;
            responder(m, "BIEN administrador");
        } else {
            responder(m, "ERROR sin-permiso");
        }
        return;
    }
    if (orden == "entrar") {
        if (p.size() < 3) { responder(m, "ERROR faltan-datos"); return; }
        auto it = s.cuentas.find(p[1]);
        if (it == s.cuentas.end() || it->second.hash != hash_clave(it->second.sal, p[2])) {
            responder(m, "ERROR credenciales");
            return;
        }
        if (!it->second.activada) { responder(m, "ERROR cuenta-sin-activar"); return; }
        m.usuario = p[1];
        if (it->second.admin) m.administrador = true;
        responder(m, "BIEN " + m.usuario + (it->second.admin ? " administrador" : ""));
        auto cola = s.pendientes.find(m.usuario);
        if (cola != s.pendientes.end()) {
            for (auto &linea : cola->second) responder(m, linea);
            s.pendientes.erase(cola);
            borrar_cola(s, m.usuario);
        }
        return;
    }
    if (orden == "alta") {
        if (!m.administrador) { responder(m, "ERROR sin-permiso"); return; }
        if (p.size() < 3) { responder(m, "ERROR faltan-datos"); return; }
        if (!usuario_valido(p[1])) { responder(m, "ERROR usuario-no-valido"); return; }
        if (s.cuentas.count(p[1])) { responder(m, "ERROR ya-existe"); return; }
        Cuenta c;
        c.sal = hex_aleatorio(8);
        c.hash = hash_clave(c.sal, p[2]);
        c.admin = (p.size() > 3 && minusculas(p[3]) == "administrador");
        c.activada = false;
        s.cuentas[p[1]] = c;
        guardar_cuentas(s);
        long long exp = static_cast<long long>(time(nullptr)) + 7 * 24 * 3600;
        std::string token = crear_token_activacion(s.secreto, p[1], exp, hex_aleatorio(6));
        std::string base = s.base_url;
        while (!base.empty() && base.back() == '/') base.pop_back();
        responder(m, "BIEN alta " + p[1] + " pendiente de activar " + base + "/activar?t=" + token);
        return;
    }
    if (orden == "clave") {
        // Cambiar la contrasena: el administrador, la de cualquiera; cada uno, la suya.
        if (p.size() < 3) { responder(m, "ERROR faltan-datos"); return; }
        if (!m.administrador && m.usuario != p[1]) { responder(m, "ERROR sin-permiso"); return; }
        if (p[2].size() < 4) { responder(m, "ERROR clave-corta"); return; }
        auto it = s.cuentas.find(p[1]);
        if (it == s.cuentas.end()) { responder(m, "ERROR no-existe"); return; }
        it->second.sal = hex_aleatorio(8);
        it->second.hash = hash_clave(it->second.sal, p[2]);
        guardar_cuentas(s);
        responder(m, "BIEN clave " + p[1]);
        return;
    }
    if (orden == "baja") {
        if (!m.administrador) { responder(m, "ERROR sin-permiso"); return; }
        if (p.size() < 2) { responder(m, "ERROR faltan-datos"); return; }
        if (!s.cuentas.erase(p[1])) { responder(m, "ERROR no-existe"); return; }
        guardar_cuentas(s);
        responder(m, "BIEN baja " + p[1]);
        return;
    }
    if (orden == "activar") {
        if (p.size() < 2) { responder(m, "ERROR faltan-datos"); return; }
        std::string usuario;
        if (!verificar_token_activacion(s.secreto, p[1],
                                        static_cast<long long>(time(nullptr)), usuario)) {
            responder(m, "ERROR token");
            return;
        }
        auto it = s.cuentas.find(usuario);
        if (it == s.cuentas.end()) { responder(m, "ERROR no-existe"); return; }
        it->second.activada = true;
        guardar_cuentas(s);
        responder(m, "BIEN activada " + usuario);
        return;
    }
    if (orden == "estado") {
        if (!m.administrador) { responder(m, "ERROR sin-permiso"); return; }
        if (p.size() < 3) { responder(m, "ERROR faltan-datos"); return; }
        auto it = s.cuentas.find(p[1]);
        if (it == s.cuentas.end()) { responder(m, "ERROR no-existe"); return; }
        it->second.activada = (minusculas(p[2]) == "activada");
        guardar_cuentas(s);
        responder(m, "BIEN estado " + p[1] + " " + (it->second.activada ? "activada" : "pendiente"));
        return;
    }
    if (orden == "permiso") {
        if (!m.administrador) { responder(m, "ERROR sin-permiso"); return; }
        if (p.size() < 3) { responder(m, "ERROR faltan-datos"); return; }
        auto it = s.cuentas.find(p[1]);
        if (it == s.cuentas.end()) { responder(m, "ERROR no-existe"); return; }
        std::string que = minusculas(p[2]);
        if (que == "crear") it->second.puede_crear = true;
        else if (que == "no-crear") it->second.puede_crear = false;
        else { responder(m, "ERROR valor"); return; }
        guardar_cuentas(s);
        responder(m, "BIEN permiso " + p[1] + " " + (it->second.puede_crear ? "crear" : "no-crear"));
        return;
    }
    if (orden == "cuota") {
        if (!m.administrador) { responder(m, "ERROR sin-permiso"); return; }
        if (p.size() < 3) { responder(m, "ERROR faltan-datos"); return; }
        auto it = s.cuentas.find(p[1]);
        if (it == s.cuentas.end()) { responder(m, "ERROR no-existe"); return; }
        long long megas = std::atoll(p[2].c_str());
        if (megas < 0) { responder(m, "ERROR valor"); return; }
        it->second.cuota_bytes = megas * 1024 * 1024;
        guardar_cuentas(s);
        responder(m, "BIEN cuota " + p[1] + " " + std::to_string(megas) + "MB");
        return;
    }
    if (orden == "cuentas") {
        if (!m.administrador) { responder(m, "ERROR sin-permiso"); return; }
        for (auto &par : s.cuentas)
            responder(m, "CUENTA " + par.first + " " + (par.second.admin ? "administrador" : "usuario") +
                             " " + (par.second.activada ? "activada" : "pendiente") + " " +
                             (par.second.puede_crear ? "puede-crear" : "no-crea") + " " +
                             std::to_string(par.second.usado_bytes / 1024) + "de" +
                             std::to_string(par.second.cuota_bytes / 1024) + "KB");
        responder(m, "FIN");
        return;
    }
    if (orden == "nombre") {
        m.nombre = p.size() > 1 ? p[1] : "";
        responder(m, "BIEN");
        return;
    }
    if (orden == "crear") {
        if (p.size() < 3) { responder(m, "ERROR faltan-datos"); return; }
        std::string nombre = minusculas(p[1]);
        if (!sala_valida(nombre)) { responder(m, "ERROR sala-no-valida"); return; }
        if (m.usuario.empty() && !m.administrador) {
            responder(m, "ERROR sin-permiso");
            return;
        }
        if (!m.administrador) {
            auto cuenta = s.cuentas.find(m.usuario);
            if (cuenta == s.cuentas.end() || !cuenta->second.puede_crear) {
                responder(m, "ERROR sin-permiso-crear");
                return;
            }
        }
        bool publica = minusculas(p[2]) == "publica";
        if (!publica && !m.administrador) {
            // Un usuario puede pedir una sala privada, pero la crea el administrador cuando la aprueba.
            if (m.usuario.empty()) { responder(m, "ERROR sin-permiso"); return; }
            if (s.salas.count(nombre)) { responder(m, "ERROR sala-ya-existe"); return; }
            s.solicitudes[nombre] = m.usuario;
            responder(m, "PENDIENTE " + nombre);
            return;
        }
        uint8_t codec = PCM16E;  // las salas van en estereo por defecto
        if (p.size() > 3 && !codec_desde_nombre(minusculas(p[3]), codec)) {
            responder(m, "ERROR codec-no-disponible");
            return;
        }

        auto it = s.salas.find(nombre);
        if (it != s.salas.end()) { responder(m, "ERROR sala-ya-existe"); return; }
        auto sala = std::make_shared<Sala>();
        sala->nombre = nombre;
        sala->publica = publica;
        sala->codec = codec;
        sala->codigo = publica ? "" : (p.size() > 4 ? p[4] : codigo_sala());
        s.salas[nombre] = sala;
        guardar_salas(s);
        m.moderador = true;
        m.sala_creada = nombre;
        responder(m, "HECHA " + nombre + " " + (sala->codigo.empty() ? "-" : sala->codigo));
        return;
    }
    if (orden == "sala") {
        if (p.size() < 2) { responder(m, "ERROR faltan-datos"); return; }
        std::string nombre = minusculas(p[1]);
        std::string secreto = p.size() > 2 ? p[2] : "-";
        auto it = s.salas.find(nombre);
        if (it == s.salas.end()) { responder(m, "ERROR sala-no-existe"); return; }
        auto sala = it->second;
        if (sala->miembros.size() >= s.maximo_por_sala) { responder(m, "ERROR sala-llena"); return; }

        bool dentro = false;
        bool rol_moderador = false;
        if (sala->publica) {
            dentro = true;
        } else {
            // Regla de Ruben: las salas privadas solo las ve y entra en ellas el administrador;
            // si un usuario la pidio y el administrador la aprobo, tambien su dueno.
            if (m.administrador) dentro = true;
            if (!sala->dueno.empty() && sala->dueno == m.usuario) {
                dentro = true;
                m.moderador = true;
            }
            // El enlace es la via para que otro usuario entre en una privada (invitacion del dueno).
            if (!dentro && secreto != "-" && !s.secreto.empty()) {
                DatosEnlace d;
                if (verificar_token(s.secreto, secreto, sala->nombre,
                                    static_cast<long long>(time(nullptr)), d)) {
                    dentro = true;
                    if (d.rol == 'm') m.moderador = true;
                }
            }
        }
        if (dentro && !s.secreto.empty() && secreto != "-" && secreto != sala->codigo) {
            DatosEnlace d;
            if (verificar_token(s.secreto, secreto, sala->nombre,
                                static_cast<long long>(time(nullptr)), d)) {
                rol_moderador = (d.rol == 'm');
            }
        }
        if (rol_moderador) m.moderador = true;
        if (!dentro) { responder(m, "ERROR no-autorizado"); return; }

        salir_de_sala(s, m);
        if (sala->codec == MP3) {
            if (!m.decodificador.h) m.decodificador.abrir();
            if (!m.codificador.h) m.codificador.abrir(16000, 2, 32);
            m.pcm_mp3.clear();
        }
        m.sala = sala->nombre;
        m.en_sala = true;
        sala->miembros.push_back(std::shared_ptr<Miembro>(&m, [](Miembro *) {}));
        responder(m, "DENTRO " + sala->nombre + " " + nombre_codec(sala->codec) + " " +
                         std::to_string(sala->miembros.size()));
        return;
    }
    if (orden == "listar") {
        std::vector<std::shared_ptr<Sala>> visibles;
        for (auto &par : s.salas) {
            if (par.second->publica || m.administrador ||
                (!par.second->dueno.empty() && par.second->dueno == m.usuario))
                visibles.push_back(par.second);
        }
        responder(m, "SALAS " + std::to_string(visibles.size()));
        for (auto &sala : visibles) {
            responder(m, "SALA " + sala->nombre + " " + (sala->publica ? "publica" : "privada") +
                             " " + std::to_string(sala->miembros.size()) + " " +
                             nombre_codec(sala->codec));
        }
        return;
    }
    if (orden == "estadisticas") {
        for (auto &par : s.salas) {
            auto &sala = par.second;
            responder(m, "EST " + sala->nombre + " " + nombre_codec(sala->codec) + " " +
                             std::to_string(kbps_pcm(sala->codec)) + "kbps-por-oyente " +
                             std::to_string(sala->miembros.size()) + "dentro");
        }
        responder(m, "FIN");
        return;
    }
    if (orden == "enlace") {
        // El enlace lo firma el servidor: la aplicacion nunca ve el secreto.
        if (p.size() < 4) { responder(m, "ERROR faltan-datos"); return; }
        if (s.secreto.empty()) { responder(m, "ERROR sin-secreto"); return; }
        std::string nombre = minusculas(p[1]);
        auto it = s.salas.find(nombre);
        if (it == s.salas.end()) { responder(m, "ERROR sala-no-existe"); return; }
        if (!(m.administrador || (m.en_sala && m.sala == nombre && m.moderador))) {
            responder(m, "ERROR sin-permiso");
            return;
        }
        std::string rol = minusculas(p[2]);
        char codigo_rol = rol == "invitado" ? 'i' : rol == "oyente" ? 'o' : rol == "moderador" ? 'm' : '\0';
        if (codigo_rol == '\0') { responder(m, "ERROR rol-no-valido"); return; }
        std::string caduca = minusculas(p[3]);
        long long segundos = 0;
        bool sin_caducidad = (caduca == "0" || caduca == "sin-caducidad" || caduca == "sin");
        if (!sin_caducidad && !duracion_segundos(caduca, segundos)) {
            responder(m, "ERROR caducidad-no-valida");
            return;
        }
        DatosEnlace d;
        d.sala = nombre;
        d.rol = codigo_rol;
        d.modo = it->second->publica ? 'p' : 'x';
        d.exp = sin_caducidad ? 0 : static_cast<long long>(time(nullptr)) + segundos;
        std::string token = crear_token(s.secreto, d, hex_aleatorio(6));
        std::string base = s.base_url;
        while (!base.empty() && base.back() == '/') base.pop_back();
        responder(m, "BIEN enlace " + base + "/s/" + nombre + "?t=" + token + " salas://sala/" +
                         nombre + "?t=" + token);
        return;
    }
    if (orden == "solicitudes") {
        if (!m.administrador) { responder(m, "ERROR sin-permiso"); return; }
        for (auto &par : s.solicitudes)
            responder(m, "SOLICITUD " + par.first + " " + par.second);
        responder(m, "FIN");
        return;
    }
    if (orden == "aprobar" || orden == "rechazar") {
        if (!m.administrador) { responder(m, "ERROR sin-permiso"); return; }
        if (p.size() < 2) { responder(m, "ERROR faltan-datos"); return; }
        std::string nombre = minusculas(p[1]);
        auto sol = s.solicitudes.find(nombre);
        if (sol == s.solicitudes.end()) { responder(m, "ERROR no-existe"); return; }
        if (orden == "rechazar") {
            s.solicitudes.erase(sol);
            responder(m, "BIEN rechazada " + nombre);
            return;
        }
        auto sala = std::make_shared<Sala>();
        sala->nombre = nombre;
        sala->publica = false;
        sala->codec = PCM16E;
        sala->dueno = sol->second;
        sala->codigo = codigo_sala();
        s.salas[nombre] = sala;
        s.solicitudes.erase(sol);
        guardar_salas(s);
        responder(m, "BIEN aprobada " + nombre);
        return;
    }
    if (orden == "chat") {
        if (m.sala.empty()) { responder(m, "ERROR sin-sala"); return; }
        std::string texto;
        for (size_t i = 1; i < p.size(); ++i) { if (i > 1) texto += " "; texto += p[i]; }
        if (texto.empty()) { responder(m, "ERROR faltan-datos"); return; }
        auto it = s.salas.find(m.sala);
        if (it == s.salas.end()) { responder(m, "ERROR sala-no-existe"); return; }
        std::string quien = m.nombre.empty() ? (m.usuario.empty() ? "anonimo" : m.usuario) : m.nombre;
        for (auto &mi : it->second->miembros)
            responder(*mi, "CHAT " + m.sala + " " + quien + " " + texto);
        return;
    }
    if (orden == "privado") {
        if (m.usuario.empty()) { responder(m, "ERROR sin-permiso"); return; }
        if (p.size() < 3) { responder(m, "ERROR faltan-datos"); return; }
        std::string destino = p[1];
        std::string texto;
        for (size_t i = 2; i < p.size(); ++i) { if (i > 2) texto += " "; texto += p[i]; }
        bool enviado = false;
        for (auto &par : s.miembros) {
            if (par.second->usuario == destino && par.second->fd != SOCKET_INVALIDO) {
                responder(*par.second, "PRIVADO " + m.usuario + " " + texto);
                enviado = true;
            }
        }
        if (!enviado) {
            if (!s.cuentas.count(destino)) { responder(m, "ERROR no-existe"); return; }
            s.pendientes[destino].push_back("PRIVADO " + m.usuario + " " + texto);
        }
        responder(m, std::string("BIEN privado") + (enviado ? "" : " guardado"));
        return;
    }
    if (orden == "archivo" && p.size() == 4) {
        // ARCHIVO <nombre> <sala|usuario> <bytes>: empieza un envio por trozos
        if (m.usuario.empty()) { responder(m, "ERROR sin-permiso"); return; }
        auto cuenta = s.cuentas.find(m.usuario);
        if (cuenta == s.cuentas.end()) { responder(m, "ERROR sin-permiso"); return; }
        size_t total = 0;
        try { total = static_cast<size_t>(std::stoull(p[3])); } catch (...) { responder(m, "ERROR valor"); return; }
        if (total == 0 || total > 1024u * 1024u * 1024u) { responder(m, "ERROR valor"); return; }
        if (cuenta->second.usado_bytes + static_cast<long long>(total) > cuenta->second.cuota_bytes) {
            responder(m, "ERROR cuota");
            return;
        }
        std::string destino = p[2];
        if (destino != "sala" && !s.cuentas.count(destino)) { responder(m, "ERROR no-existe"); return; }
        if (destino == "sala" && m.sala.empty()) { responder(m, "ERROR sin-sala"); return; }
        Transferencia t;
        t.id = id_transferencia();
        t.de = m.usuario;
        t.destino = destino;
        t.nombre = p[1];
        t.total = total;
        s.transferencias[t.id] = t;
        std::string quien = m.nombre.empty() ? m.usuario : m.nombre;
        std::string aviso = "ARCHIVO " + quien + " " + t.nombre + " " + std::to_string(total) + " " + t.id;
        if (destino == "sala") entregar_a_sala(s, m.sala, aviso, &m);
        else if (!entregar_a_usuario(s, destino, aviso)) s.transferencias[t.id].en_cola = true;
        responder(m, "LISTO " + t.id);
        return;
    }
    if (orden == "trozo") {
        if (p.size() < 3) { responder(m, "ERROR faltan-datos"); return; }
        auto it = s.transferencias.find(p[1]);
        if (it == s.transferencias.end()) { responder(m, "ERROR no-existe"); return; }
        std::string datos;
        if (!b64url_decode(p[2], datos)) { responder(m, "ERROR base64"); return; }
        if (it->second.recibido + datos.size() > it->second.total) { responder(m, "ERROR valor"); return; }
        it->second.recibido += datos.size();
        std::string linea_trozo = "TROZO " + it->second.id + " " + b64url_encode(datos);
        if (it->second.destino == "sala") entregar_a_sala(s, m.sala, linea_trozo, &m);
        else entregar_a_usuario(s, it->second.destino, linea_trozo);
        responder(m, "BIEN trozo " + std::to_string(it->second.recibido));
        return;
    }
    if (orden == "fin") {
        if (p.size() < 2) { responder(m, "ERROR faltan-datos"); return; }
        auto it = s.transferencias.find(p[1]);
        if (it == s.transferencias.end()) { responder(m, "ERROR no-existe"); return; }
        std::string linea_fin = "FIN " + it->second.id + " " + std::to_string(it->second.recibido);
        if (it->second.destino == "sala") entregar_a_sala(s, m.sala, linea_fin, &m);
        else entregar_a_usuario(s, it->second.destino, linea_fin);
        auto cuenta = s.cuentas.find(it->second.de);
        if (cuenta != s.cuentas.end()) {
            cuenta->second.usado_bytes += static_cast<long long>(it->second.recibido);
            guardar_cuentas(s);
        }
        responder(m, "BIEN archivo " + it->second.id + " " + std::to_string(it->second.recibido));
        s.transferencias.erase(it);
        return;
    }
    if (orden == "archivo") {
        if (m.usuario.empty()) { responder(m, "ERROR sin-permiso"); return; }
        if (p.size() < 4) { responder(m, "ERROR faltan-datos"); return; }
        std::string nombre = p[1];
        std::string destino = p[2];
        std::string datos = p[3];
        for (size_t i = 4; i < p.size(); ++i) datos += p[i];
        std::string crudo;
        if (!b64url_decode(datos, crudo)) {
            responder(m, "ERROR base64");
            return;
        }
        // Limite provisional: un archivo por linea de control. Los audios grandes
        // necesitan trozos (ARCHIVO/TROZO/FIN), que es lo siguiente.
        if (crudo.size() > 256 * 1024) { responder(m, "ERROR demasiado-grande"); return; }
        auto cuenta = s.cuentas.find(m.usuario);
        if (cuenta == s.cuentas.end()) { responder(m, "ERROR sin-permiso"); return; }
        if (cuenta->second.usado_bytes + static_cast<long long>(crudo.size()) > cuenta->second.cuota_bytes) {
            responder(m, "ERROR cuota");
            return;
        }
        cuenta->second.usado_bytes += static_cast<long long>(crudo.size());
        guardar_cuentas(s);
        std::string quien = m.nombre.empty() ? m.usuario : m.nombre;
        std::string aviso = "ARCHIVO " + quien + " " + nombre + " " + std::to_string(crudo.size()) +
                            " " + datos;
        if (destino == "sala") {
            if (m.sala.empty()) { responder(m, "ERROR sin-sala"); return; }
            auto it = s.salas.find(m.sala);
            if (it == s.salas.end()) { responder(m, "ERROR sala-no-existe"); return; }
            for (auto &mi : it->second->miembros) responder(*mi, aviso);
            return;
        }
        bool enviado = false;
        for (auto &par : s.miembros) {
            if (par.second->usuario == destino && par.second->fd != SOCKET_INVALIDO) {
                responder(*par.second, aviso);
                enviado = true;
            }
        }
        if (!enviado) {
            if (!s.cuentas.count(destino)) { responder(m, "ERROR no-existe"); return; }
            s.pendientes[destino].push_back(aviso);
        }
        responder(m, std::string("BIEN archivo") + (enviado ? "" : " guardado"));
        return;
    }
    if (orden == "usuarios") {
        std::vector<std::string> vistos;
        for (auto &par : s.miembros) {
            auto &mi = par.second;
            if (mi->usuario.empty() && mi->nombre.empty()) continue;
            if (!mi->en_sala && !m.administrador) continue;
            if (!m.administrador && mi->sala != m.sala) continue;
            std::string etiqueta = mi->nombre.empty() ? mi->usuario : mi->nombre;
            if (etiqueta.empty()) etiqueta = "sesion-" + std::to_string(mi->sesion);
            if (m.administrador) etiqueta += ":" + (mi->sala.empty() ? std::string("-") : mi->sala);
            vistos.push_back(etiqueta);
        }
        std::string lista;
        for (size_t i = 0; i < vistos.size(); ++i) {
            if (i) lista += ",";
            lista += vistos[i];
        }
        responder(m, "USUARIOS " + std::to_string(vistos.size()) + " " + lista);
        return;
    }
    if (orden == "niveles") {
        if (p.size() < 2) { responder(m, "ERROR faltan-datos"); return; }
        if (!m.administrador && minusculas(p[1]) != m.sala) {
            responder(m, "ERROR sin-permiso");
            return;
        }
        auto it = s.salas.find(minusculas(p[1]));
        if (it == s.salas.end()) { responder(m, "ERROR sala-no-existe"); return; }
        for (auto &mi : it->second->miembros) {
            int nivel = static_cast<int>(mi->nivel);
            responder(m, "NIVEL " + std::to_string(mi->sesion) + " " +
                             (mi->nombre.empty() ? "-" : mi->nombre) + " " +
                             std::to_string(nivel) +
                             (mi->silenciado ? " silenciado" : "") +
                             (mi->moderador ? " moderador" : ""));
        }
        responder(m, "FIN");
        return;
    }
    if (orden == "moderar") {
        if (p.size() < 4) { responder(m, "ERROR faltan-datos"); return; }
        auto it = s.salas.find(minusculas(p[1]));
        if (it == s.salas.end()) { responder(m, "ERROR sala-no-existe"); return; }
        if (!m.moderador) { responder(m, "ERROR sin-permiso"); return; }
        std::string accion = minusculas(p[2]);
        std::string objetivo = p[3];
        std::shared_ptr<Miembro> quien;
        for (auto &mi : it->second->miembros) {
            bool por_numero = !objetivo.empty() &&
                objetivo.find_first_not_of("0123456789") == std::string::npos;
            if ((por_numero && std::to_string(mi->sesion) == objetivo) ||
                (!por_numero && mi->nombre == objetivo)) { quien = mi; break; }
        }
        if (!quien) { responder(m, "ERROR no-esta"); return; }
        if (accion == "silenciar") quien->silenciado = true;
        else if (accion == "devolver") quien->silenciado = false;
        else if (accion == "moderador") quien->moderador = true;
        else if (accion == "quitar-moderador") quien->moderador = false;
        else if (accion == "expulsar") {
            responder(*quien, "EXPULSADO " + it->second->nombre);
            salir_de_sala(s, *quien);
        } else { responder(m, "ERROR accion-desconocida"); return; }
        responder(m, "BIEN " + accion);
        return;
    }
    if (orden == "salir") {
        salir_de_sala(s, m);
        responder(m, "ADIOST");
        m.fd = SOCKET_INVALIDO;
        return;
    }
    responder(m, "ERROR orden-desconocida");
}

void leer_control(Servidor &s, Miembro &m) {
    char buf[4096];
    int n = static_cast<int>(::recv(m.fd, buf, static_cast<int>(sizeof(buf)), 0));
    if (n <= 0) { m.fd = SOCKET_INVALIDO; return; }
    m.entrada.append(buf, static_cast<size_t>(n));
    size_t pos;
    while ((pos = m.entrada.find('\n')) != std::string::npos) {
        std::string linea = m.entrada.substr(0, pos);
        m.entrada.erase(0, pos + 1);
        if (!linea.empty() && linea.back() == '\r') linea.pop_back();
        if (!linea.empty()) atender_orden(s, m, linea);
        if (m.fd == SOCKET_INVALIDO) return;
    }
    if (m.entrada.size() > 48u * 1024u * 1024u) m.entrada.clear();
}

void leer_audio(Servidor &s) {
    uint8_t buf[4096];
    sockaddr_in origen{};
    tam_socket largo = sizeof(origen);
    int n = static_cast<int>(::recvfrom(s.fd_audio, reinterpret_cast<char *>(buf), static_cast<int>(sizeof(buf)), 0,
                           reinterpret_cast<sockaddr *>(&origen), &largo));
    if (n < static_cast<int>(CABECERA)) return;
    if (std::memcmp(buf, MAGIA, 4) != 0 || buf[4] != 1) return;
    uint32_t sesion = leer_u32(buf + 8);
    uint32_t seq = leer_u32(buf + 12);

    std::shared_ptr<Miembro> encontrado;
    for (auto &par : s.miembros) {
        if (par.second->sesion == sesion) { encontrado = par.second; break; }
    }
    if (!encontrado || !encontrado->en_sala) return;
    std::string ip = ip_de(origen);
    if (!encontrado->origen_conocido) {
        if (!encontrado->ip.empty() && encontrado->ip != ip) return;
        encontrado->origen = origen;
        encontrado->origen_conocido = true;
    } else if (encontrado->origen.sin_addr.s_addr != origen.sin_addr.s_addr) {
        return;
    }
    if (encontrado->tiene_frame && seq <= encontrado->ultima_seq) return;  // viejo o repetido

    auto sala_it = s.salas.find(encontrado->sala);
    if (sala_it == s.salas.end()) return;
    if (sala_it->second->codec == MP3) {
        size_t largo = static_cast<size_t>(n) - CABECERA;
        if (largo > 0) encontrado->decodificador.decodificar(buf + CABECERA, largo, encontrado->pcm_mp3);
        encontrado->ultima_seq = seq;
        encontrado->ultimo_frame = std::chrono::steady_clock::now();
        encontrado->tiene_frame = !encontrado->pcm_mp3.empty();
        return;
    }
    size_t esperado = bytes_pcm(sala_it->second->codec);
    if (static_cast<size_t>(n) < CABECERA + esperado) return;

    encontrado->frame.resize(esperado / 2);
    std::memcpy(encontrado->frame.data(), buf + CABECERA, esperado);
    double suma = 0;
    for (int16_t v : encontrado->frame) suma += static_cast<double>(v) * v;
    double rms = encontrado->frame.empty() ? 0.0
                : std::sqrt(suma / static_cast<double>(encontrado->frame.size()));
    encontrado->nivel = encontrado->nivel * 0.7 + rms * 0.3;
    encontrado->tiene_frame = true;
    encontrado->ultima_seq = seq;
    encontrado->ultimo_frame = std::chrono::steady_clock::now();
}

void mezclar_y_enviar(Servidor &s) {
    s.tick++;
    auto ahora = std::chrono::steady_clock::now();
    for (auto &par : s.salas) {
        auto &sala = par.second;
        if (sala->miembros.empty()) continue;
        if (sala->codec == MP3) {
            const size_t por_canal = 320;         // 20 ms a 16 kHz
            const size_t valores = por_canal * 2; // estereo entrelazado
            std::vector<int32_t> suma(valores, 0);
            std::vector<std::vector<int16_t>> trozos;
            std::vector<std::shared_ptr<Miembro>> quienes;
            for (auto &m : sala->miembros) {
                if (m->pcm_mp3.size() >= valores) {
                    trozos.emplace_back(m->pcm_mp3.begin(), m->pcm_mp3.begin() + valores);
                    m->pcm_mp3.erase(m->pcm_mp3.begin(), m->pcm_mp3.begin() + valores);
                    quienes.push_back(m);
                }
            }
            for (auto &m : sala->miembros) {
                if (!m->origen_conocido || !m->codificador.h) continue;
                std::fill(suma.begin(), suma.end(), 0);
                for (size_t k = 0; k < trozos.size(); ++k) {
                    if (quienes[k].get() == m.get() || quienes[k]->silenciado) continue;
                    for (size_t i = 0; i < valores; ++i) suma[i] += trozos[k][i];
                }
                std::vector<int16_t> mezcla(valores);
                for (size_t i = 0; i < valores; ++i) {
                    int32_t v = suma[i];
                    if (v > 32767) v = 32767;
                    if (v < -32768) v = -32768;
                    mezcla[i] = static_cast<int16_t>(v);
                }
                unsigned char salida[1024];
                int bytes = m->codificador.codificar(mezcla.data(), static_cast<int>(por_canal),
                                                     salida, sizeof(salida));
                uint8_t paquete[CABECERA + 1024];
                std::memcpy(paquete, MAGIA, 4);
                paquete[4] = 1;
                paquete[5] = MP3;
                paquete[6] = 0;
                paquete[7] = 0;
                escribir_u32(paquete + 8, m->sesion);
                escribir_u32(paquete + 12, s.tick);
                if (bytes > 0) std::memcpy(paquete + CABECERA, salida, static_cast<size_t>(bytes));
                ::sendto(s.fd_audio, reinterpret_cast<const char *>(paquete), static_cast<int>(CABECERA + static_cast<size_t>(bytes)), 0,
                         reinterpret_cast<const sockaddr *>(&m->origen), sizeof(m->origen));
            }
            continue;
        }
        size_t muestras = valores_por_paquete(sala->codec);
        std::vector<int32_t> suma(muestras, 0);
        std::vector<const std::vector<int16_t> *> validos;
        for (auto &m : sala->miembros) {
            if (!m->tiene_frame || m->silenciado) continue;
            auto edad = std::chrono::duration_cast<std::chrono::milliseconds>(ahora - m->ultimo_frame).count();
            if (edad > 500) { m->tiene_frame = false; continue; }
            if (m->frame.size() != muestras) continue;
            validos.push_back(&m->frame);
        }
        for (auto &m : sala->miembros) {
            if (!m->origen_conocido) continue;
            std::fill(suma.begin(), suma.end(), 0);
            for (auto *f : validos) {
                if (f == &m->frame) continue;  // no se oye a si mismo
                for (size_t i = 0; i < muestras; ++i) suma[i] += (*f)[i];
            }
            std::vector<int16_t> mezcla(muestras);
            for (size_t i = 0; i < muestras; ++i) {
                int32_t v = suma[i];
                if (v > 32767) v = 32767;
                if (v < -32768) v = -32768;
                mezcla[i] = static_cast<int16_t>(v);
            }
            uint8_t paquete[CABECERA + 2048];
            std::memcpy(paquete, MAGIA, 4);
            paquete[4] = 1;
            paquete[5] = sala->codec;
            paquete[6] = 0;
            paquete[7] = 0;
            escribir_u32(paquete + 8, m->sesion);
            escribir_u32(paquete + 12, s.tick);
            std::memcpy(paquete + CABECERA, mezcla.data(), muestras * 2);
            ::sendto(s.fd_audio, reinterpret_cast<const char *>(paquete), static_cast<int>(CABECERA + muestras * 2), 0,
                     reinterpret_cast<const sockaddr *>(&m->origen), sizeof(m->origen));
        }
        // Los invitados de la web escuchan la mezcla entera de la sala.
        bool hay_invitados = false;
        for (auto &par : s.invitados)
            if (par.second->sala == sala->nombre) { hay_invitados = true; break; }
        if (hay_invitados) {
            std::vector<int16_t> web(muestras);
            for (size_t i = 0; i < muestras; ++i) {
                int32_t v = 0;
                for (auto *f : validos) v += (*f)[i];
                if (v > 32767) v = 32767;
                if (v < -32768) v = -32768;
                web[i] = static_cast<int16_t>(v);
            }
            std::string trama = ws_trama(
                std::string(reinterpret_cast<const char *>(web.data()), muestras * 2), 0x2);
            for (auto &par : s.invitados)
                if (par.second->sala == sala->nombre) par.second->cola += trama;
        }
    }
}

// La pagina del invitado: su nombre y un boton para escuchar. Todo con
// controles de verdad, etiquetas que el lector de pantalla lee y el estado en
// una zona que se anuncia sola.
std::string pagina_sala(const std::string &sala, const std::string &nombre) {
    std::string cabecera = "<p>Estás en la sala <strong>" + sala + "</strong>.</p>";
    if (nombre.empty()) {
        return pagina_html("Entrar a la sala " + sala,
                           cabecera +
                               "<form method=\"get\" action=\"/sala\">"
                               "<input type=\"hidden\" name=\"sala\" value=\"" + sala + "\">"
                               "<label for=\"nombre\">Tu nombre</label>"
                               "<input id=\"nombre\" name=\"nombre\" autocomplete=\"name\" required>"
                               "<button type=\"submit\">Entrar a escuchar</button></form>");
    }
    return pagina_html(
        "Sala " + sala,
        cabecera +
            "<p id=\"estado\" aria-live=\"polite\">Sin conectar.</p>"
            "<button id=\"escuchar\" type=\"button\">Empezar a escuchar</button>"
            "<label for=\"volumen\">Volumen</label>"
            "<input id=\"volumen\" type=\"range\" min=\"0\" max=\"100\" value=\"80\">"
            "<p>Escuchas como <strong>" + nombre + "</strong>. Para hablar hace falta la "
            "aplicación.</p>"
            "<script>\n"
            "var estado = document.getElementById('estado');\n"
            "var boton = document.getElementById('escuchar');\n"
            "var volumen = document.getElementById('volumen');\n"
            "var ctx = null, ganancia = null, siguiente = 0, ws = null, formato = null;\n"
            "function conectar() {\n"
            "  boton.disabled = true;\n"
            "  estado.textContent = 'Conectando con la sala…';\n"
            "  var url = (location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host +\n"
            "            location.pathname.replace('/sala', '/escuchar') + location.search;\n"
            "  ws = new WebSocket(url);\n"
            "  ws.binaryType = 'arraybuffer';\n"
            "  ws.onmessage = function (evento) {\n"
            "    if (typeof evento.data === 'string') {\n"
            "      var partes = evento.data.split(' ');\n"
            "      if (partes[0] === 'FORMATO') {\n"
            "        formato = { frecuencia: Number(partes[1]), canales: Number(partes[2]) };\n"
            "      } else if (partes[0] === 'ERROR') {\n"
            "        estado.textContent = evento.data.slice(6);\n"
            "        boton.disabled = false;\n"
            "      }\n"
            "      return;\n"
            "    }\n"
            "    if (!formato) return;\n"
            "    var muestras = new Int16Array(evento.data);\n"
            "    var canales = formato.canales;\n"
            "    var marcos = Math.floor(muestras.length / canales);\n"
            "    if (marcos === 0) return;\n"
            "    var bufer = ctx.createBuffer(canales, marcos, formato.frecuencia);\n"
            "    for (var c = 0; c < canales; c++) {\n"
            "      var datos = bufer.getChannelData(c);\n"
            "      for (var i = 0; i < marcos; i++) datos[i] = muestras[i * canales + c] / 32768;\n"
            "    }\n"
            "    var fuente = ctx.createBufferSource();\n"
            "    fuente.buffer = bufer;\n"
            "    fuente.connect(ganancia);\n"
            "    var cuando = Math.max(ctx.currentTime + 0.1, siguiente);\n"
            "    fuente.start(cuando);\n"
            "    siguiente = cuando + bufer.duration;\n"
            "    estado.textContent = 'Escuchando la sala.';\n"
            "  };\n"
            "  ws.onclose = function () {\n"
            "    estado.textContent = 'Se ha cerrado la conexión con la sala.';\n"
            "    boton.disabled = false;\n"
            "  };\n"
            "}\n"
            "boton.onclick = function () {\n"
            "  ctx = new (window.AudioContext || window.webkitAudioContext)();\n"
            "  ganancia = ctx.createGain();\n"
            "  ganancia.gain.value = Number(volumen.value) / 100;\n"
            "  ganancia.connect(ctx.destination);\n"
            "  conectar();\n"
            "};\n"
            "volumen.oninput = function () {\n"
            "  if (ganancia) ganancia.gain.value = Number(volumen.value) / 100;\n"
            "};\n"
            "</script>");
}

// Abre la escucha de un invitado por WebSocket y lo apunta a la sala.
void atender_invitado(Servidor &s, CanalHttp &canal, const PeticionHttp &p) {
    std::string nombre_sala = parametro(p.consulta, "sala");
    std::string nombre = parametro(p.consulta, "nombre");
    if (!ws_aceptar(canal, p.crudo)) {
        canal_cerrar(canal);
        return;
    }
    auto it = s.salas.find(nombre_sala);
    std::string problema;
    if (it == s.salas.end()) problema = "Esa sala no existe.";
    else if (!it->second->publica) problema = "Esa sala es privada: hay que entrar con su enlace.";
    if (!problema.empty()) {
        canal_enviar(canal, ws_trama(problema, 0x1));
        canal_cerrar(canal);
        return;
    }
    auto invitado = std::make_shared<Invitado>();
    invitado->canal = canal;
    invitado->sala = nombre_sala;
    invitado->nombre = nombre.empty() ? "Invitado" : nombre;
    uint8_t codec = it->second->codec;
    int frecuencia = (codec == PCM48K || codec == PCM48E) ? 48000 : 16000;
    int cuantos_canales = canales(codec);
    invitado->cola = ws_trama("FORMATO " + std::to_string(frecuencia) + " " +
                                  std::to_string(cuantos_canales), 0x1);
    s.invitados[canal.fd] = invitado;
    anotar(s.ruta_cuentas.empty() ? std::string() : std::string(),
           "invitado web en la sala " + nombre_sala);
}

// Saca lo que tengan pendiente los invitados y quita a los que se fueron.
void atender_invitados(Servidor &s) {
    for (auto it = s.invitados.begin(); it != s.invitados.end();) {
        auto &invitado = it->second;
        if (invitado->muerto) {
            canal_cerrar(invitado->canal);
            it = s.invitados.erase(it);
            continue;
        }
        if (!invitado->cola.empty()) {
            // Si se acumula es que el invitado no puede con el ritmo.
            if (invitado->cola.size() > 200000) {
                invitado->muerto = true;
                continue;
            }
            if (!canal_enviar(invitado->canal, invitado->cola)) {
                invitado->muerto = true;
                continue;
            }
            invitado->cola.clear();
        }
        ++it;
    }
}

// Atiende una peticion de la web. Hoy: activar la cuenta del enlace del correo,
// una pagina de presentacion y una sonda de salud para vigilar el servicio.
void atender_web(Servidor &s) {
    sockaddr_in dir{};
    tam_socket largo = sizeof(dir);
    CanalHttp canal;
    canal.fd = ::accept(s.fd_web, reinterpret_cast<sockaddr *>(&dir), &largo);
    if (canal.fd == SOCKET_INVALIDO) return;
#ifdef SRSALAS_TLS
    if (!tls_aceptar(s.tls, canal)) {
        canal_cerrar(canal);
        return;
    }
#endif
    PeticionHttp p = http_leer_peticion(canal);

    if (p.ruta == "/escuchar") {
        atender_invitado(s, canal, p);
        return;
    }
    if (p.ruta == "/sala") {
        std::string nombre_sala = parametro(p.consulta, "sala");
        std::string nombre = parametro(p.consulta, "nombre");
        auto it = s.salas.find(nombre_sala);
        if (nombre_sala.empty() || it == s.salas.end() || !it->second->publica) {
            http_responder(canal, 200, "text/html; charset=utf-8",
                           pagina_html("Esa sala no está",
                                       "<p>La sala no existe, o es privada y hay que entrar con "
                                       "su enlace.</p>"));
        } else {
            http_responder(canal, 200, "text/html; charset=utf-8",
                           pagina_sala(nombre_sala, nombre));
        }
        canal_cerrar(canal);
        return;
    }
    if (p.ruta == "/salud") {
        http_responder(canal, 200, "text/plain; charset=utf-8", "vale\n");
        canal_cerrar(canal);
        return;
    }
    if (p.ruta == "/activar") {
        std::string token = parametro(p.consulta, "t");
        std::string usuario;
        if (token.empty()) {
            http_responder(canal, 200, "text/html; charset=utf-8",
                           pagina_html("Falta el enlace",
                                       "<p>Este enlace no trae el código de activación. "
                                       "Abre el enlace tal cual te llegó.</p>"));
        } else if (s.secreto.empty() ||
                   !verificar_token_activacion(s.secreto, token,
                                               static_cast<long long>(time(nullptr)), usuario)) {
            http_responder(canal, 200, "text/html; charset=utf-8",
                           pagina_html("El enlace no vale",
                                       "<p>Este enlace de activación ha caducado o no es válido. "
                                       "Pide otro al administrador.</p>"));
        } else {
            auto it = s.cuentas.find(usuario);
            if (it == s.cuentas.end()) {
                http_responder(canal, 200, "text/html; charset=utf-8",
                               pagina_html("Cuenta no encontrada",
                                           "<p>El enlace es bueno pero la cuenta ya no existe.</p>"));
            } else {
                it->second.activada = true;
                guardar_cuentas(s);
                http_responder(canal, 200, "text/html; charset=utf-8",
                               pagina_html("Cuenta activada",
                                           "<p>La cuenta <strong>" + usuario +
                                               "</strong> ya está activada.</p>"
                                               "<p>Entra en la aplicación con tu usuario y tu "
                                               "contraseña.</p>"));
            }
        }
        canal_cerrar(canal);
        return;
    }
    if (p.ruta == "/" || p.ruta == "/index.html") {
        http_responder(canal, 200, "text/html; charset=utf-8",
                       pagina_html("Servicios de Radio Talk",
                                   "<p>Salas de audio por internet. Se entra desde la aplicación "
                                   "de Windows o con el enlace de una sala.</p>"
                                   "<p>La página del invitado y el panel están en camino.</p>"));
        canal_cerrar(canal);
        return;
    }
    http_responder(canal, 404, "text/html; charset=utf-8",
                   pagina_html("No está aquí", "<p>Esa dirección no existe.</p>"));
    canal_cerrar(canal);
}

bool abrir_control(Servidor &s, int puerto) {
    s.fd_control = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s.fd_control == SOCKET_INVALIDO) return false;
    opcion_socket(s.fd_control, SOL_SOCKET, SO_REUSEADDR, 1);
    sockaddr_in dir{};
    dir.sin_family = AF_INET;
    dir.sin_addr.s_addr = htonl(INADDR_ANY);
    dir.sin_port = htons(static_cast<uint16_t>(puerto));
    if (::bind(s.fd_control, reinterpret_cast<sockaddr *>(&dir), static_cast<int>(sizeof(dir))) != 0) return false;
    if (::listen(s.fd_control, 16) != 0) return false;
    return true;
}

bool abrir_audio(Servidor &s, int puerto) {
    s.fd_audio = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (s.fd_audio == SOCKET_INVALIDO) return false;
    opcion_socket(s.fd_audio, SOL_SOCKET, SO_REUSEADDR, 1);
    sockaddr_in dir{};
    dir.sin_family = AF_INET;
    dir.sin_addr.s_addr = htonl(INADDR_ANY);
    dir.sin_port = htons(static_cast<uint16_t>(puerto));
    if (::bind(s.fd_audio, reinterpret_cast<sockaddr *>(&dir), static_cast<int>(sizeof(dir))) != 0) return false;
    tam_socket largo = sizeof(dir);
    ::getsockname(s.fd_audio, reinterpret_cast<sockaddr *>(&dir), &largo);
    s.puerto_audio = ntohs(dir.sin_port);
    return true;
}

} // namespace

int main(int argc, char **argv) {
    iniciar_redes();
    Servidor s;
    std::string ruta_log;
    int puerto_control = 9444;
    int puerto_audio = 9445;
    int puerto_web = 0;   // 0 = sin web
    std::string ruta_secreto;
    size_t maximo = 32;

    for (int i = 1; i + 1 < argc; ++i) {
        std::string a = argv[i];
        if (a == "--control") puerto_control = std::atoi(argv[i + 1]);
        else if (a == "--audio") puerto_audio = std::atoi(argv[i + 1]);
        else if (a == "--secreto-file") ruta_secreto = argv[i + 1];
        else if (a == "--maximo-por-sala") maximo = static_cast<size_t>(std::atoi(argv[i + 1]));
        else if (a == "--admin-file") {
            bool ok = false;
            s.clave_admin = leer_archivo(argv[i + 1], ok);
            if (!ok) { std::cerr << "error: no puedo leer la clave de administracion\n"; return 2; }
        }
        else if (a == "--admin") s.clave_admin = argv[i + 1];
        else if (a == "--cuentas-file") s.ruta_cuentas = argv[i + 1];
        else if (a == "--base-url") s.base_url = argv[i + 1];
        else if (a == "--spool") s.spool = argv[i + 1];
        else if (a == "--log") ruta_log = argv[i + 1];
        else if (a == "--web") puerto_web = std::atoi(argv[i + 1]);
        else if (a == "--web-cert") s.web_certificado = argv[i + 1];
        else if (a == "--web-clave") s.web_clave = argv[i + 1];
    }
    s.maximo_por_sala = maximo;
    if (!ruta_secreto.empty()) {
        bool ok = false;
        s.secreto = leer_archivo(ruta_secreto, ok);
        if (!ok) { std::cerr << "error: no puedo leer " << ruta_secreto << "\n"; return 2; }
    }
    const char *env = std::getenv("SRSALAS_SECRETO");
    if (s.secreto.empty() && env) s.secreto = env;

    cargar_cuentas(s);
    crear_admin_inicial(s, ruta_log);
    cargar_pendientes(s);
    cargar_salas(s);

    if (!abrir_control(s, puerto_control)) { std::cerr << "error: no puedo abrir el control\n"; return 1; }
    if (puerto_web > 0 && !http_abrir(puerto_web, s.fd_web)) {
        std::cerr << "error: no puedo abrir la web en el puerto " << puerto_web << "\n";
        return 1;
    }
    if (s.fd_web != SOCKET_INVALIDO && s.web_certificado.empty() != s.web_clave.empty()) {
        std::cerr << "error: para el https hacen falta --web-cert y --web-clave\n";
        return 2;
    }
#ifdef SRSALAS_TLS
    if (s.fd_web != SOCKET_INVALIDO && !s.web_certificado.empty()) {
        if (!tls_abrir(s.tls, s.web_certificado, s.web_clave)) {
            std::cerr << "error: no puedo cargar el certificado " << s.web_certificado << "\n";
            return 1;
        }
    }
#else
    if (s.fd_web != SOCKET_INVALIDO && !s.web_certificado.empty()) {
        std::cerr << "error: este binario se compilo sin OpenSSL; no puede servir https\n";
        return 1;
    }
#endif
    if (!abrir_audio(s, puerto_audio)) { std::cerr << "error: no puedo abrir el audio\n"; return 1; }
    std::cout << "srsalas-servidor escuchando: control " << puerto_control
              << ", audio " << s.puerto_audio;
    if (s.fd_web != SOCKET_INVALIDO)
        std::cout << ", web " << puerto_web << (s.web_certificado.empty() ? "" : " (https)");
    std::cout << std::endl;
    anotar(ruta_log, "escuchando: control " + std::to_string(puerto_control) +
                         ", audio " + std::to_string(s.puerto_audio) +
                         ", cuentas " + s.ruta_cuentas + ", spool " + s.spool);

    auto siguiente = std::chrono::steady_clock::now();
    while (s.seguir) {
        std::vector<pollfd> fds;
        fds.push_back({s.fd_control, POLLIN, 0});
        fds.push_back({s.fd_audio, POLLIN, 0});
        if (s.fd_web != SOCKET_INVALIDO) fds.push_back({s.fd_web, POLLIN, 0});
        size_t primero_miembro = fds.size();
        for (auto &par : s.miembros) fds.push_back({par.first, POLLIN, 0});
        size_t primero_invitado = fds.size();
        for (auto &par : s.invitados) fds.push_back({par.first, POLLIN, 0});

        auto ahora = std::chrono::steady_clock::now();
        auto espera = std::chrono::duration_cast<std::chrono::milliseconds>(siguiente - ahora).count();
        if (espera < 0) espera = 0;

        int listos = esperar(fds.data(), static_cast<int>(fds.size()), static_cast<int>(espera));
        if (listos < 0) break;

        if (fds[0].revents & POLLIN) {
            sockaddr_in dir{};
            tam_socket largo = sizeof(dir);
            socket_t fd = ::accept(s.fd_control, reinterpret_cast<sockaddr *>(&dir), &largo);
            if (fd != SOCKET_INVALIDO) {
                auto m = std::make_shared<Miembro>();
                m->fd = fd;
                m->sesion = s.siguiente_sesion++;
                m->ip = ip_de(dir);
                s.miembros[fd] = m;
            }
        }
        if (fds[1].revents & POLLIN) leer_audio(s);
        if (s.fd_web != SOCKET_INVALIDO && (fds[2].revents & POLLIN)) atender_web(s);

        for (size_t i = primero_invitado; i < fds.size(); ++i) {
            if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            auto it = s.invitados.find(fds[i].fd);
            if (it == s.invitados.end()) continue;
            char basura[512];
            // Del navegador no se espera nada todavia: se lee y se tira, que es
            // lo que ademas avisa de que se ha ido.
            if (canal_leer(it->second->canal, basura, sizeof(basura)) <= 0) it->second->muerto = true;
        }

        for (size_t i = primero_miembro; i < primero_invitado; ++i) {
            if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            auto it = s.miembros.find(fds[i].fd);
            if (it == s.miembros.end()) continue;
            leer_control(s, *it->second);
        }

        // Bajas: cerrar los que se fueron.
        for (auto it = s.miembros.begin(); it != s.miembros.end();) {
            if (it->second->fd == SOCKET_INVALIDO) {
                salir_de_sala(s, *it->second);
                cerrar_socket(it->first);
                it = s.miembros.erase(it);
            } else {
                ++it;
            }
        }

        if (std::chrono::steady_clock::now() >= siguiente) {
            mezclar_y_enviar(s);
            atender_invitados(s);
            siguiente += std::chrono::milliseconds(20);
            if (std::chrono::steady_clock::now() - siguiente > std::chrono::seconds(1))
                siguiente = std::chrono::steady_clock::now() + std::chrono::milliseconds(20);
        }
    }
    return 0;
}
