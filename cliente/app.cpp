// app.cpp - aplicacion de Windows de Servicios de Radio Talk.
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
#include <wx/numdlg.h>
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

// Parte una linea del servidor por los espacios, como hace el nucleo.
static std::vector<std::string> Partir(const std::string &linea) {
    std::vector<std::string> partes;
    std::string actual;
    for (char c : linea) {
        if (c == ' ') {
            if (!actual.empty()) {
                partes.push_back(actual);
                actual.clear();
            }
        } else {
            actual.push_back(c);
        }
    }
    if (!actual.empty()) partes.push_back(actual);
    return partes;
}

// Enlace de invitacion de la sala: se lo pide al servidor, que es quien lo firma.
class DialogoEnlace : public wxDialog {
public:
    DialogoEnlace(wxWindow *padre, Cliente *cliente, const std::string &sala)
        : wxDialog(padre, wxID_ANY, U8("Enlace de invitación"), wxDefaultPosition,
                   wxSize(720, 460)),
          cliente_(cliente), sala_(sala) {
        auto *vertical = new wxBoxSizer(wxVERTICAL);

        auto *filaRol = new wxBoxSizer(wxHORIZONTAL);
        filaRol->Add(new wxStaticText(this, wxID_ANY, U8("Quién entra")), 0,
                     wxALIGN_CENTER_VERTICAL | wxALL, 6);
        rol_ = new wxChoice(this, wxID_ANY);
        rol_->Append(U8("invitado: entra, habla y escucha"));
        rol_->Append(U8("oyente: solo escucha"));
        rol_->Append(U8("moderador: manda en la sala"));
        rol_->SetSelection(0);
        filaRol->Add(rol_, 1, wxEXPAND | wxALL, 6);
        vertical->Add(filaRol, 0, wxEXPAND);

        auto *filaCaduca = new wxBoxSizer(wxHORIZONTAL);
        filaCaduca->Add(new wxStaticText(this, wxID_ANY, U8("Caduca")), 0,
                        wxALIGN_CENTER_VERTICAL | wxALL, 6);
        caduca_ = new wxChoice(this, wxID_ANY);
        caduca_->Append(U8("en 1 hora"));
        caduca_->Append(U8("en 24 horas"));
        caduca_->Append(U8("en 7 días"));
        caduca_->Append(U8("sin caducidad"));
        caduca_->SetSelection(1);
        filaCaduca->Add(caduca_, 1, wxEXPAND | wxALL, 6);
        vertical->Add(filaCaduca, 0, wxEXPAND);

        auto *generar = new wxButton(this, wxID_ANY, U8("Generar enlace"));
        generar->Bind(wxEVT_BUTTON, &DialogoEnlace::AlGenerar, this);
        vertical->Add(generar, 0, wxALL, 6);

        resultado_ = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxSize(-1, 150),
                                    wxTE_MULTILINE);
        vertical->Add(resultado_, 1, wxEXPAND | wxALL, 6);

        auto *cerrar = new wxButton(this, wxID_CLOSE, U8("Cerrar"));
        cerrar->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { EndModal(wxID_CLOSE); });
        vertical->Add(cerrar, 0, wxALIGN_RIGHT | wxALL, 6);
        SetSizer(vertical);
    }

private:
    void AlGenerar(wxCommandEvent &) {
        static const char *roles[] = {"invitado", "oyente", "moderador"};
        static const char *caducas[] = {"1h", "24h", "7d", "0"};
        int r = rol_->GetSelection();
        if (r < 0 || r > 2) r = 0;
        int c = caduca_->GetSelection();
        if (c < 0 || c > 3) c = 1;
        std::string web, aplicacion;
        if (!cliente_->enlace(sala_, roles[r], caducas[c], web, aplicacion)) {
            resultado_->SetValue(U8("No se pudo generar el enlace. Respuesta del servidor: ") +
                                 wxString::FromUTF8(cliente_->ultima_respuesta()));
            resultado_->SetFocus();
            return;
        }
        wxString texto = U8("Enlace para la web:\n") + wxString::FromUTF8(web) +
                         U8("\n\nEnlace para la aplicación:\n") +
                         wxString::FromUTF8(aplicacion);
        resultado_->SetValue(texto);
        resultado_->SetFocus();
        resultado_->SelectAll();
    }

    Cliente *cliente_;
    std::string sala_;
    wxChoice *rol_ = nullptr;
    wxChoice *caduca_ = nullptr;
    wxTextCtrl *resultado_ = nullptr;
};

// Cuentas: solo las crea y las toca el administrador.
class DialogoCuentas : public wxDialog {
public:
    DialogoCuentas(wxWindow *padre, Cliente *cliente)
        : wxDialog(padre, wxID_ANY, U8("Cuentas"), wxDefaultPosition, wxSize(880, 560)),
          cliente_(cliente) {
        auto *vertical = new wxBoxSizer(wxVERTICAL);
        lista_ = new wxListBox(this, wxID_ANY);
        vertical->Add(lista_, 1, wxEXPAND | wxALL, 8);

        auto *fila = new wxBoxSizer(wxHORIZONTAL);
        auto anadir = [this, fila](const char *texto,
                                   void (DialogoCuentas::*manejador)(wxCommandEvent &)) {
            auto *b = new wxButton(this, wxID_ANY, U8(texto));
            b->Bind(wxEVT_BUTTON, manejador, this);
            fila->Add(b, 0, wxALL, 4);
        };
        anadir("Nueva cuenta", &DialogoCuentas::AlNueva);
        anadir("Activar", &DialogoCuentas::AlActivar);
        anadir("Dejar pendiente", &DialogoCuentas::AlPendiente);
        anadir("Permitir crear salas", &DialogoCuentas::AlPermitir);
        anadir("Quitar permiso", &DialogoCuentas::AlQuitarPermiso);
        anadir("Cambiar cuota", &DialogoCuentas::AlCuota);
        anadir("Dar de baja", &DialogoCuentas::AlBaja);
        vertical->Add(fila, 0, wxEXPAND);

        estado_ = new wxStaticText(this, wxID_ANY, "");
        vertical->Add(estado_, 0, wxALL, 6);

        auto *cerrar = new wxButton(this, wxID_CLOSE, U8("Cerrar"));
        cerrar->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { EndModal(wxID_CLOSE); });
        vertical->Add(cerrar, 0, wxALIGN_RIGHT | wxALL, 6);
        SetSizer(vertical);
        Cargar();
    }

private:
    void Cargar() {
        lista_->Clear();
        cuentas_ = cliente_->cuentas();
        for (auto &l : cuentas_) lista_->Append(wxString::FromUTF8(l));
        estado_->SetLabel(wxString::Format("%lu", static_cast<unsigned long>(cuentas_.size())) +
                          U8(" cuentas"));
    }

    std::string Elegido() {
        int i = lista_->GetSelection();
        if (i == wxNOT_FOUND) {
            estado_->SetLabel(U8("Elige primero una cuenta en la lista"));
            return std::string();
        }
        auto partes = Partir(cuentas_[static_cast<size_t>(i)]);
        if (partes.size() < 2) return std::string();
        return partes[1];
    }

    void AlNueva(wxCommandEvent &) {
        wxTextEntryDialog usuario(this, U8("Nombre de la cuenta nueva"), U8("Nueva cuenta"));
        if (usuario.ShowModal() != wxID_OK || usuario.GetValue().IsEmpty()) return;
        wxPasswordEntryDialog clave(this, U8("Contraseña de la cuenta nueva"), U8("Nueva cuenta"));
        if (clave.ShowModal() != wxID_OK) return;
        wxArrayString roles;
        roles.Add(U8("usuario"));
        roles.Add(U8("administrador"));
        wxSingleChoiceDialog rol(this, U8("Qué puede hacer esta cuenta"), U8("Nueva cuenta"), roles);
        rol.SetSelection(0);
        if (rol.ShowModal() != wxID_OK) return;
        std::string enlace;
        if (!cliente_->alta(usuario.GetValue().ToStdString(), clave.GetValue().ToStdString(),
                            rol.GetSelection() == 1, enlace)) {
            estado_->SetLabel(U8("No se pudo crear: ") +
                              wxString::FromUTF8(cliente_->ultima_respuesta()));
            return;
        }
        Cargar();
        wxTextEntryDialog aviso(this,
                                U8("Cuenta creada y pendiente. Este es su enlace de "
                                   "activación; cópialo con Ctrl+C para mandarlo:"),
                                U8("Cuenta creada"), wxString::FromUTF8(enlace));
        aviso.ShowModal();
        estado_->SetLabel(U8("Cuenta creada. Queda pendiente hasta que la actives."));
    }

    void AlActivar(wxCommandEvent &) {
        std::string u = Elegido();
        if (u.empty()) return;
        if (!cliente_->estado(u, true))
            estado_->SetLabel(U8("No se pudo activar: ") +
                              wxString::FromUTF8(cliente_->ultima_respuesta()));
        Cargar();
    }

    void AlPendiente(wxCommandEvent &) {
        std::string u = Elegido();
        if (u.empty()) return;
        if (!cliente_->estado(u, false))
            estado_->SetLabel(U8("No se pudo cambiar: ") +
                              wxString::FromUTF8(cliente_->ultima_respuesta()));
        Cargar();
    }

    void AlPermitir(wxCommandEvent &) {
        std::string u = Elegido();
        if (u.empty()) return;
        if (!cliente_->permiso(u, true))
            estado_->SetLabel(U8("No se pudo dar el permiso: ") +
                              wxString::FromUTF8(cliente_->ultima_respuesta()));
        Cargar();
    }

    void AlQuitarPermiso(wxCommandEvent &) {
        std::string u = Elegido();
        if (u.empty()) return;
        if (!cliente_->permiso(u, false))
            estado_->SetLabel(U8("No se pudo quitar el permiso: ") +
                              wxString::FromUTF8(cliente_->ultima_respuesta()));
        Cargar();
    }

    void AlCuota(wxCommandEvent &) {
        std::string u = Elegido();
        if (u.empty()) return;
        long megas = wxGetNumberFromUser(U8("Cuota de archivos en megas para ") +
                                             wxString::FromUTF8(u),
                                         U8("Megas"), U8("Cuota"), 20, 0, 1000000, this);
        if (megas < 0) return;
        if (!cliente_->cuota(u, static_cast<int>(megas)))
            estado_->SetLabel(U8("No se pudo cambiar la cuota: ") +
                              wxString::FromUTF8(cliente_->ultima_respuesta()));
        Cargar();
    }

    void AlBaja(wxCommandEvent &) {
        std::string u = Elegido();
        if (u.empty()) return;
        if (wxMessageBox(U8("¿Dar de baja la cuenta ") + wxString::FromUTF8(u) + U8("?"),
                         U8("Dar de baja"), wxYES_NO | wxICON_QUESTION, this) != wxYES)
            return;
        if (!cliente_->baja(u))
            estado_->SetLabel(U8("No se pudo dar de baja: ") +
                              wxString::FromUTF8(cliente_->ultima_respuesta()));
        Cargar();
    }

    Cliente *cliente_;
    std::vector<std::string> cuentas_;
    wxListBox *lista_ = nullptr;
    wxStaticText *estado_ = nullptr;
};

class VentanaSalas : public wxFrame {
public:
    VentanaSalas() : wxFrame(nullptr, wxID_ANY, "Servicios de Radio Talk", wxDefaultPosition,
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
        botonEnlace_ = new wxButton(panel, wxID_ANY, U8("Enlace de invitación"));
        botonEnlace_->Bind(wxEVT_BUTTON, &VentanaSalas::AlEnlace, this);
        botonEnlace_->Disable();
        botonCuentas_ = new wxButton(panel, wxID_ANY, U8("Cuentas"));
        botonCuentas_->Bind(wxEVT_BUTTON, &VentanaSalas::AlCuentas, this);
        botonCuentas_->Disable();
        columnaBotones->Add(botonEnlace_, 0, wxEXPAND | wxALL, 4);
        columnaBotones->Add(botonCuentas_, 0, wxEXPAND | wxALL, 4);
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
        estado_->SetLabel(U8("Conectado como ") + usuario +
                          (cliente_->administrador() ? U8(", administrador") : wxString()));
        botonCuentas_->Enable(cliente_->administrador());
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
        wxString rutaServidor = exe.GetPathWithSep() + "ServiciosDeRadioTalk-servidor.exe";
        if (!wxFileName::FileExists(rutaServidor)) {
            wxMessageBox(U8("No encuentro ServiciosDeRadioTalk-servidor.exe junto a la aplicación."),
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

    // Los datos siguen en %APPDATA%\Salas a proposito: si la carpeta cambiara
    // con el nombre nuevo, las instalaciones que ya existen perderian sus
    // cuentas, sus salas y la clave del administrador.
    wxString CarpetaDatos() {
        return wxFileName(wxStandardPaths::Get().GetUserConfigDir(), "Salas").GetFullPath();
    }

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
        sala_actual_ = nombre.ToStdString();
        botonEnlace_->Enable(true);
        estado_->SetLabel(U8("En la sala ") + nombre);
        IniciarReproduccion();
        ActualizarEstadoAudio();
    }

    void AlEnlace(wxCommandEvent &) {
        if (!cliente_ || !en_sala_.load()) return;
        DialogoEnlace dialogo(this, cliente_.get(), sala_actual_);
        dialogo.ShowModal();
    }

    void AlCuentas(wxCommandEvent &) {
        if (!cliente_) return;
        DialogoCuentas dialogo(this, cliente_.get());
        dialogo.ShowModal();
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
                botonEnlace_->Disable();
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
    wxButton *botonEnlace_ = nullptr;
    wxButton *botonCuentas_ = nullptr;
    std::string sala_actual_;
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
