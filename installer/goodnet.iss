; goodnet installer (Inno Setup 6). Per-user: no administrator rights are needed.
; Build it with: build.ps1 -Package (it runs ISCC on this file after a release build).
; The version comes from the VERSION file at the repo root.

#define AppName "goodnet"
#define AppPublisher "goodnet"
#define AppURL "https://github.com/deAYS/goodnet"
#define BuildDir "..\build"
#define VersionHandle FileOpen("..\VERSION")
#define AppVersion Trim(FileRead(VersionHandle))

[Setup]
AppId={{9DF4B7A6-6765-4D1A-B42E-73E8369EEAF5}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
AppUpdatesURL={#AppURL}
VersionInfoVersion={#AppVersion}.0
VersionInfoCompany={#AppPublisher}
VersionInfoProductName={#AppName}
DefaultDirName={localappdata}\Programs\{#AppName}
MinVersion=10.0
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes
CloseApplicationsFilter=goodnet.exe,wvshim.dll
RestartApplications=no
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\goodnet.exe
SetupIconFile=..\assets\goodnet.ico
WizardSmallImageFile=wizard-small.png
WizardSmallImageFileDynamicDark=wizard-small.png
OutputDir={#BuildDir}
OutputBaseFilename={#AppName}-setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
; The files say one fixed moment, not when and in which time zone they were built.
TimeStampsInUTC=yes
TouchDate=2026-01-01
TouchTime=00:00
WizardStyle=modern dynamic

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; Flags: unchecked

[Files]
Source: "{#BuildDir}\goodnet.exe"; DestDir: "{app}"; Flags: ignoreversion touch
Source: "{#BuildDir}\wvshim.dll"; DestDir: "{app}"; Flags: ignoreversion touch
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion touch
Source: "..\THIRD-PARTY-NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion touch

[Icons]
Name: "{group}\goodnet"; Filename: "{app}\goodnet.exe"
Name: "{autodesktop}\goodnet"; Filename: "{app}\goodnet.exe"; Tasks: desktopicon

; An update installed by goodnet's Restart to update passes /RELAUNCH=1, and goodnet starts again. A setup the user
; runs does not.
[Run]
Filename: "{app}\goodnet.exe"; Flags: nowait; Check: RelaunchRequested

[Code]
const
  WebView2Key = 'Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}';
  WebView2Page = 'https://developer.microsoft.com/microsoft-edge/webview2/';
  RunningMutex = 'Local\goodnet-single';

var
  RemoveData: Boolean;

// True when a WebView2 runtime is registered under Root (the same keys ci.yml checks, plus the per-user one).
function WebView2At(Root: Integer; Key: String): Boolean;
var
  Ver: String;
begin
  Result := RegQueryStringValue(Root, Key, 'pv', Ver) and (Ver <> '') and (Ver <> '0.0.0.0');
end;

function WebView2Installed(): Boolean;
begin
  Result := WebView2At(HKLM, 'SOFTWARE\WOW6432Node\' + WebView2Key) or
            WebView2At(HKLM, 'SOFTWARE\' + WebView2Key) or
            WebView2At(HKCU, 'SOFTWARE\' + WebView2Key);
end;

// Downloads Microsoft's Evergreen bootstrapper, checks its Authenticode signature, and runs it.
// Microsoft installs the runtime for all users, so Windows may ask for an administrator.
procedure InstallWebView2();
var
  Script: String;
  ScriptFile: String;
  Code: Integer;
begin
  SuppressibleMsgBox('goodnet needs the Microsoft Edge WebView2 Runtime, which this PC does not have. ' +
    'Setup will download it from Microsoft and install it now. Windows may ask you for permission.',
    mbInformation, MB_OK, IDOK);
  Script := '$ErrorActionPreference = ''Stop''' + #13#10 +
    '$setup = Join-Path $env:TEMP ''MicrosoftEdgeWebview2Setup.exe''' + #13#10 +
    'Invoke-WebRequest -Uri ''https://go.microsoft.com/fwlink/p/?LinkId=2124703'' -OutFile $setup -UseBasicParsing' + #13#10 +
    '$sig = Get-AuthenticodeSignature -FilePath $setup' + #13#10 +
    'if ($sig.Status -ne ''Valid'' -or $sig.SignerCertificate.Subject -notlike ''*O=Microsoft Corporation*'') { exit 4 }' + #13#10 +
    '$p = Start-Process -FilePath $setup -ArgumentList ''/silent'', ''/install'' -Wait -PassThru' + #13#10 +
    'exit $p.ExitCode' + #13#10;
  ScriptFile := ExpandConstant('{tmp}\goodnet-webview2.ps1');
  SaveStringToFile(ScriptFile, Script, False);
  Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
    '-NoProfile -ExecutionPolicy Bypass -File "' + ScriptFile + '"', '', SW_HIDE, ewWaitUntilTerminated, Code);
  if not WebView2Installed() then
    SuppressibleMsgBox('goodnet still needs the WebView2 Runtime. Install it from ' + WebView2Page +
      ' and then start goodnet.', mbError, MB_OK, IDOK);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and not WebView2Installed() then
    InstallWebView2();
end;

// True when goodnet started this setup for Restart to update, with /RELAUNCH=1.
function RelaunchRequested(): Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;

function GoodnetRunning(): Boolean;
begin
  Result := CheckForMutexes(RunningMutex);
end;

// goodnet must be closed before its files can be removed. The question defaults to No: in a silent
// uninstall that stops the uninstall instead of closing a browser with open tabs.
function InitializeUninstall(): Boolean;
var
  Code: Integer;
  I: Integer;
begin
  Result := True;
  if GoodnetRunning() then begin
    Result := False;
    if SuppressibleMsgBox('goodnet is open. Close it so the uninstall can finish?',
       mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES then begin
      Exec(ExpandConstant('{sys}\taskkill.exe'), '/IM goodnet.exe', '', SW_HIDE, ewWaitUntilTerminated, Code);
      for I := 1 to 50 do begin
        if not GoodnetRunning() then begin
          Result := True;
          Break;
        end;
        Sleep(200);
      end;
    end;
    if not Result then
      SuppressibleMsgBox('goodnet is still open, so the uninstall did not start. Close goodnet and run the uninstaller again.',
        mbError, MB_OK, IDOK);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Code: Integer;
begin
  if CurUninstallStep = usUninstall then begin
    // goodnet.exe removes exactly the HKCU keys it wrote for default-browser registration, then exits.
    if not (Exec(ExpandConstant('{app}\goodnet.exe'), '--unregister-default', '', SW_HIDE,
        ewWaitUntilTerminated, Code) and (Code = 0)) then
      SuppressibleMsgBox('goodnet could not remove its default-browser entries from Windows. ' +
        'They are still there; check Settings, Default apps.', mbError, MB_OK, IDOK);
    RemoveData := SuppressibleMsgBox('Also remove your goodnet data? It has your history, bookmarks, settings, sign-ins and saved passwords.',
      mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES;
  end;
  if (CurUninstallStep = usPostUninstall) and RemoveData then begin
    DelTree(ExpandConstant('{localappdata}\goodnet'), True, True, True);
    DelTree(ExpandConstant('{userappdata}\goodnet'), True, True, True);
  end;
end;
