; Instalador de Servicios de Radio Talk para Inno Setup 6.
; Instala encima de la version anterior, nunca en paralelo, y deja el
; actualizador apuntando al canal dev o stable del hosting.
;
; La aplicacion es SOLO CLIENTE: el servidor va aparte, en su paquete para VPS
; (servidor-vps). Hasta la 0.3.0 el instalador llevaba tambien el servidor y la
; aplicacion lo arrancaba en el mismo PC; eso ya no existe.
;
; La version anterior se llamaba "Salas" y vivia en su propia carpeta: antes de
; instalar se quita, para que nadie acabe con dos programas iguales.
; Los datos del servidor que llevaba la 0.3.0 en %APPDATA%\Salas no se tocan:
; se quedan ahi por si hicieran falta, aunque la aplicacion ya no los usa.
; El canal de actualizacion sigue siendo software/updates/salas del hosting por
; el mismo motivo: las versiones ya instaladas consultan esa ruta.

#define MiApp "Servicios de Radio Talk"
#define MiVersion "0.4.1"
#define MiExe "ServiciosDeRadioTalk.exe"
#define MiCarpetaVieja "Salas"
#define MiExeViejo "Salas.exe"

[Setup]
; Identidad fija para siempre: asi las versiones futuras se instalan encima y no
; en paralelo, aunque cambie el nombre visible.
AppId={{7C1B9E52-3A4D-4F0B-9E77-5C1A2B3D4E6F}
AppName={#MiApp}
AppVersion={#MiVersion}
AppPublisher=Servicios de Radio
DefaultDirName={autopf}\Servicios de Radio\{#MiApp}
DefaultGroupName=Servicios de Radio
DisableProgramGroupPage=yes
OutputBaseFilename=ServiciosDeRadioTalk-{#MiVersion}
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
UninstallDisplayIcon={app}\{#MiExe}
; Sin preguntas que estorben: instala y arranca.
CloseApplications=yes
RestartApplications=no

[InstallDelete]
; Accesos directos de la version anterior, que se llamaba Salas.
Type: files; Name: "{group}\Salas.lnk"
Type: files; Name: "{autodesktop}\Salas.lnk"
; El servidor que llevaba dentro la aplicacion hasta la 0.3.0. Ahora va aparte.
Type: files; Name: "{app}\ServiciosDeRadioTalk-servidor.exe"
Type: files; Name: "{app}\Salas-servidor.exe"

[Files]
Source: "..\build\Release\{#MiExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\Release\*.dll"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{group}\{#MiApp}"; Filename: "{app}\{#MiExe}"
Name: "{autodesktop}\{#MiApp}"; Filename: "{app}\{#MiExe}"

[Run]
Filename: "{app}\{#MiExe}"; Description: "Abrir {#MiApp}"; Flags: nowait postinstall skipifsilent

[Registry]
; La clave se queda como estaba (Software\ServiciosDeRadio\Salas): el
; actualizador de las versiones anteriores lee el canal de ahi.
Root: HKCU; Subkey: "Software\ServiciosDeRadio\Salas"; ValueType: string; \
    ValueName: "Canal"; ValueData: "{code:GetCanal}"; Flags: uninsdeletevalue
Root: HKCU; Subkey: "Software\ServiciosDeRadio\Salas"; ValueType: string; \
    ValueName: "Version"; ValueData: "{#MiVersion}"; Flags: uninsdeletevalue

[Code]
function GetCanal(Param: String): String;
begin
  Result := ExpandConstant('{param:CANAL|dev}');
end;

// Quita la carpeta de la version anterior, solo si dentro esta su ejecutable.
procedure QuitarCarpetaAnterior();
var
  Ruta: String;
begin
  Ruta := ExpandConstant('{autopf}\Servicios de Radio\{#MiCarpetaVieja}');
  if FileExists(Ruta + '\{#MiExeViejo}') then
    DelTree(Ruta, True, True, True);
end;

// Quita de "Aplicaciones instaladas" la entrada de la version anterior.
procedure QuitarEntradaAnterior();
var
  Nombres: TArrayOfString;
  i: Integer;
  Nombre: String;
  Clave: String;
begin
  if RegGetSubkeyNames(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Uninstall', Nombres) then
    for i := 0 to GetArrayLength(Nombres) - 1 do
    begin
      Clave := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\' + Nombres[i];
      if RegQueryStringValue(HKCU, Clave, 'DisplayName', Nombre) then
        if Nombre = '{#MiCarpetaVieja}' then
          RegDeleteKeyIncludingSubkeys(HKCU, Clave);
    end;
  if RegGetSubkeyNames(HKLM, 'Software\Microsoft\Windows\CurrentVersion\Uninstall', Nombres) then
    for i := 0 to GetArrayLength(Nombres) - 1 do
    begin
      Clave := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\' + Nombres[i];
      if RegQueryStringValue(HKLM, Clave, 'DisplayName', Nombre) then
        if Nombre = '{#MiCarpetaVieja}' then
          RegDeleteKeyIncludingSubkeys(HKLM, Clave);
    end;
end;

function InitializeSetup(): Boolean;
begin
  QuitarEntradaAnterior();
  Result := True;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
    QuitarCarpetaAnterior();
end;
