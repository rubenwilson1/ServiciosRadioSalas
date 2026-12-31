// app.cpp - aplicacion de Windows de Salas (Servicios de Radio).
//
// Interfaz con wxWidgets, accesible con NVDA, sobre el nucleo de cliente/nucleo.h.
// Compila en Windows (MSVC) con wxWidgets; la compilacion corre en CircleCI,
// como el resto de las aplicaciones.
//
// Lo que hace hoy: entrar con cuenta, listar salas, crear sala publica, unirse,
// ver los participantes y su nivel, chat de sala, enviar archivo y ajustes de
// dispositivo de audio (los pone la capa de audio de Windows, pendiente).

#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/textdlg.h>
#include <wx/filedlg.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/timer.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

#include <fstream>
#include <memory>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif
#include <vector>

#include "nucleo.h"

using namespace salas;

class VentanaSalas : public wxFrame {
public:
    VentanaSalas() : wxFrame(nullptr, wxID_ANY, "Salas - Servicios de Radio", wxDefaultPosition,
                              wxSize(900, 600)) {
        auto *panel = new wxPanel(this);
        auto *vertical = new wxBoxSizer(wxVERTICAL);

        auto *filaArriba = new wxBoxSizer(wxHORIZONTAL);
        estado_ = new wxStaticText(panel, wxID_ANY, "Sin conectar");
        botonConectar_ = new wxButton(panel, wxID_ANY, "Conectar");
        botonConectar_->Bind(wxEVT_BUTTON, &VentanaSalas::AlConectar, this);
        botonLocal_ = new wxButton(panel, wxID_ANY, "Servidor en este PC");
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
        filaDatos->Add(new wxStaticText(panel, wxID_ANY, "Servidor"), 0,
                       wxALIGN_CENTER_VERTICAL | wxALL, 4);
        filaDatos->Add(servidor_, 2, wxEXPAND | wxALL, 4);
        filaDatos->Add(new wxStaticText(panel, wxID_ANY, "Usuario"), 0,
                       wxALIGN_CENTER_VERTICAL | wxALL, 4);
        filaDatos->Add(usuario_, 1, wxEXPAND | wxALL, 4);
        filaDatos->Add(new wxStaticText(panel, wxID_ANY, "Contraseña"), 0,
                       wxALIGN_CENTER_VERTICAL | wxALL, 4);
        filaDatos->Add(clave_, 1, wxEXPAND | wxALL, 4);
        vertical->Add(filaDatos, 0, wxEXPAND);

        auto *filaSalas = new wxBoxSizer(wxHORIZONTAL);
        salas_ = new wxListBox(panel, wxID_ANY);
        salas_->Bind(wxEVT_LISTBOX_DCLICK, &VentanaSalas::AlEntrarSala, this);
        botonUnirse_ = new wxButton(panel, wxID_ANY, "Entrar en la sala");
        botonUnirse_->Bind(wxEVT_BUTTON, &VentanaSalas::AlEntrarSala, this);
        botonCrear_ = new wxButton(panel, wxID_ANY, "Crear sala");
        botonCrear_->Bind(wxEVT_BUTTON, &VentanaSalas::AlCrearSala, this);
        botonListar_ = new wxButton(panel, wxID_ANY, "Actualizar lista");
        botonListar_->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { AlListar(); });
        auto *columnaBotones = new wxBoxSizer(wxVERTICAL);
        columnaBotones->Add(botonUnirse_, 0, wxEXPAND | wxALL, 4);
        columnaBotones->Add(botonCrear_, 0, wxEXPAND | wxALL, 4);
        columnaBotones->Add(botonListar_, 0, wxEXPAND | wxALL, 4);
        filaSalas->Add(salas_, 2, wxEXPAND | wxALL, 6);
        filaSalas->Add(columnaBotones, 0, wxEXPAND);
        vertical->Add(filaSalas, 1, wxEXPAND);

        auto *etiquetaGente = new wxStaticText(panel, wxID_ANY, "En la sala");
        vertical->Add(etiquetaGente, 0, wxLEFT | wxTOP, 6);
        gente_ = new wxListBox(panel, wxID_ANY);
        vertical->Add(gente_, 1, wxEXPAND | wxALL, 6);

        auto *etiquetaChat = new wxStaticText(panel, wxID_ANY, "Chat de la sala");
        vertical->Add(etiquetaChat, 0, wxLEFT | wxTOP, 6);
        chat_ = new wxTextCtrl(panel, wxID_ANY, "", wxDefaultPosition, wxSize(-1, 140),
                               wxTE_MULTILINE | wxTE_READONLY);
        vertical->Add(chat_, 1, wxEXPAND | wxALL, 6);
        auto *filaChat = new wxBoxSizer(wxHORIZONTAL);
        escribir_ = new wxTextCtrl(panel, wxID_ANY, "");
        escribir_->Bind(wxEVT_TEXT_ENTER, &VentanaSalas::AlEnviarChat, this);
        auto *botonEnviar = new wxButton(panel, wxID_ANY, "Enviar");
        botonEnviar->Bind(wxEVT_BUTTON, &VentanaSalas::AlEnviarChat, this);
        auto *botonArchivo = new wxButton(panel, wxID_ANY, "Enviar archivo");
        botonArchivo->Bind(wxEVT_BUTTON, &VentanaSalas::AlEnviarArchivo, this);
        filaChat->Add(escribir_, 1, wxEXPAND | wxALL, 4);
        filaChat->Add(botonEnviar, 0, wxALL, 4);
        filaChat->Add(botonArchivo, 0, wxALL, 4);
        vertical->Add(filaChat, 0, wxEXPAND);

        panel->SetSizer(vertical);

        // Alt+1: pulsar para hablar (mantener), Alt+2: soltar.
        Bind(wxEVT_CHAR_HOOK, &VentanaSalas::AlPulsarTecla, this);

        temporizador_ = new wxTimer(this);
        Bind(wxEVT_TIMER, &VentanaSalas::AlLatir, this);
        temporizador_->Start(20);
    }

private:
    void AlConectar(wxCommandEvent &) {
        if (!cliente_) cliente_ = std::make_unique<Cliente>();
        std::string host = servidor_->GetValue().ToStdString();
        if (host.empty()) host = "127.0.0.1";
        if (!cliente_->conectar(host, 9444)) {
            estado_->SetLabel("No puedo conectar con el servidor " + wxString::FromUTF8(host));
            return;
        }
        wxString usuario = usuario_->GetValue();
        if (usuario.empty()) {
            wxTextEntryDialog dialogo(this, "Usuario", "Entrar");
            if (dialogo.ShowModal() != wxID_OK) return;
            usuario = dialogo.GetValue();
            usuario_->SetValue(usuario);
        }
        wxString clave = clave_->GetValue();
        if (clave.empty()) {
            wxPasswordEntryDialog dialogo(this, "Contraseña", "Entrar");
            if (dialogo.ShowModal() != wxID_OK) return;
            clave = dialogo.GetValue();
            clave_->SetValue(clave);
        }
        if (!cliente_->entrar(usuario.ToStdString(), clave.ToStdString())) {
            estado_->SetLabel("Usuario o contraseña incorrectos, o cuenta sin activar");
            return;
        }
        estado_->SetLabel("Conectado como " + usuario);
        AlListar();
    }

    // Arranca el servidor en este mismo PC, sin ventana ni configuracion.
    void AlServidorLocal(wxCommandEvent &) {
        wxString carpeta = CarpetaDatos();
        if (!wxFileName::DirExists(carpeta)) wxFileName::Mkdir(carpeta, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        wxFileName exe(wxStandardPaths::Get().GetExecutablePath());
        wxString rutaServidor = exe.GetPathWithSep() + "Salas-servidor.exe";
        if (!wxFileName::FileExists(rutaServidor)) {
            wxMessageBox("No encuentro Salas-servidor.exe junto a la aplicacion.",
                         "Servidor en este PC", wxOK | wxICON_ERROR, this);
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
            wxMessageBox("No pude arrancar el servidor.", "Servidor en este PC",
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
        estado_->SetLabel("Servidor en este PC en marcha");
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
        wxMessageBox("Cuenta de administrador de este PC.\n\nUsuario: " +
                         wxString::FromUTF8(usuario) + "\nContrasena: " +
                         wxString::FromUTF8(clave) +
                         "\n\nYa esta escrita en los campos de arriba. Pulsa Conectar.",
                     "Servidor en este PC", wxOK | wxICON_INFORMATION, this);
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
            chat_->AppendText("No se puede entrar en " + nombre + "\n");
            return;
        }
        estado_->SetLabel("En la sala " + nombre);
    }

    void AlCrearSala(wxCommandEvent &) {
        if (!cliente_) return;
        wxTextEntryDialog dialogo(this, "Nombre de la sala (minúsculas y guiones)", "Crear sala");
        if (dialogo.ShowModal() != wxID_OK) return;
        if (!cliente_->crear(dialogo.GetValue().ToStdString(), true)) {
            chat_->AppendText("No se pudo crear la sala\n");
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
        wxFileDialog dialogo(this, "Archivo para la sala", "", "",
                             "Todos los archivos (*.*)|*.*", wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (dialogo.ShowModal() != wxID_OK) return;
        wxFile archivo(dialogo.GetPath(), wxFile::read);
        if (!archivo.IsOpened()) return;
        std::vector<char> datos(static_cast<size_t>(archivo.Length()));
        archivo.Read(datos.data(), datos.size());
        wxFileName ruta(dialogo.GetPath());
        if (!cliente_->enviar_archivo(ruta.GetFullName().ToStdString(), "sala", datos))
            chat_->AppendText("No se pudo enviar el archivo\n");
    }

    void AlPulsarTecla(wxKeyEvent &evento) {
        if (evento.AltDown() && evento.GetKeyCode() == '1') {
            hablando_ = true;
            return;
        }
        if (evento.AltDown() && evento.GetKeyCode() == '2') {
            hablando_ = false;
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
                chat_->AppendText("(privado) " + wxString::FromUTF8(linea.substr(8)) + "\n");
            } else if (linea.rfind("ARCHIVO ", 0) == 0) {
                chat_->AppendText("Archivo recibido: " + wxString::FromUTF8(linea.substr(8)) + "\n");
            }
        });
        // El audio del microfono lo alimenta la capa de Windows (pendiente);
        // aqui solo se manda cuando esta pulsado Alt+1.
        if (hablando_ && audio_lleno_) cliente_->enviar_audio(micro_.data(), micro_.size());
    }

    std::unique_ptr<Cliente> cliente_;
    wxStaticText *estado_ = nullptr;
    wxButton *botonConectar_ = nullptr;
    wxButton *botonLocal_ = nullptr;
    wxTextCtrl *servidor_ = nullptr;
    wxTextCtrl *usuario_ = nullptr;
    wxTextCtrl *clave_ = nullptr;
    wxButton *botonUnirse_ = nullptr;
    wxButton *botonCrear_ = nullptr;
    wxButton *botonListar_ = nullptr;
    wxListBox *salas_ = nullptr;
    wxListBox *gente_ = nullptr;
    wxTextCtrl *chat_ = nullptr;
    wxTextCtrl *escribir_ = nullptr;
    wxTimer *temporizador_ = nullptr;
    bool hablando_ = false;
    bool audio_lleno_ = false;
    std::vector<int16_t> micro_;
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
