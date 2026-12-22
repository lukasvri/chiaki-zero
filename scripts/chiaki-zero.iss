; The Windows installer, Chiaki-Zero-Setup.exe. Needs Inno Setup 6.7 and the folder that scripts/package-windows-x64.sh
; makes in the repository root:
;
;   ISCC.exe scripts\chiaki-zero.iss
;
; It installs for one user and never asks for an administrator, so that the app can go on updating its own folder.
; scripts/test-installer.ps1 builds versions of it with the values below replaced (/D), and checks what they do.

; Also in gui/src/updateinstall.cpp. It differs from chiaki-ng's, so the two never replace or uninstall each other.
#ifndef AppId
  #define AppId "2AD572BF-89A3-4327-A471-14C8AD8E9C7F"
#endif
#ifndef AppName
  #define AppName "Chiaki-Zero"
#endif
#ifndef Package
  #define Package SourcePath + "..\Chiaki-Zero-Windows-x64"
#endif
#ifndef Compression
  #define Compression "lzma2/ultra64"
#endif
#ifndef DefaultDir
  #define DefaultDir "{localappdata}\Programs\Chiaki-Zero"
#endif
#ifndef StartMenuDir
  #define StartMenuDir "{userprograms}"
#endif
#ifndef DesktopDir
  #define DesktopDir "{userdesktop}"
#endif
#define Url "https://github.com/lukasvri/chiaki-zero"
#define FileVersion GetVersionNumbersString(Package + "\chiaki.exe")
#define Version Copy(FileVersion, 1, RPos(".", FileVersion) - 1)

[Setup]
AppId={{{#AppId}}
AppName={#AppName}
AppVersion={#Version}
AppPublisher=Chiaki-Zero project
AppPublisherURL={#Url}
AppSupportURL={#Url}/issues
AppUpdatesURL={#Url}/releases
VersionInfoVersion={#FileVersion}
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\chiaki.exe
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
DefaultDirName={#DefaultDir}
DisableProgramGroupPage=yes
; The app does not tell Windows how to start it again, and the last page offers it
RestartApplications=no
ShowLanguageDialog=auto
WizardStyle=modern dynamic
SetupIconFile=..\gui\chiaking.ico
OutputDir=..
OutputBaseFilename=Chiaki-Zero-Setup
Compression={#Compression}
SolidCompression=yes
LZMAUseSeparateProcess=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "armenian"; MessagesFile: "compiler:Languages\Armenian.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "bulgarian"; MessagesFile: "compiler:Languages\Bulgarian.isl"
Name: "catalan"; MessagesFile: "compiler:Languages\Catalan.isl"
Name: "corsican"; MessagesFile: "compiler:Languages\Corsican.isl"
Name: "czech"; MessagesFile: "compiler:Languages\Czech.isl"
Name: "danish"; MessagesFile: "compiler:Languages\Danish.isl"
Name: "dutch"; MessagesFile: "compiler:Languages\Dutch.isl"
Name: "finnish"; MessagesFile: "compiler:Languages\Finnish.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"
Name: "hebrew"; MessagesFile: "compiler:Languages\Hebrew.isl"
Name: "hungarian"; MessagesFile: "compiler:Languages\Hungarian.isl"
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "japanese"; MessagesFile: "compiler:Languages\Japanese.isl"
Name: "korean"; MessagesFile: "compiler:Languages\Korean.isl"
Name: "norwegian"; MessagesFile: "compiler:Languages\Norwegian.isl"
Name: "polish"; MessagesFile: "compiler:Languages\Polish.isl"
Name: "portuguese"; MessagesFile: "compiler:Languages\Portuguese.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "slovak"; MessagesFile: "compiler:Languages\Slovak.isl"
Name: "slovenian"; MessagesFile: "compiler:Languages\Slovenian.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "turkish"; MessagesFile: "compiler:Languages\Turkish.isl"
Name: "ukrainian"; MessagesFile: "compiler:Languages\Ukrainian.isl"

[Messages]
; Inno's own text says that everything goes, which is not true
ConfirmUninstall=Remove %1 from this PC?%n%nYour settings, consoles and sign-in are kept, and so are files you put in its folder yourself.

[Tasks]
; Inno Setup remembers the choice in the uninstall entry
Name: "startmenuicon"; Description: "Start menu shortcut"
Name: "desktopicon"; Description: "Desktop shortcut"

[InstallDelete]
; Taking a tick away removes the shortcut, but only one that an earlier installation made
Type: files; Name: "{#StartMenuDir}\{#AppName}.lnk"; Tasks: not startmenuicon; Check: MadeBefore('startmenuicon')
Type: files; Name: "{#DesktopDir}\{#AppName}.lnk"; Tasks: not desktopicon; Check: MadeBefore('desktopicon')

[Files]
; First, because PrepareToInstall reads it before anything is installed
Source: "{#Package}\package-files.txt"; Flags: dontcopy
Source: "{#Package}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{#StartMenuDir}\{#AppName}"; Filename: "{app}\chiaki.exe"; Tasks: startmenuicon
Name: "{#DesktopDir}\{#AppName}"; Filename: "{app}\chiaki.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\chiaki.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#AppId}}_is1';
  FileList = 'package-files.txt';

var
  FilesBefore: TArrayOfString;

// RenameFile() refuses to rename the running installer
function MoveFileEx(ExistingName, NewName: String; Flags: Cardinal): Boolean;
  external 'MoveFileExW@kernel32.dll stdcall setuponly';

function MadeBefore(Task: String): Boolean;
var
  Tasks: String;
begin
  Result := RegQueryStringValue(HKCU, UninstallKey, 'Inno Setup: Selected Tasks', Tasks) and
    (Pos(',' + Task + ',', ',' + Tasks + ',') > 0);
end;

// ---- Files of the package, also those that the app's own updater brought ----

function IsLink(Path: String): Boolean;
var
  Found: TFindRec;
begin
  Result := FindFirst(Path, Found);
  if Result then
  begin
    Result := Found.Attributes and FILE_ATTRIBUTE_REPARSE_POINT <> 0;
    FindClose(Found);
  end;
end;

// The list lies in the player's folder, so it may say anything. A line counts only if it is a plain path inside Dir:
// Windows finds nothing in it to resolve, and no folder on the way leads somewhere else.
function ListedPath(Dir, Line: String; var Path: String): Boolean;
var
  Folder: String;
begin
  StringChangeEx(Line, '/', '\', True);
  Path := Dir + '\' + Line;
  Result := (Line <> '') and (Pos(':', Line) = 0) and (ExpandFileName(Path) = Path);
  Folder := ExtractFileDir(Path);
  while Result and (Length(Folder) > Length(Dir)) do
  begin
    Result := not IsLink(Folder);
    Folder := ExtractFileDir(Folder);
  end;
end;

procedure AddLines(var Lines: TArrayOfString; FileName: String);
var
  More: TArrayOfString;
  I, Before: Integer;
begin
  if not LoadStringsFromFile(FileName, More) then
    exit;
  Before := GetArrayLength(Lines);
  SetArrayLength(Lines, Before + GetArrayLength(More));
  for I := 0 to GetArrayLength(More) - 1 do
    Lines[Before + I] := More[I];
end;

// The package's files in the app's folder. An update that stopped halfway leaves files of two versions there.
procedure ReadFileList(App: String; var Lines: TArrayOfString);
begin
  AddLines(Lines, App + '\' + FileList);
  if DirExists(App + '\previous-version.new') then
  begin
    AddLines(Lines, App + '\previous-version.new\' + FileList);
    AddLines(Lines, App + '\.update-staging\unpacked\Chiaki-Zero-Windows-x64\' + FileList);
  end;
end;

// Deletes the listed files that are not in Keep, and the folders that are empty after that
procedure DeleteListed(Dir: String; Lines: TArrayOfString; Keep: TStringList);
var
  I: Integer;
  Path, Folder: String;
begin
  for I := 0 to GetArrayLength(Lines) - 1 do
    if ListedPath(Dir, Lines[I], Path) and (Keep.IndexOf(Path) < 0) then
    begin
      if FileExists(Path) then
      begin
        Log('Deleting file: ' + Path);
        DeleteFile(Path);
      end;
      Folder := ExtractFileDir(Path);
      while Length(Folder) > Length(Dir) do
      begin
        RemoveDir(Folder);
        Folder := ExtractFileDir(Folder);
      end;
    end;
end;

// ---- Installing ----

// Versions 2.0.0 to 2.2.0 put any .exe of the latest release over their own chiaki.exe, keep the old one as
// chiaki.exe.bak-<date>-<time> and start the new one. Put things right before anything else, so that it does not matter
// how this ends: the installer gets a name of its own, the old version gets its name back, and the installer goes on
// from there. @return False if this process is done.
function UndoOldUpdater: Boolean;
var
  Exe, Folder, Backup, Setup: String;
  Found: TFindRec;
  Number, ResultCode: Integer;
begin
  Result := True;
  Exe := ExpandConstant('{srcexe}');
  Folder := ExtractFilePath(Exe);
  if FindFirst(Exe + '.bak-????????-??????', Found) then
  begin
    repeat
      if CompareText(Found.Name, Backup) > 0 then
        Backup := Found.Name;
    until not FindNext(Found);
    FindClose(Found);
  end;
  if Backup = '' then
    exit;
  // An installer from an earlier try may lie there, and may even be open still
  Number := 1;
  Setup := Folder + '{#SetupSetting("OutputBaseFilename")}.exe';
  while FileExists(Setup) and not DeleteFile(Setup) do
  begin
    Number := Number + 1;
    Setup := Folder + '{#SetupSetting("OutputBaseFilename")}-' + IntToStr(Number) + '.exe';
  end;
  if not MoveFileEx(Exe, Setup, 0) then
    exit;
  if not MoveFileEx(Folder + Backup, Exe, 0) then
  begin
    MoveFileEx(Setup, Exe, 0);
    exit;
  end;
  Log('Put back ' + Backup);
  Exec(Setup, '', '', SW_SHOWNORMAL, ewNoWait, ResultCode);
  Result := False;
end;

function InitializeSetup: Boolean;
begin
  Result := UndoOldUpdater;
end;

// Files of a running program can't be opened for writing
function InUse(Path: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := False;
  if FileExists(Path) then
    try
      Stream := TFileStream.Create(Path, $42); // read and write, others may do the same
      Stream.Free;
    except
      Result := True;
    end;
end;

// The player may have renamed chiaki.exe, but it always loads this library
function AppRunning(App: String): Boolean;
begin
  Result := InUse(App + '\chiaki.exe') or InUse(App + '\Qt6Core.dll');
end;

// Whether a copy of Chiaki-Zero is in the folder: installed, or unzipped from a release
function IsOwnFolder(App: String): Boolean;
var
  Installed: String;
begin
  Result := (RegQueryStringValue(HKCU, UninstallKey, 'InstallLocation', Installed) and
      (CompareText(RemoveBackslashUnlessRoot(Installed), App) = 0)) or
    FileExists(App + '\' + FileList) or
    (FileExists(App + '\Qt6Core.dll') and FileExists(App + '\CHANGES-FORK.md'));
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  App: String;
  Lines: TArrayOfString;
  I: Integer;
begin
  App := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  // With a wizard, Inno Setup asks the player whether it may close the app. Without one there is nobody to ask.
  if WizardSilent and AppRunning(App) then
    Result := FmtMessage(SetupMessage(msgSetupAppRunningError), ['{#AppName}'])
  else if not IsOwnFolder(App) then
  begin
    ExtractTemporaryFile(FileList);
    AddLines(Lines, ExpandConstant('{tmp}\') + FileList);
    for I := 0 to GetArrayLength(Lines) - 1 do
      if FileExists(App + '\' + Lines[I]) then
      begin
        Result := FmtMessage('The folder %1 has other files in it, and %2 would be replaced.' + #13#10#13#10 +
          'Go back and choose another folder.', [App, Lines[I]]);
        exit;
      end;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  App, Path: String;
  Lines: TArrayOfString;
  Keep: TStringList;
  I: Integer;
begin
  App := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  if CurStep = ssInstall then
    ReadFileList(App, FilesBefore)
  else if CurStep = ssPostInstall then
  begin
    // Files that this version does not have any more
    Keep := TStringList.Create;
    try
      Keep.Sorted := True;
      AddLines(Lines, App + '\' + FileList);
      for I := 0 to GetArrayLength(Lines) - 1 do
        if ListedPath(App, Lines[I], Path) then
          Keep.Add(Path);
      if Keep.Count > 0 then
        DeleteListed(App, FilesBefore, Keep);
    finally
      Keep.Free;
    end;
  end;
end;

procedure CurPageChanged(CurPageID: Integer);
var
  Old: String;
  Before: Integer;
begin
  Old := ExpandConstant('{src}');
  if (CurPageID = wpFinished) and FileExists(Old + '\chiaki.exe') and (CompareText(Old, ExpandConstant('{app}')) <> 0) then
  begin
    Before := WizardForm.FinishedLabel.Height;
    WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + #13#10 +
      'Your old copy is still in ' + Old + '. Start {#AppName} from its new place from now on. You can delete the old copy.';
    WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel);
    WizardForm.IncTopDecHeight(WizardForm.RunList, WizardForm.FinishedLabel.Height - Before);
  end;
end;

// ---- Uninstalling ----

function InitializeUninstall: Boolean;
begin
  Result := True;
  while Result and AppRunning(RemoveBackslashUnlessRoot(ExpandConstant('{app}'))) do
    Result := SuppressibleMsgBox(FmtMessage(SetupMessage(msgUninstallAppRunningError), ['{#AppName}']),
      mbError, MB_OKCANCEL, IDCANCEL) = IDOK;
end;

// Inno Setup removes what this installer installed. The rest came from the app's own updater.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  App, Dir: String;
  Lines, Previous: TArrayOfString;
  Nothing: TStringList;
  Found: TFindRec;
begin
  if CurUninstallStep <> usUninstall then
    exit;
  App := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  Nothing := TStringList.Create;
  try
    ReadFileList(App, Lines);
    if FindFirst(App + '\previous-version*', Found) then
    begin
      repeat
        // previous-version, previous-version.new and previous-version-<date>-<time>. The player may have put files there.
        if (Found.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0) and (Found.Attributes and FILE_ATTRIBUTE_REPARSE_POINT = 0) and
          ((Found.Name = 'previous-version') or (Found.Name = 'previous-version.new') or
            ((Pos('previous-version-', Found.Name) = 1) and (Length(Found.Name) = Length('previous-version-yyyymmdd-hhnnss')))) then
        begin
          Dir := App + '\' + Found.Name;
          SetArrayLength(Previous, 0);
          AddLines(Previous, Dir + '\' + FileList);
          DeleteListed(Dir, Previous, Nothing);
          DeleteListed(Dir, Lines, Nothing);
          DeleteFile(Dir + '\manifest.json');
          DelTree(Dir + '\manifest.json.??????', False, True, False);
          RemoveDir(Dir);
        end;
      until not FindNext(Found);
      FindClose(Found);
    end;
    DeleteListed(App, Lines, Nothing);
    DelTree(App + '\.update-staging', True, True, True);
    DelTree(App + '\.update-probe-*', False, True, False);
    DeleteFile(App + '\.update.lock');
  finally
    Nothing.Free;
  end;
end;
