// actualizador.h - actualizador de Salas, con las reglas de casa:
//   - comprueba como mucho cada 24 horas,
//   - instala encima de lo que hay, sin copias en paralelo,
//   - canal dev para las pruebas, stable para lo que ya usa la gente,
//   - los instaladores viven en el hosting de serviciosderadio.com, no en GitHub.
//
// Windows: usa WinHTTP y CreateProcess. Compila solo en Windows.

#pragma once

#ifdef _WIN32

#include <windows.h>
#include <winhttp.h>
#include <string>
#include <ctime>

#pragma comment(lib, "winhttp.lib")

namespace salas {

inline std::wstring a_wchar(const std::string &s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

// Descarga una URL a memoria.
inline bool descargar(const std::wstring &url, std::string &datos) {
    datos.clear();
    URL_COMPONENTS partes{};
    partes.dwStructSize = sizeof(partes);
    wchar_t host[256] = {0}, ruta[1024] = {0};
    partes.lpszHostName = host;
    partes.dwHostNameLength = 256;
    partes.lpszUrlPath = ruta;
    partes.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &partes)) return false;

    HINTERNET sesion = WinHttpOpen(L"Salas/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                   WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!sesion) return false;
    HINTERNET conexion = WinHttpConnect(sesion, host, partes.nPort, 0);
    if (!conexion) { WinHttpCloseHandle(sesion); return false; }
    DWORD banderas = (partes.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET peticion = WinHttpOpenRequest(conexion, L"GET", ruta, nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, banderas);
    bool bien = false;
    if (peticion && WinHttpSendRequest(peticion, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                       WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(peticion, nullptr)) {
        DWORD codigo = 0, tam = sizeof(codigo);
        WinHttpQueryHeaders(peticion, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &codigo, &tam, WINHTTP_NO_HEADER_INDEX);
        if (codigo == 200) {
            DWORD leidos = 0;
            char trozo[8192];
            while (WinHttpReadData(peticion, trozo, sizeof(trozo), &leidos) && leidos > 0)
                datos.append(trozo, leidos);
            bien = true;
        }
    }
    if (peticion) WinHttpCloseHandle(peticion);
    WinHttpCloseHandle(conexion);
    WinHttpCloseHandle(sesion);
    return bien;
}

inline std::string leer_valor(const std::string &texto, const std::string &clave) {
    size_t p = texto.find(clave + "=");
    if (p == std::string::npos) return "";
    size_t ini = p + clave.size() + 1;
    size_t fin = texto.find('\n', ini);
    std::string v = texto.substr(ini, fin == std::string::npos ? std::string::npos : fin - ini);
    while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
    return v;
}

// Devuelve true si hay una version nueva. No instala nada.
inline bool hay_version_nueva(const std::string &canal, std::string &version,
                              std::string &enlace) {
    std::string texto;
    std::wstring url = a_wchar("https://serviciosderadio.com/software/updates/salas/" + canal +
                               "/version.txt");
    if (!descargar(url, texto)) return false;
    version = leer_valor(texto, "version");
    enlace = leer_valor(texto, "instalador");
    return !version.empty() && !enlace.empty();
}

// Comprueba cada 24 horas como mucho, guardando la ultima comprobacion en el registro.
inline bool toca_comprobar() {
    HKEY clave = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\ServiciosDeRadio\\Salas", 0, KEY_READ,
                      &clave) != ERROR_SUCCESS)
        return true;
    DWORD ultima = 0, tam = sizeof(ultima), tipo = 0;
    RegQueryValueExW(clave, L"UltimaComprobacion", nullptr, &tipo,
                     reinterpret_cast<LPBYTE>(&ultima), &tam);
    RegCloseKey(clave);
    return (static_cast<time_t>(time(nullptr)) - static_cast<time_t>(ultima)) > 24 * 3600;
}

inline void apuntar_comprobacion() {
    HKEY clave = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\ServiciosDeRadio\\Salas", 0, nullptr, 0,
                        KEY_WRITE, nullptr, &clave, nullptr) != ERROR_SUCCESS)
        return;
    DWORD ahora = static_cast<DWORD>(time(nullptr));
    RegSetValueExW(clave, L"UltimaComprobacion", 0, REG_DWORD,
                   reinterpret_cast<const BYTE *>(&ahora), sizeof(ahora));
    RegCloseKey(clave);
}

} // namespace salas

#endif // _WIN32
