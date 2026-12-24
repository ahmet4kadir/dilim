; Optional installer. Installs for the current user only and never asks for
; administrator rights. Build: iscc /DExe=build\release\Dilim.exe packaging\dilim.iss
#ifndef Exe
  #define Exe "..\build\release\Dilim.exe"
#endif
#define Version GetVersionNumbersString(Exe)

[Setup]
AppId={{6C0B7B0E-3B57-4B0C-9E0A-6D1F0D5C7A41}
AppName=Dilim
AppVersion={#Version}
AppPublisher=AhmetKadir
AppPublisherURL=https://github.com/ahmet4kadir/dilim
VersionInfoVersion={#Version}
DefaultDirName={localappdata}\Programs\Dilim
DisableProgramGroupPage=yes
DisableDirPage=auto
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
LicenseFile=..\LICENSE
SetupIconFile=..\src\app\app.ico
UninstallDisplayIcon={app}\Dilim.exe
OutputDir=..\build\installer
OutputBaseFilename=Dilim-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "tr"; MessagesFile: "compiler:Languages\Turkish.isl"

[CustomMessages]
en.RemoveData=Also remove the settings and the scan history of Dilim?
tr.RemoveData=Dilim'in ayarları ve tarama geçmişi de silinsin mi?

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[Files]
Source: "{#Exe}"; DestDir: "{app}"; DestName: "Dilim.exe"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Dilim"; Filename: "{app}\Dilim.exe"
Name: "{autodesktop}\Dilim"; Filename: "{app}\Dilim.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Dilim.exe"; Description: "{cm:LaunchProgram,Dilim}"; Flags: nowait postinstall skipifsilent

[Code]
// Settings and history stay unless the user says otherwise.
procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Data: String;
begin
  Data := ExpandConstant('{localappdata}\Dilim');
  if (Step = usPostUninstall) and DirExists(Data) and not UninstallSilent then
    if MsgBox(CustomMessage('RemoveData'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      DelTree(Data, True, True, True);
end;
