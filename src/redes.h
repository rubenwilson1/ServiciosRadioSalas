// redes.h - capa de red de Salas: los mismos nombres en Linux y en Windows.
//
// El servidor y el nucleo del cliente usan esto para no repetir #ifdef por
// todas partes. En Windows hay que llamar a iniciar_redes() antes de abrir
// el primer socket.

#pragma once

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using socket_t = SOCKET;
using tam_socket = int;
typedef WSAPOLLFD pollfd;
static const int SIN_SIGPIPE = 0;   // Windows no tiene MSG_NOSIGNAL
static const socket_t SOCKET_INVALIDO = INVALID_SOCKET;
inline void cerrar_socket(socket_t s) { closesocket(s); }
inline int iniciar_redes() { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d); }
inline int esperar(pollfd *p, int n, int ms) { return WSAPoll(p, n, ms); }
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_t = int;
using tam_socket = socklen_t;
static const int SIN_SIGPIPE = MSG_NOSIGNAL;
static const socket_t SOCKET_INVALIDO = -1;
inline void cerrar_socket(socket_t s) { ::close(s); }
inline int iniciar_redes() { return 0; }
inline int esperar(pollfd *p, int n, int ms) { return ::poll(p, n, ms); }
#endif

// setsockopt pide el valor como const char* en Windows.
inline int opcion_socket(socket_t s, int nivel, int opcion, int valor) {
#ifdef _WIN32
    return ::setsockopt(s, nivel, opcion, reinterpret_cast<const char *>(&valor), sizeof(valor));
#else
    return ::setsockopt(s, nivel, opcion, &valor, sizeof(valor));
#endif
}
