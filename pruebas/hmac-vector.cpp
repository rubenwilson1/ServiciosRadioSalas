// Vector de prueba RFC 4231 (HMAC-SHA256), caso 1.
#include "../src/comun.h"
#include <cstdio>
#include <string>

int main() {
    std::string clave(20, '\x0b');
    std::string msg = "Hi There";
    auto mac = salas::hmac_sha256(clave, msg);
    printf("%s\n", salas::to_hex(mac.data(), mac.size()).c_str());
    return 0;
}
