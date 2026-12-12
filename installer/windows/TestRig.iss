; ---------------------------------------------------------------------------
; TestRig - Windows installer (Inno Setup 6)
;
; Built by GitHub Actions (.github/workflows/build.yml and windows-release.yml)
; after the app, and signed there when the certificate secrets are set. By
; hand, on a PC with Inno Setup 6, after a Release build:
;
;   iscc /DAppVersion=0.1.2 installer\windows\TestRig.iss
;
; Installs TestRig.exe into Program Files\TestRig with a Start menu shortcut
; (and, if ticked, a desktop one) and an uninstaller in Apps & features.
; TestRigCli.exe is NOT installed: the Windows release is the app only.
; 64-bit Windows 10 or later only: the app is x64.
; Same layout as VocalProcessor's and WornVinyl-VSTi's installers, for an app
; instead of a plug-in.
; ---------------------------------------------------------------------------

#ifndef AppVersion
  #error Pass the version: iscc /DAppVersion=x.y.z TestRig.iss
#endif
#ifndef BuildDir
  #define BuildDir "..\..\build\TestRig_artefacts\Release"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\build\installer"
#endif

#define AppName   "TestRig"
#define AppExe    "TestRig.exe"
#define Publisher "AE Cobley"

[Setup]
; AppId identifies the product to Windows' uninstall list, so an upgrade
; replaces the old version instead of installing beside it. PERMANENT:
; never change it once an installer has shipped.
AppId={{7BEAAA43-294C-45EC-A0A8-ED968DC21DD2}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#Publisher}
AppPublisherURL=https://github.com/acobley/TestRig
AppSupportURL=https://github.com/acobley/TestRig/issues
AppCopyright=Copyright 2026 A. E. Cobley
VersionInfoVersion={#AppVersion}
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} installer
UninstallDisplayName={#AppName}
; The exe carries the app icon (JUCE builds it from Resources/TestRigIcon.svg),
; so Apps & features shows that.
UninstallDisplayIcon={app}\{#AppExe}

DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
CreateUninstallRegKey=yes
Uninstallable=yes

; Writing to Program Files needs admin rights.
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0

WizardStyle=modern
Compression=lzma2
SolidCompression=yes
OutputDir={#OutputDir}
OutputBaseFilename=TestRig-{#AppVersion}-windows-setup

; A running TestRig holds the exe open; let Setup ask to close it.
CloseApplications=yes

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; \
    GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#BuildDir}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "README-windows.txt"; DestDir: "{app}"; Flags: ignoreversion isreadme

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; \
    Flags: nowait postinstall skipifsilent
