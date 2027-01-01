// app.cpp - aplicacion de Windows de Salas (Servicios de Radio).
//
// Interfaz con wxWidgets, accesible con NVDA, sobre el nucleo de cliente/nucleo.h
// y el audio de cliente/audio-wasapi.h.
//
// Lo que hace hoy: entrar con cuenta, listar salas, crear sala publica, unirse,
// ver los participantes, chat de sala, enviar archivo, elegir microfono y
// altavoces, y hablar y escuchar en la sala (Alt+1 abre el microfono, Alt+2 lo
// cierra).

#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/textdlg.h>
#include <wx/filedlg.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/timer.h>
#include <wx/stdpaths.h>
#include <wx/tglbtn.h>
#include <wx/utils.h>

#include <atomic>
#include <chrono>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "audio-wasapi.h"
#include "formato-audio.h"
#include "nucleo.h"

using namespace salas;

// Los textos con acentos se pasan siempre por aqui: asi NVDA los lee bien
// aunque el fuente vaya en UTF-8.
static wxString U8(const char *texto) { return wxString::FromUTF8(texto); }

class VentanaSalas : public wxFrame {
public:
    VentanaSalas() : wxFrame(nullptr, wxID_ANY, "Salas - Servicios de Radio", wxDefaultPosition,
                              wxSize(940, 640)) {
        auto *panel = new wxPanel(this);
        auto *vertical = new wxBoxSizer(wxVERTICAL);

        auto *filaArriba = new wxBoxSizer(wxHORIZONTAL);
        estado_ = new wxStaticText(panel, wxID_ANY, U8("Sin conectar"));
        botonConectar_ = new wxButton(panel, wxID_ANY, U8("Conectar"));
        botonConectar_->Bind(wxEVT_BUTTON, &VentanaSalas::AlConectar, this);
        botonLocal_ = new wxButton(panel, wxID_ANY, U8("Servidor en este PC"));
        botonLocal_->Bind(wxEVT_BUTTON, &VentanaSalas::AlServidorLocal, this);
        filaArriba->Add(estado_, 1, wxALIGN_CENTER_VERTICAL | wxALL, 6);
        filaArriba->Add(botonLocal_, 0, wxALL, 6);
        filaArriba->Add(botonConectar_, 0, wxALL, 6);
        vertical->Add(filaArriba, 0, wxEXPAND);

        // Datos de conexion a la vista: nada de cuadros de dialogo escondidos.
        auto *filaDatos = new wxBoxSizer(wxHORIZONTAL);
        servidor_ = new wxTextCtrl(panel, wxID_ANY, "127.0.0.1");
        usuario_ = new wxTextCtrl(panel, wxID_ANY, "");
        clave_ = new wxTextCtrl(panel, wxID_ANY, "", wxDefaultPosition, wxDefaultSize,
                                wxTE_PASSWORD);
        filaDatos->Add(new wxStaticText(panel, wxID_ANY, U8("Servidor")), 0,
                       wxALIGN_CENTER_VERTICAL | wxALL, 4);
        filaDatos->Add(servidor_, 2, wxEXPAND | wxALL, 4);
        filaDatos->Add(new wxStaticText(panel, wxID_ANY, U8("Usuario")), 0,
                       wxALIGN_CENTER_VERTICAL | wxALL, 4);
        filaDatos->Add(usuario_, 1, wxEXPAND | wxALL, 4);
        filaDatos->Add(new wxStaticText(panel, wxID_ANY, U8("Contraseña")), 0,
                       wxALIGN_CENTER_VERTICAL | wxALL, 4);
        filaDatos->Add(clave_, 1, wxEXPAND | wxALL, 4);
        vertical->Add(filaDatos, 0, wxEXPAND);

        // Audio: microfono, altavoces y el boton de hablar.
        auto *filaAudio = new wxBoxSizer(wxHORIZONTAL);
        micro_ = new wxChoice(panel, wxID_ANY);
        altavoces_ = new wxChoice(panel, wxID_ANY);
        botonHablar_ = new wxToggleButton(panel, wxID_ANY, U8("Micrófono (Alt+1)"));
        botonHablar_->Bind(wxEVT_TOGGLEBUTTON, &VentanaSalas::AlPulsarBotonHablar, this);
        micro_->Bind(wxEVT_CHOICE, &VentanaSalas::AlCambiarMicrofono, this);
        altavoces_->Bind(wxEVT_CHOICE, &VentanaSalas::AlCambiarAltavoces, this);
        estado_audio_ = new wxStaticText(panel, wxID_ANY, U8("Audio sin preparar"));
        filaAudio->Add(new wxStaticText(panel, wxID_ANY, U8("Micrófono")), 0,
                       wxALIGN_CENTER_VERTICAL | wxALL, 4);
        filaAudio->Add(micro_, 1, wxEXPAND | wxALL, 4);
        filaAudio->Add(new wxStaticText(panel, wxID_ANY, U8("Altavoces")), 0,
                       wxALIGN_CENTER_VERTICAL | wxALL, 4);
        filaAudio->Add(altavoces_, 1, wxEXPAND | wxALL, 4);
        filaAudio->Add(botonHablar_, 0, wxALIGN_CENTER_VERTICAL | wxALL, 4);
        vertical->Add(filaAudio, 0, wxEXPAND);
        vertical->Add(estado_audio_, 0, wxLEFT | wxBOTTOM, 6);

        auto *filaSalas = new wxBoxSizer(wxHORIZONTAL);
        salas_ = new wxListBox(panel, wxID_ANY);
        salas_->Bind(wxEVT_LISTBOX_DCLICK, &VentanaSalas::AlEntrarSala, this);
        botonUnirse_ = new wxButton(panel, wxID_ANY, U8("Entrar en la sala"));
        botonUnirse_->Bind(wxEVT_BUTTON, &VentanaSalas::AlEntrarSala, this);
        botonCrear_ = new wxButton(panel, wxID_ANY, U8("Crear sala"));
        botonCrear_->Bind(wxEVT_BUTTON, &VentanaSalas::AlCrearSala, this);
        botonListar_ = new wxButton(panel, wxID_ANY, U8("Actualizar lista"));
        botonListar_->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { AlListar(); });
        auto *columnaBotones = new wxBoxSizer(wxVERTICAL);
        columnaBotones->Add(botonUnirse_, 0, wxEXPAND | wxALL, 4);
        columnaBotones->Add(botonCrear_, 0, wxEXPAND | wxALL, 4);
        columnaBotones->Add(botonListar_, 0, wxEXPAND | wxALL, 4);
        filaSalas->Add(salas_, 2, wxEXPAND | wxALL, 6);
        filaSalas->Add(columnaBotones, 0, wxEXPAND);
        vertical->Add(filaSalas, 1, wxEXPAND);

        auto *etiquetaGente = new wxStaticText(panel, wxID_ANY, U8("En la sala"));
        vertical->Add(etiquetaGente, 0, wxLEFT | wxTOP, 6);
        gente_ = new wxListBox(panel, wxID_ANY);
        vertical->Add(gente_, 1, wxEXPAND | wxALL, 6);

        auto *etiquetaChat = new wxStaticText(panel, wxID_ANY, U8("Chat de la sala"));
        vertical->Add(etiquetaChat, 0, wxLEFT | wxTOP, 6);
        chat_ = new wxTextCtrl(panel, wxID_ANY, "", wxDefaultPosition, wxSize(-1, 140),
                               wxTE_MULTILINE | wxTE_READONLY);
        vertical->Add(chat_, 1, wxEXPAND | wxALL, 6);
        auto *filaChat = new wxBoxSizer(wxHORIZONTAL);
        escribir_ = new wxTextCtrl(panel, wxID_ANY, "");
        escribir_->Bind(wxEVT_TEXT_ENTER, &VentanaSalas::AlEnviarChat, this);
        auto *botonEnviar = new wxButton(panel, wxID_ANY, U8("Enviar"));
        botonEnviar->Bind(wxEVT_BUTTON, &VentanaSalas::AlEnviarChat, this);
        auto *botonArchivo = new wxButton(panel, wxID_ANY, U8("Enviar archivo"));
        botonArchivo->Bind(wxEVT_BUTTON, &VentanaSalas::AlEnviarArchivo, this);
        filaChat->Add(escribir_, 1, wxEXPAND | wxALL, 4);
        filaChat->Add(botonEnviar, 0, wxALL, 4);
        filaChat->Add(botonArchivo, 0, wxALL, 4);
        vertical->Add(filaChat, 0, wxEXPAND);

        panel->SetSizer(vertical);

        // Alt+1: abrir o cerrar el microfono. Alt+2: cerrarlo.
        Bind(wxEVT_CHAR_HOOK, &VentanaSalas::AlPulsarTecla, this);

        // El microfono entrega 20 ms y de aqui salen los paquetes a la sala.
        motor_.al_capturar([this](const int16_t *muestras, size_t cuantas) {
            EnviarMicro(muestras, cuantas);
        });
        CargarDispositivos();

        temporizador_ = new wxTimer(this);
        Bind(wxEVT_TIMER, &VentanaSalas::AlLatir, this);
        temporizador_->Start(20);
    }

    ~VentanaSalas() override {
        // Primero se paran los hilos de audio: usan el cliente y no deben
        // quedarse con el a medias.
        motor_.parar();
    }

private:
    // ---------- audio ----------

    void CargarDispositivos() {
        micro_->Clear();
        micros_.clear();
        micro_->Append(U8("(el del sistema)"));
        micros_.emplace_back();
        for (auto &d : MotorAudio::dispositivos(true)) {
            micro_->Append(wxString::FromUTF8(d.nombre));
            micros_.push_back(d.id);
        }
        micro_->SetSelection(0);

        altavoces_->Clear();
        ids_altavoces_.clear();
        altavoces_->Append(U8("(el del sistema)"));
        ids_altavoces_.emplace_back();
        for (auto &d : MotorAudio::dispositivos(false)) {
            altavoces_->Append(wxString::FromUTF8(d.nombre));
            ids_altavoces_.push_back(d.id);
        }
        altavoces_->SetSelection(0);
    }

    std::wstring MicroElegido() {
        int i = micro_->GetSelection();
        if (i < 0 || static_cast<size_t>(i) >= micros_.size()) return std::wstring();
        return micros_[static_cast<size_t>(i)];
    }

    std::wstring AltavocesElegidos() {
        int i = altavoces_->GetSelection();
        if (i < 0 || static_cast<size_t>(i) >= ids_altavoces_.size()) return std::wstring();
        return ids_altavoces_[static_cast<size_t>(i)];
    }

    void IniciarCaptura() {
        if (!cliente_) return;
        motor_.iniciar_captura(MicroElegido());
        ActualizarEstadoAudio();
    }

    void IniciarReproduccion() {
        if (!en_sala_.load()) return;
        uint8_t codec = codec_sala_.load();
        motor_.iniciar_reproduccion(AltavocesElegidos(), frecuencia_de(codec),
                                    salas::canales(codec));
        ActualizarEstadoAudio();
    }

    void AlCambiarMicrofono(wxCommandEvent &) {
        if (cliente_) IniciarCaptura();
    }

    void AlCambiarAltavoces(wxCommandEvent &) {
        if (en_sala_.load()) IniciarReproduccion();
    }

    // Lo llama el hilo de captura cada 20 ms.
    void EnviarMicro(const int16_t *muestras, size_t cuantas) {
        if (!en_sala_.load()) return;
        static thread_local std::vector<int16_t> paquete;
        static thread_local std::chrono::steady_clock::time_point ultimo_silencio;
        uint8_t codec = codec_sala_.load();
        if (hablando_.load()) {
            if (convertir_micro(codec, muestras, cuantas, paquete) == 0) return;
        } else {
            // En silencio se manda un paquete vacio de vez en cuando para que
            // el servidor sepa donde estamos y nos pueda mandar la mezcla.
            auto ahora = std::chrono::steady_clock::now();
            if (ahora - ultimo_silencio < std::chrono::milliseconds(200)) return;
            ultimo_silencio = ahora;
            paquete.assign(valores_por_paquete(codec), 0);
            if (paquete.empty()) return;
        }
        std::lock_guard<std::mutex> guard(envio_mutex_);
        if (cliente_) cliente_->enviar_audio(paquete.data(), paquete.size());
    }

    void AplicarHablar(bool hablar) {
        hablando_.store(hablar);
        botonHablar_->SetValue(hablar);
        botonHablar_->SetLabel(hablar ? U8("Hablando (Alt+1)") : U8("Micrófono (Alt+1)"));
        ActualizarEstadoAudio();
    }

    void AlPulsarBotonHablar(wxCommandEvent &) { AplicarHablar(botonHablar_->GetValue()); }

    void ActualizarEstadoAudio() {
        wxString texto;
        if (!cliente_) {
            texto = U8("Audio sin conectar");
        } else {
            texto = U8("Micrófono: ");
            texto += motor_.captura_activa() ? U8("listo") : U8("parado");
            texto += U8(", altavoces: ");
            texto += motor_.reproduccion_activa() ? U8("listos") : U8("parados");
            if (en_sala_.load()) {
                texto += U8(", sala en ");
                texto += wxString::FromUTF8(nombre_codec(codec_sala_.load()));
                texto += hablando_.load() ? U8(", hablando") : U8(", en silencio");
            }
            size_t huecos = motor_.huecos();
            if (huecos > 0) {
                texto += U8(" (cortes: ");
                texto += wxString::Format("%lu", static_cast<unsigned long>(huecos));
                texto += ")";
            }
        }
        // Solo se toca la etiqueta cuando cambia, para no hablar por hablar.
        if (texto != estado_audio_->GetLabel()) estado_audio_->SetLabel(texto);
    }

    // ---------- conexion ----------

    void AlConectar(wxCommandEvent &) {
        motor_.parar();
        if (!cliente_) cliente_ = std::make_unique<Cliente>();
        std::string host = servidor_->GetValue().ToStdString();
        if (host.empty()) host = "127.0.0.1";
        if (!cliente_->conectar(host, 9444)) {
            estado_->SetLabel(U8("No puedo conectar con el servidor ") + wxString::FromUTF8(host));
            cliente_.reset();
            return;
        }
        wxString usuario = usuario_->GetValue();
        if (usuario.empty()) {
            wxTextEntryDialog dialogo(this, U8("Usuario"), U8("Entrar"));
            if (dialogo.ShowModal() != wxID_OK) return;
            usuario = dialogo.GetValue();
            usuario_->SetValue(usuario);
        }
        wxString clave = clave_->GetValue();
        if (clave.empty()) {
            wxPasswordEntryDialog dialogo(this, U8("Contraseña"), U8("Entrar"));
            if (dialogo.ShowModal() != wxID_OK) return;
            clave = dialogo.GetValue();
            clave_->SetValue(clave);
        }
        if (!cliente_->entrar(usuario.ToStdString(), clave.ToStdString())) {
            estado_->SetLabel(U8("Usuario o contraseña incorrectos, o cuenta sin activar"));
            return;
        }
        estado_->SetLabel(U8("Conectado como ") + usuario);
        cliente_->al_recibir_audio(
            [this](const int16_t *muestras, size_t cuantas) { motor_.encolar(muestras, cuantas); });
        IniciarCaptura();
        AlListar();
    }

    // Arranca el servidor en este mismo PC, sin ventana ni configuracion.
    void AlServidorLocal(wxCommandEvent &) {
        wxString carpeta = CarpetaDatos();
        if (!wxFileName::DirExists(carpeta))
            wxFileName::Mkdir(carpeta, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        wxFileName exe(wxStandardPaths::Get().GetExecutablePath());
        wxString rutaServidor = exe.GetPathWithSep() + "Salas-servidor.exe";
        if (!wxFileName::FileExists(rutaServidor)) {
            wxMessageBox(U8("No encuentro Salas-servidor.exe junto a la aplicación."),
                         U8("Servidor en este PC"), wxOK | wxICON_ERROR, this);
            return;
        }
        wxString orden = "\"" + rutaServidor + "\" --control 9444 --audio 9445"
                         " --cuentas-file \"" + carpeta + "\\cuentas.txt\""
                         " --spool \"" + carpeta + "\\spool\""
                         " --log \"" + carpeta + "\\servidor.log\"";
#ifdef _WIN32
        STARTUPINFOA arranque{};
        arranque.cb = sizeof(arranque);
        arranque.dwFlags = STARTF_USESHOWWINDOW;
        arranque.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION proceso{};
        std::string linea = orden.ToStdString();
        if (!CreateProcessA(nullptr, linea.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                            nullptr, nullptr, &arranque, &proceso)) {
            wxMessageBox(U8("No pude arrancar el servidor."), U8("Servidor en este PC"),
                         wxOK | wxICON_ERROR, this);
            return;
        }
        CloseHandle(proceso.hThread);
        CloseHandle(proceso.hProcess);
#else
        wxExecute(orden, wxEXEC_ASYNC);
#endif
        wxMilliSleep(1500);
        servidor_->SetValue("127.0.0.1");
        estado_->SetLabel(U8("Servidor en este PC en marcha"));
        LeerAdminInicial();
    }

    // La clave del administrador la genera el servidor la primera vez y la deja
    // en admin-inicial.txt; aqui se le muestra y se rellenan los campos.
    void LeerAdminInicial() {
        wxString ruta = CarpetaDatos() + "\\admin-inicial.txt";
        std::ifstream f(ruta.ToStdString());
        if (!f) return;
        std::string usuario, clave, linea;
        while (std::getline(f, linea)) {
            if (linea.rfind("usuario=", 0) == 0) usuario = linea.substr(8);
            else if (linea.rfind("clave=", 0) == 0) clave = linea.substr(6);
        }
        if (usuario.empty() || clave.empty()) return;
        usuario_->SetValue(wxString::FromUTF8(usuario));
        clave_->SetValue(wxString::FromUTF8(clave));
        wxMessageBox(U8("Cuenta de administrador de este PC.\n\nUsuario: ") +
                         wxString::FromUTF8(usuario) + U8("\nContraseña: ") +
                         wxString::FromUTF8(clave) +
                         U8("\n\nYa está escrita en los campos de arriba. Pulsa Conectar."),
                     U8("Servidor en este PC"), wxOK | wxICON_INFORMATION, this);
    }

    wxString CarpetaDatos() { return wxStandardPaths::Get().GetUserDataDir(); }

    void AlListar() {
        if (!cliente_) return;
        salas_->Clear();
        for (auto &l : cliente_->listar()) salas_->Append(wxString::FromUTF8(l));
    }

    void AlEntrarSala(wxCommandEvent &) {
        if (!cliente_) return;
        int i = salas_->GetSelection();
        if (i == wxNOT_FOUND) return;
        wxString linea = salas_->GetString(i);
        wxString nombre = linea.AfterFirst(' ').BeforeFirst(' ');
        if (!cliente_->unirse(nombre.ToStdString())) {
            chat_->AppendText(U8("No se puede entrar en ") + nombre + "\n");
            return;
        }
        uint8_t codec = PCM16E;
        if (codec_desde_nombre(cliente_->codec(), codec)) codec_sala_.store(codec);
        en_sala_.store(true);
        estado_->SetLabel(U8("En la sala ") + nombre);
        IniciarReproduccion();
        ActualizarEstadoAudio();
    }

    void AlCrearSala(wxCommandEvent &) {
        if (!cliente_) return;
        wxTextEntryDialog dialogo(this, U8("Nombre de la sala (minúsculas y guiones)"),
                                  U8("Crear sala"));
        if (dialogo.ShowModal() != wxID_OK) return;
        if (!cliente_->crear(dialogo.GetValue().ToStdString(), true)) {
            chat_->AppendText(U8("No se pudo crear la sala\n"));
            return;
        }
        AlListar();
    }

    void AlEnviarChat(wxCommandEvent &) {
        if (!cliente_ || escribir_->GetValue().IsEmpty()) return;
        cliente_->chat(escribir_->GetValue().ToStdString());
        escribir_->Clear();
    }

    void AlEnviarArchivo(wxCommandEvent &) {
        if (!cliente_) return;
        wxFileDialog dialogo(this, U8("Archivo para la sala"), "", "",
                             U8("Todos los archivos (*.*)|*.*"), wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (dialogo.ShowModal() != wxID_OK) return;
        wxFile archivo(dialogo.GetPath(), wxFile::read);
        if (!archivo.IsOpened()) return;
        std::vector<char> datos(static_cast<size_t>(archivo.Length()));
        archivo.Read(datos.data(), datos.size());
        wxFileName ruta(dialogo.GetPath());
        if (!cliente_->enviar_archivo(ruta.GetFullName().ToStdString(), "sala", datos))
            chat_->AppendText(U8("No se pudo enviar el archivo\n"));
    }

    void AlPulsarTecla(wxKeyEvent &evento) {
        if (evento.AltDown() && evento.GetKeyCode() == '1') {
            AplicarHablar(!hablando_.load());
            return;
        }
        if (evento.AltDown() && evento.GetKeyCode() == '2') {
            AplicarHablar(false);
            return;
        }
        evento.Skip();
    }

    void AlLatir(wxTimerEvent &) {
        if (!cliente_) return;
        cliente_->atender([this](const std::string &linea) {
            if (linea.rfind("CHAT ", 0) == 0) {
                chat_->AppendText(wxString::FromUTF8(linea.substr(5)) + "\n");
            } else if (linea.rfind("PRIVADO ", 0) == 0) {
                chat_->AppendText(U8("(privado) ") + wxString::FromUTF8(linea.substr(8)) + "\n");
            } else if (linea.rfind("ARCHIVO ", 0) == 0) {
                chat_->AppendText(U8("Archivo recibido: ") +
                                  wxString::FromUTF8(linea.substr(8)) + "\n");
            } else if (linea.rfind("EXPULSADO ", 0) == 0) {
                en_sala_.store(false);
                motor_.parar_reproduccion();
                chat_->AppendText(U8("Te han sacado de la sala ") +
                                  wxString::FromUTF8(linea.substr(10)) + "\n");
            }
        });
        std::string error = motor_.ultimo_error();
        if (!error.empty() && error != error_audio_) {
            error_audio_ = error;
            chat_->AppendText(U8("Audio: ") + wxString::FromUTF8(error) + "\n");
        }
        ActualizarEstadoAudio();
    }

    std::unique_ptr<Cliente> cliente_;
    MotorAudio motor_;
    std::mutex envio_mutex_;
    std::atomic<bool> hablando_{false};
    std::atomic<bool> en_sala_{false};
    std::atomic<uint8_t> codec_sala_{static_cast<uint8_t>(PCM16E)};
    std::vector<std::wstring> micros_;
    std::vector<std::wstring> ids_altavoces_;
    std::string error_audio_;
    wxStaticText *estado_ = nullptr;
    wxButton *botonConectar_ = nullptr;
    wxButton *botonLocal_ = nullptr;
    wxTextCtrl *servidor_ = nullptr;
    wxTextCtrl *usuario_ = nullptr;
    wxTextCtrl *clave_ = nullptr;
    wxChoice *micro_ = nullptr;
    wxChoice *altavoces_ = nullptr;
    wxToggleButton *botonHablar_ = nullptr;
    wxStaticText *estado_audio_ = nullptr;
    wxButton *botonUnirse_ = nullptr;
    wxButton *botonCrear_ = nullptr;
    wxButton *botonListar_ = nullptr;
    wxListBox *salas_ = nullptr;
    wxListBox *gente_ = nullptr;
    wxTextCtrl *chat_ = nullptr;
    wxTextCtrl *escribir_ = nullptr;
    wxTimer *temporizador_ = nullptr;
};

class AplicacionSalas : public wxApp {
public:
    bool OnInit() override {
        auto *ventana = new VentanaSalas();
        ventana->Show();
        return true;
    }
};

wxIMPLEMENT_APP(AplicacionSalas);
