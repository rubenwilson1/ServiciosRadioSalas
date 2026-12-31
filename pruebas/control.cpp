// control - manda ordenes al servidor de salas y muestra las respuestas.
//
//   control --control 127.0.0.1:19444 --line "HOLA 1" --line "SALA prueba -" --esperar 300

#include "../src/comun.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char **argv) {
    std::string destino = "127.0.0.1:19444";
    std::vector<std::string> lineas;
    int esperar = 300;
    for (int i = 1; i + 1 < argc; ++i) {
        std::string a = argv[i];
        if (a == "--control") destino = argv[i + 1];
        else if (a == "--line") lineas.push_back(argv[i + 1]);
        else if (a == "--esperar") esperar = std::atoi(argv[i + 1]);
    }
    size_t dos = destino.find(':');
    std::string host = destino.substr(0, dos);
    int puerto = std::atoi(destino.substr(dos + 1).c_str());

    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in dir{};
    dir.sin_family = AF_INET;
    dir.sin_port = htons(static_cast<uint16_t>(puerto));
    ::inet_pton(AF_INET, host.c_str(), &dir.sin_addr);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&dir), sizeof(dir)) < 0) {
        std::cerr << "no puedo conectar\n";
        return 1;
    }

    for (auto &linea : lineas) {
        std::string datos = linea + "\n";
        ::send(fd, datos.data(), datos.size(), MSG_NOSIGNAL);
        std::string buf;
        auto limite = std::chrono::steady_clock::now() + std::chrono::milliseconds(esperar);
        while (std::chrono::steady_clock::now() < limite) {
            auto restante = std::chrono::duration_cast<std::chrono::milliseconds>(
                limite - std::chrono::steady_clock::now()).count();
            pollfd p{fd, POLLIN, 0};
            if (::poll(&p, 1, static_cast<int>(restante < 0 ? 0 : restante)) <= 0) break;
            char c;
            ssize_t n = ::recv(fd, &c, 1, 0);
            if (n <= 0) break;
            if (c == '\n') {
                std::cout << buf << "\n";
                buf.clear();
            } else buf.push_back(c);
        }
        if (!buf.empty()) std::cout << buf << "\n";
    }
    ::close(fd);
    return 0;
}
