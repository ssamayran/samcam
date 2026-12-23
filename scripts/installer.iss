[Setup]
AppName=SAMCAM Studio
AppVersion=1.0.0
AppPublisher=SAMCAM Studio
DefaultDirName={autopf}\SAMCAM
DefaultGroupName=SAMCAM Studio
OutputDir=c:\Users\samay\OneDrive\Desktop\samcam\dist
OutputBaseFilename=SAMCAM-Setup
Compression=lzma2/fast
SolidCompression=yes
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
SetupIconFile=c:\Users\samay\OneDrive\Desktop\samcam\desktop\src-tauri\icons\icon.ico
UninstallDisplayIcon={app}\SAMCAM.exe

[Tasks]
Name: "desktopicon"; Description: "Create a Desktop shortcut"; GroupDescription: "Shortcuts:"
Name: "startup"; Description: "Start SAMCAM Studio automatically with Windows (minimized to tray)"; GroupDescription: "Startup:"; Flags: unchecked
Name: "vcamreg"; Description: "Register SAMCAM Virtual Camera for OBS Studio"; GroupDescription: "Drivers:"; Flags: checkedonce

[Files]
Source: "c:\Users\samay\OneDrive\Desktop\samcam\dist\SAMCAM\*"; DestDir: "{app}"; Excludes: "*.old.*"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\SAMCAM Studio"; Filename: "{app}\SAMCAM.exe"
Name: "{group}\Register Virtual Camera"; Filename: "{app}\drivers\register-vcam.bat"
Name: "{group}\Uninstall SAMCAM Studio"; Filename: "{uninstallexe}"
Name: "{autodesktop}\SAMCAM Studio"; Filename: "{app}\SAMCAM.exe"; Tasks: desktopicon
Name: "{userstartup}\SAMCAM Studio"; Filename: "{app}\SAMCAM.exe"; Parameters: "--minimized"; Tasks: startup

[Run]
Filename: "regsvr32.exe"; Parameters: "/s /n /i:user ""{app}\drivers\samcam-vcam64.dll"""; Tasks: vcamreg; Flags: runhidden
Filename: "{app}\SAMCAM.exe"; Description: "Launch SAMCAM Studio"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "regsvr32.exe"; Parameters: "/u /s /n /i:user ""{app}\drivers\samcam-vcam64.dll"""; Flags: runhidden
