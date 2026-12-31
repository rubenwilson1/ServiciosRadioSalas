; Instalador de Salas (Servicios de Radio) para Inno Setup 6.
; Instala encima de la version anterior, nunca en paralelo, y deja el
; actualizador apuntando al canal dev o stable del hosting.

#define MiApp "Salas"
#define MiVersion "0.1.1"
#define MiExe "Salas.exe"

[Setup]
AppName={#MiApp}
AppVersion={#MiVersion}
AppPublisher=Servicios de Radio
DefaultDirName={autopf}\Servicios de Radio\{#MiApp}
DefaultGroupName=Servicios de Radio
DisableProgramGroupPage=yes
OutputBaseFilename=Salas-{#MiVersion}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
UninstallDisplayIcon={app}\{#MiExe}
; Sin preguntas que estorben: instala y arranca.
CloseApplications=yes
RestartApplications=no

[Files]
Source: "..\build\Release\{#MiExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\Release\Salas-servidor.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\Release\*.dll"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{group}\{#MiApp}"; Filename: "{app}\{#MiExe}"
Name: "{autodesktop}\{#MiApp}"; Filename: "{app}\{#MiExe}"

[Run]
Filename: "{app}\{#MiExe}"; Description: "Abrir {#MiApp}"; Flags: nowait postinstall skipifsilent

[Registry]
; Canal de actualizacion: dev o stable. El actualizador lee esto.
Root: HKCU; Subkey: "Software\ServiciosDeRadio\Salas"; ValueType: string; \
    ValueName: "Canal"; ValueData: "{code:GetCanal}"; Flags: uninsdeletevalue
Root: HKCU; Subkey: "Software\ServiciosDeRadio\Salas"; ValueType: string; \
    ValueName: "Version"; ValueData: "{#MiVersion}"; Flags: uninsdeletevalue

[Code]
function GetCanal(Param: String): String;
begin
  Result := ExpandConstant('{param:CANAL|dev}');
end;
