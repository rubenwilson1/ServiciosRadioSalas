// audio-wasapi.h - microfono y altavoces de la aplicacion de Windows.
//
// Captura y reproduccion con WASAPI en modo compartido, pidiendo directamente
// PCM de 16 kHz mono a la entrada y el formato de la sala a la salida: Windows
// hace la conversion al formato del dispositivo (AUTOCONVERTPCM), asi que no
// hay que escribir remuestreadores y el microfono no se queda con el otro.
//
// Dos hilos, uno por sentido. El de captura entrega bloques de 20 ms por el
// aviso de al_capturar(); el de reproduccion saca del bufer (cola-audio.h) y
// escribe en el altavoz.
//
// Fuera de Windows queda una version vacia para que el resto compile.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <objbase.h>
#include <propidl.h>
#include <propsys.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include "cola-audio.h"
#include "formato-audio.h"

namespace salas {

struct DispositivoAudio {
    std::wstring id;     // identificador del dispositivo; vacio es el del sistema
    std::string nombre;  // lo que se lee en la lista
};

namespace audio_detalle {

// PKEY_Device_FriendlyName. Se escribe aqui para no depender de INITGUID.
static const PROPERTYKEY kNombreAmigable = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

inline std::string a_utf8(const wchar_t *texto) {
    if (texto == nullptr || *texto == L'\0') return std::string();
    int largo = ::WideCharToMultiByte(CP_UTF8, 0, texto, -1, nullptr, 0, nullptr, nullptr);
    if (largo <= 1) return std::string();
    std::string salida(static_cast<size_t>(largo - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, texto, -1, &salida[0], largo, nullptr, nullptr);
    return salida;
}

inline std::string error_de(const char *que, HRESULT hr) {
    char texto[160];
    std::snprintf(texto, sizeof(texto), "%s (0x%08lx)", que,
                  static_cast<unsigned long>(hr));
    return std::string(texto);
}

// Abre el dispositivo y deja el cliente de audio listo en modo compartido.
// El llamante suelta lo que recibe con Release().
inline HRESULT abrir_cliente(const std::wstring &id, bool captura, int frecuencia, int canales,
                             IAudioClient **cliente_salida) {
    *cliente_salida = nullptr;
    IMMDeviceEnumerator *enumerador = nullptr;
    HRESULT hr = ::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    __uuidof(IMMDeviceEnumerator),
                                    reinterpret_cast<void **>(&enumerador));
    if (FAILED(hr)) return hr;

    IMMDevice *dispositivo = nullptr;
    if (id.empty())
        hr = enumerador->GetDefaultAudioEndpoint(captura ? eCapture : eRender, eConsole,
                                                 &dispositivo);
    else
        hr = enumerador->GetDevice(id.c_str(), &dispositivo);
    enumerador->Release();
    if (FAILED(hr)) return hr;

    IAudioClient *cliente = nullptr;
    hr = dispositivo->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                               reinterpret_cast<void **>(&cliente));
    dispositivo->Release();
    if (FAILED(hr)) return hr;

    WAVEFORMATEX formato{};
    formato.wFormatTag = WAVE_FORMAT_PCM;
    formato.nChannels = static_cast<WORD>(canales);
    formato.nSamplesPerSec = static_cast<DWORD>(frecuencia);
    formato.wBitsPerSample = 16;
    formato.nBlockAlign = static_cast<WORD>(canales * 2);
    formato.nAvgBytesPerSec = formato.nSamplesPerSec * formato.nBlockAlign;
    formato.cbSize = 0;

    hr = cliente->Initialize(AUDCLNT_SHAREMODE_SHARED,
                             AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                 AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                             0, 0, &formato, nullptr);
    if (FAILED(hr)) {
        cliente->Release();
        return hr;
    }
    *cliente_salida = cliente;
    return S_OK;
}

} // namespace audio_detalle

class MotorAudio {
public:
    ~MotorAudio() { parar(); }

    void al_capturar(std::function<void(const int16_t *, size_t)> aviso) {
        al_capturar_ = std::move(aviso);
    }

    // Lista de microfonos (captura) o altavoces (reproduccion).
    static std::vector<DispositivoAudio> dispositivos(bool captura) {
        std::vector<DispositivoAudio> salida;
        HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        bool desinicializar = SUCCEEDED(hr);
        IMMDeviceEnumerator *enumerador = nullptr;
        if (SUCCEEDED(::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                         __uuidof(IMMDeviceEnumerator),
                                         reinterpret_cast<void **>(&enumerador)))) {
            IMMDeviceCollection *coleccion = nullptr;
            if (SUCCEEDED(enumerador->EnumAudioEndpoints(captura ? eCapture : eRender,
                                                         DEVICE_STATE_ACTIVE, &coleccion))) {
                UINT cuantos = 0;
                coleccion->GetCount(&cuantos);
                for (UINT i = 0; i < cuantos; ++i) {
                    IMMDevice *dispositivo = nullptr;
                    if (FAILED(coleccion->Item(i, &dispositivo))) continue;
                    DispositivoAudio d;
                    LPWSTR id = nullptr;
                    if (SUCCEEDED(dispositivo->GetId(&id)) && id != nullptr) {
                        d.id = id;
                        ::CoTaskMemFree(id);
                    }
                    IPropertyStore *propiedades = nullptr;
                    if (SUCCEEDED(dispositivo->OpenPropertyStore(STGM_READ, &propiedades))) {
                        PROPVARIANT valor;
                        ::PropVariantInit(&valor);
                        if (SUCCEEDED(propiedades->GetValue(audio_detalle::kNombreAmigable,
                                                            &valor)) &&
                            valor.vt == VT_LPWSTR)
                            d.nombre = audio_detalle::a_utf8(valor.pwszVal);
                        ::PropVariantClear(&valor);
                        propiedades->Release();
                    }
                    if (d.nombre.empty()) d.nombre = "Dispositivo " + std::to_string(i + 1);
                    salida.push_back(d);
                    dispositivo->Release();
                }
                coleccion->Release();
            }
            enumerador->Release();
        }
        if (desinicializar) ::CoUninitialize();
        return salida;
    }

    // Arranca la captura. Los fallos del dispositivo se ven en ultimo_error().
    bool iniciar_captura(const std::wstring &id) {
        parar_captura();
        {
            std::lock_guard<std::mutex> guard(candado_error_);
            error_captura_.clear();
        }
        parar_captura_.store(false);
        captura_.store(false);
        hilo_captura_ = std::thread([this, id] { bucle_captura(id); });
        return true;
    }

    void parar_captura() {
        parar_captura_.store(true);
        if (hilo_captura_.joinable()) hilo_captura_.join();
        captura_.store(false);
    }

    bool captura_activa() const { return captura_.load(); }

    bool iniciar_reproduccion(const std::wstring &id, int frecuencia, int canales) {
        parar_reproduccion();
        {
            std::lock_guard<std::mutex> guard(candado_error_);
            error_reproduccion_.clear();
        }
        cola_.fijar_formato(frecuencia, canales);
        parar_reproduccion_.store(false);
        reproduccion_.store(false);
        hilo_reproduccion_ = std::thread([this, id, frecuencia, canales] {
            bucle_reproduccion(id, frecuencia, canales);
        });
        return true;
    }

    void parar_reproduccion() {
        parar_reproduccion_.store(true);
        if (hilo_reproduccion_.joinable()) hilo_reproduccion_.join();
        reproduccion_.store(false);
        cola_.limpiar();
    }

    bool reproduccion_activa() const { return reproduccion_.load(); }

    void encolar(const int16_t *muestras, size_t valores) { cola_.encolar(muestras, valores); }
    void limpiar_cola() { cola_.limpiar(); }
    size_t huecos() const { return cola_.huecos(); }

    std::string ultimo_error() const {
        std::lock_guard<std::mutex> guard(candado_error_);
        return error_reproduccion_.empty() ? error_captura_ : error_reproduccion_;
    }

    void parar() {
        parar_captura();
        parar_reproduccion();
    }

private:
    void bucle_captura(std::wstring id) {
        ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IAudioClient *cliente = nullptr;
        HRESULT hr = audio_detalle::abrir_cliente(id, true, 16000, 1, &cliente);
        if (FAILED(hr)) {
            guardar_error(true, audio_detalle::error_de("No puedo abrir el microfono", hr));
            ::CoUninitialize();
            return;
        }
        IAudioCaptureClient *captura = nullptr;
        hr = cliente->GetService(__uuidof(IAudioCaptureClient),
                                 reinterpret_cast<void **>(&captura));
        if (FAILED(hr)) {
            guardar_error(true, audio_detalle::error_de("El microfono no da captura", hr));
            cliente->Release();
            ::CoUninitialize();
            return;
        }
        hr = cliente->Start();
        if (FAILED(hr)) {
            guardar_error(true, audio_detalle::error_de("No puedo arrancar el microfono", hr));
            captura->Release();
            cliente->Release();
            ::CoUninitialize();
            return;
        }
        captura_.store(true);

        std::vector<int16_t> acumulado;
        acumulado.reserve(MUESTRAS_MICRO * 4);
        while (!parar_captura_.load()) {
            UINT32 paquete = 0;
            if (FAILED(captura->GetNextPacketSize(&paquete))) break;
            while (paquete > 0) {
                BYTE *datos = nullptr;
                UINT32 frames = 0;
                DWORD indicadores = 0;
                if (FAILED(captura->GetBuffer(&datos, &frames, &indicadores, nullptr, nullptr)))
                    break;
                if (frames > 0) {
                    if ((indicadores & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || datos == nullptr)
                        acumulado.insert(acumulado.end(), frames, 0);
                    else
                        acumulado.insert(acumulado.end(),
                                         reinterpret_cast<const int16_t *>(datos),
                                         reinterpret_cast<const int16_t *>(datos) + frames);
                    while (acumulado.size() >= MUESTRAS_MICRO) {
                        if (al_capturar_) al_capturar_(acumulado.data(), MUESTRAS_MICRO);
                        acumulado.erase(acumulado.begin(),
                                        acumulado.begin() + static_cast<long>(MUESTRAS_MICRO));
                    }
                }
                captura->ReleaseBuffer(frames);
                if (FAILED(captura->GetNextPacketSize(&paquete))) break;
            }
            ::Sleep(4);
        }

        cliente->Stop();
        captura->Release();
        cliente->Release();
        captura_.store(false);
        ::CoUninitialize();
    }

    void bucle_reproduccion(std::wstring id, int frecuencia, int canales) {
        ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IAudioClient *cliente = nullptr;
        HRESULT hr = audio_detalle::abrir_cliente(id, false, frecuencia, canales, &cliente);
        if (FAILED(hr)) {
            guardar_error(false, audio_detalle::error_de("No puedo abrir los altavoces", hr));
            ::CoUninitialize();
            return;
        }
        IAudioRenderClient *altavoz = nullptr;
        hr = cliente->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void **>(&altavoz));
        if (FAILED(hr)) {
            guardar_error(false, audio_detalle::error_de("Los altavoces no dan salida", hr));
            cliente->Release();
            ::CoUninitialize();
            return;
        }
        UINT32 tam_buffer = 0;
        if (FAILED(cliente->GetBufferSize(&tam_buffer)) || FAILED(cliente->Start())) {
            guardar_error(false, "No puedo arrancar los altavoces");
            altavoz->Release();
            cliente->Release();
            ::CoUninitialize();
            return;
        }
        reproduccion_.store(true);

        std::vector<int16_t> trozo;
        while (!parar_reproduccion_.load()) {
            UINT32 relleno = 0;
            if (FAILED(cliente->GetCurrentPadding(&relleno))) break;
            UINT32 libre = tam_buffer - relleno;
            if (libre == 0) {
                ::Sleep(3);
                continue;
            }
            BYTE *datos = nullptr;
            if (FAILED(altavoz->GetBuffer(libre, &datos))) break;
            trozo.resize(static_cast<size_t>(libre) * static_cast<size_t>(canales));
            cola_.sacar(trozo.data(), trozo.size());
            std::memcpy(datos, trozo.data(), trozo.size() * sizeof(int16_t));
            altavoz->ReleaseBuffer(libre, 0);
            ::Sleep(4);
        }

        cliente->Stop();
        altavoz->Release();
        cliente->Release();
        reproduccion_.store(false);
        ::CoUninitialize();
    }

    void guardar_error(bool captura, const std::string &texto) {
        std::lock_guard<std::mutex> guard(candado_error_);
        if (captura)
            error_captura_ = texto;
        else
            error_reproduccion_ = texto;
    }

    std::thread hilo_captura_;
    std::thread hilo_reproduccion_;
    std::atomic<bool> parar_captura_{true};
    std::atomic<bool> parar_reproduccion_{true};
    std::atomic<bool> captura_{false};
    std::atomic<bool> reproduccion_{false};
    std::function<void(const int16_t *, size_t)> al_capturar_;
    ColaAudio cola_;
    mutable std::mutex candado_error_;
    std::string error_captura_;
    std::string error_reproduccion_;
};

} // namespace salas

#else  // fuera de Windows: el audio no existe, pero el resto compila igual.

namespace salas {

struct DispositivoAudio {
    std::wstring id;
    std::string nombre;
};

class MotorAudio {
public:
    void al_capturar(std::function<void(const int16_t *, size_t)>) {}
    static std::vector<DispositivoAudio> dispositivos(bool) { return {}; }
    bool iniciar_captura(const std::wstring &) { return false; }
    void parar_captura() {}
    bool captura_activa() const { return false; }
    bool iniciar_reproduccion(const std::wstring &, int, int) { return false; }
    void parar_reproduccion() {}
    bool reproduccion_activa() const { return false; }
    void encolar(const int16_t *, size_t) {}
    void limpiar_cola() {}
    size_t huecos() const { return 0; }
    std::string ultimo_error() const { return "El audio solo esta en la version de Windows"; }
    void parar() {}
};

} // namespace salas

#endif
