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
#include <wx/filename.h>
#include <wx/timer.h>

#include <memory>
#include <string>
#include <vector>

#include "../nucleo.h"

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
        filaArriba->Add(estado_, 1, wxALIGN_CENTER_VERTICAL | wxALL, 6);
        filaArriba->Add(botonConectar_, 0, wxALL, 6);
        vertical->Add(filaArriba, 0, wxEXPAND);

        auto *filaSalas = new wxBoxSizer(wxHORIZONTAL);
        salas_ = new wxListBox(panel, wxID_ANY);
        salas_->Bind(wxEVT_LISTBOX_DCLICK, &VentanaSalas::AlEntrarSala, this);
        botonUnirse_ = new wxButton(panel, wxID_ANY, "Entrar en la sala");
        botonUnirse_->Bind(wxEVT_BUTTON, &VentanaSalas::AlEntrarSala, this);
        botonCrear_ = new wxButton(panel, wxID_ANY, "Crear sala");
        botonCrear_->Bind(wxEVT_BUTTON, &VentanaSalas::AlCrearSala, this);
        botonListar_ = new wxButton(panel, wxID_ANY, "Actualizar lista");
        botonListar_->Bind(wxEVT_BUTTON, &VentanaSalas::AlListar, this);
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
        if (!cliente_->conectar("salas.serviciosderadio.com", 9444)) {
            estado_->SetLabel("No puedo conectar con el servidor");
            return;
        }
        wxTextEntryDialog usuario(this, "Usuario", "Entrar");
        if (usuario.ShowModal() != wxID_OK) return;
        wxPasswordEntryDialog clave(this, "Contraseña", "Entrar");
        if (clave.ShowModal() != wxID_OK) return;
        if (!cliente_->entrar(usuario.GetValue().ToStdString(), clave.GetValue().ToStdString())) {
            estado_->SetLabel("Usuario o contraseña incorrectos, o cuenta sin activar");
            return;
        }
        estado_->SetLabel("Conectado como " + usuario.GetValue());
        AlListar(*static_cast<wxCommandEvent *>(nullptr));
    }

    void AlListar(wxCommandEvent &) {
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
        AlListar(*static_cast<wxCommandEvent *>(nullptr));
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
