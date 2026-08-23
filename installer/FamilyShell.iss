; Family Shell — per-user Inno Setup script (Inno Setup 6)
; Compiled by scripts\pack.ps1 (defines MyAppVersion / paths as needed)

#ifndef MyAppVersion
  #define MyAppVersion "26.8.22.1520"
#endif
#ifndef MyAppSource
  #define MyAppSource "..\dist\stage"
#endif
#ifndef MyAppOutputDir
  #define MyAppOutputDir "..\dist"
#endif

#define MyAppName "Family Shell"
#define MyAppPublisher "Family Shell"
#define MyAppExeName "FamilyShell.Watchdog.exe"
#define MyAppMainExeName "FamilyShell.App.exe"
#define MyAppURL "https://github.com/lhp2048/family-windows-launcher"

[Setup]
AppId={{A7C3E9B2-4F81-4D2A-9C6E-1B8D0F5A2E74}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
DefaultDirName={localappdata}\Programs\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir={#MyAppOutputDir}
OutputBaseFilename=FamilyShell-Setup-{#MyAppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
SetupIconFile=..\assets\FamilyShell.ico
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayIcon={app}\{#MyAppMainExeName}
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "chinesesimplified"; MessagesFile: "languages\ChineseSimplified.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#MyAppSource}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent

[Code]
function VcRedistX64Installed: Boolean;
var
  Installed: Cardinal;
begin
  Result := False;
  if RegQueryDWordValue(HKLM, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64',
      'Installed', Installed) then
    Result := (Installed = 1);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ErrCode: Integer;
begin
  if CurStep = ssPostInstall then
  begin
    if not VcRedistX64Installed then
    begin
      if MsgBox(
          '未检测到 Visual C++ 2015–2022 x64 运行库。' + #13#10 +
          '若程序无法启动，请安装该运行库。' + #13#10 + #13#10 +
          '是否打开微软官方下载页？',
          mbConfirmation, MB_YESNO) = IDYES then
      begin
        ShellExec('open',
          'https://aka.ms/vs/17/release/vc_redist.x64.exe',
          '', '', SW_SHOWNORMAL, ewNoWait, ErrCode);
      end;
    end;
  end;
end;
