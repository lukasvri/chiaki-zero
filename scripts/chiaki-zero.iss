; The Windows installer, Chiaki-Zero-Setup.exe. Needs Inno Setup 6.7.1 and the folder that scripts/package-windows-x64.sh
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
; Inno Setup does not put replaced files back, so stopping halfway would leave files of two versions
AllowCancelDuringInstall=no
; It protects installers that run as administrator. This one never does, and the player may have moved the folder to another
; drive with a junction.
RedirectionGuard=no
; The question would come before InitializeSetup, which has to run also when the player cancels. Without it the installer is
; in English if Windows has a language that is not below.
ShowLanguageDialog=no
WizardStyle=modern dynamic
SetupIconFile=..\gui\chiaking.ico
OutputDir=..
OutputBaseFilename=Chiaki-Zero-Setup
Compression={#Compression}
SolidCompression=yes
LZMAUseSeparateProcess=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "arabic"; MessagesFile: "compiler:Languages\Arabic.isl"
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
Name: "swedish"; MessagesFile: "compiler:Languages\Swedish.isl"
Name: "tamil"; MessagesFile: "compiler:Languages\Tamil.isl"
Name: "thai"; MessagesFile: "compiler:Languages\Thai.isl"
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

[Dirs]
; Or it would stay, empty, if an installation that was stopped had made it
Name: "{app}"; Flags: uninsalwaysuninstall

[Files]
; First, because PrepareToInstall reads it before anything is installed
Source: "{#Package}\package-files.txt"; Flags: dontcopy
Source: "{#Package}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs overwritereadonly uninsremovereadonly; BeforeInstall: BeforeFile

[Icons]
Name: "{#StartMenuDir}\{#AppName}"; Filename: "{app}\chiaki.exe"; Tasks: startmenuicon
Name: "{#DesktopDir}\{#AppName}"; Filename: "{app}\chiaki.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\chiaki.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#AppId}}_is1';
  FileList = 'package-files.txt';
  // Names every file that may be the package's while the installer replaces them. It stays only if the installer is stopped,
  // and then the next one, or the uninstaller, knows what to clean up.
  UnfinishedList = '.chiaki-zero-setup.txt';
  UnfinishedMark = ': the installation is not finished'; // no path has a colon there

var
  FilesBefore: TArrayOfString;
  Copying, Finished, Resumed: Boolean;

// RenameFile() refuses to rename the running installer
function MoveFileEx(ExistingName, NewName: String; Flags: Cardinal): Boolean;
  external 'MoveFileExW@kernel32.dll stdcall setuponly';
function CreateFile(Name: String; Access, Share: Cardinal; Security: THandle; Disposition, Flags: Cardinal; Template: THandle): THandle;
  external 'CreateFileW@kernel32.dll stdcall';
function CloseHandle(Handle: THandle): Boolean;
  external 'CloseHandle@kernel32.dll stdcall';
function GetFileAttributes(Name: String): Cardinal;
  external 'GetFileAttributesW@kernel32.dll stdcall';
function SetFileAttributes(Name: String; Attributes: Cardinal): Boolean;
  external 'SetFileAttributesW@kernel32.dll stdcall';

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

// Only a list that names what every version has is ours. Others may use the same file name.
procedure AddOwnList(var Lines: TArrayOfString; FileName: String);
var
  List: TArrayOfString;
  I: Integer;
  HasExe, HasQt, HasChanges, HasList: Boolean;
begin
  AddLines(List, FileName);
  HasExe := False;
  HasQt := False;
  HasChanges := False;
  HasList := False;
  for I := 0 to GetArrayLength(List) - 1 do
  begin
    if List[I] = 'chiaki.exe' then
      HasExe := True
    else if List[I] = 'Qt6Core.dll' then
      HasQt := True
    else if List[I] = 'CHANGES-FORK.md' then
      HasChanges := True
    else if List[I] = FileList then
      HasList := True;
  end;
  if HasExe and HasQt and HasChanges and HasList then
    AddLines(Lines, FileName);
end;

// The updater's manifest, see WriteManifest in gui/src/updateinstall.cpp
function ReadManifest(FileName: String; var Text: String): Boolean;
var
  Content: AnsiString;
begin
  Result := LoadStringFromFile(FileName, Content);
  Text := String(Content);
  Result := Result and (Pos('"added"', Text) > 0) and (Pos('"replaced"', Text) > 0) and (Pos('"state"', Text) > 0);
end;

// The files an update added. No list in the folder names them once the player has copied the previous version back.
procedure AddAdded(var Lines: TArrayOfString; FileName: String);
var
  Text: String;
  I: Integer;
begin
  if not ReadManifest(FileName, Text) then
    exit;
  Delete(Text, 1, Pos('"added"', Text) + Length('"added"') - 1);
  Text := Copy(Text, 1, Pos(']', Text));
  while Pos('"', Text) > 0 do
  begin
    Delete(Text, 1, Pos('"', Text));
    I := GetArrayLength(Lines);
    SetArrayLength(Lines, I + 1);
    Lines[I] := Copy(Text, 1, Pos('"', Text) - 1);
    Delete(Text, 1, Pos('"', Text));
  end;
end;

function Unfinished(App: String): Boolean;
var
  Lines: TArrayOfString;
begin
  AddLines(Lines, App + '\' + UnfinishedList);
  Result := (GetArrayLength(Lines) > 0) and (Lines[0] = UnfinishedMark);
end;

// The package's files in the app's folder. An update that stopped halfway leaves files of two versions there.
procedure ReadFileList(App: String; var Lines: TArrayOfString);
begin
  AddOwnList(Lines, App + '\' + FileList);
  if Unfinished(App) then
    AddLines(Lines, App + '\' + UnfinishedList);
  AddAdded(Lines, App + '\previous-version\manifest.json');
  if DirExists(App + '\previous-version.new') then
  begin
    AddOwnList(Lines, App + '\previous-version.new\' + FileList);
    AddOwnList(Lines, App + '\.update-staging\unpacked\Chiaki-Zero-Windows-x64\' + FileList);
    AddAdded(Lines, App + '\previous-version.new\manifest.json');
  end;
end;

// Windows neither opens a read-only file for writing nor deletes it
// @return the attributes before
function MakeWritable(Path: String): Cardinal;
begin
  Result := GetFileAttributes(Path);
  if Result and FILE_ATTRIBUTE_READONLY <> 0 then
    SetFileAttributes(Path, Result and not FILE_ATTRIBUTE_READONLY);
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
        MakeWritable(Path);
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

// Inno Setup gives a file its name when it is complete. One that was being copied when the installer was stopped keeps this one.
procedure DeleteHalfCopied(Dir: String; Lines: TArrayOfString);
var
  I: Integer;
  Path: String;
begin
  for I := 0 to GetArrayLength(Lines) - 1 do
    if ListedPath(Dir, Lines[I], Path) then
      DelTree(ExtractFilePath(Path) + 'is-??????????.tmp', False, True, False);
end;

// What the app's own updater needs only until an update is finished or undone. The app would still undo it, over the files of
// another version. What is in previous-version.new stays; the app gives it a name with a date.
procedure ForgetUpdate(App: String);
var
  Text: String;
begin
  if not IsLink(App + '\previous-version.new') then
  begin
    DeleteFile(App + '\previous-version.new\manifest.json');
    DelTree(App + '\previous-version.new\manifest.json.??????', False, True, False);
  end;
  DelTree(App + '\.update-staging', True, True, True);
  // Copied there with the rest of previous-version by a player who wanted that version back
  if ReadManifest(App + '\manifest.json', Text) then
    DeleteFile(App + '\manifest.json');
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
  Handle: THandle;
  Attributes: Cardinal;
begin
  Result := False;
  if not FileExists(Path) then
    exit;
  Attributes := MakeWritable(Path);
  Handle := CreateFile(Path, $C0000000 { read and write }, 3 { others may do the same }, 0, 3 { only if it exists }, 0, 0);
  if Handle = THandle(-1) then
    Result := DLLGetLastError = 32 // ERROR_SHARING_VIOLATION
  else
    CloseHandle(Handle);
  if Attributes and FILE_ATTRIBUTE_READONLY <> 0 then
    SetFileAttributes(Path, Attributes);
end;

// The player may have renamed chiaki.exe, but it always loads this library
function AppRunning(App: String): Boolean;
begin
  Result := InUse(App + '\chiaki.exe') or InUse(App + '\Qt6Core.dll');
end;

// Earlier releases had no list of their files
function UnzippedWithoutList(App: String; Own: TArrayOfString): Boolean;
begin
  Result := (GetArrayLength(Own) = 0) and FileExists(App + '\Qt6Core.dll') and FileExists(App + '\CHANGES-FORK.md');
end;

// Whether a copy of Chiaki-Zero is in the folder: installed, unzipped from a release, or both only halfway
function IsOwnFolder(App: String; Own: TArrayOfString): Boolean;
var
  Installed: String;
begin
  Result := (GetArrayLength(Own) > 0) or UnzippedWithoutList(App, Own) or
    (RegQueryStringValue(HKCU, UninstallKey, 'InstallLocation', Installed) and
      (CompareText(RemoveBackslashUnlessRoot(Installed), App) = 0));
end;

// Files that this version would replace, although no version of Chiaki-Zero put them there
function PlayersFiles(App: String; Own: TArrayOfString): TArrayOfString;
var
  Lines: TArrayOfString;
  Known: TStringList;
  I, Count: Integer;
begin
  if UnzippedWithoutList(App, Own) then
    exit;
  AddLines(Lines, ExpandConstant('{tmp}\') + FileList);
  Known := TStringList.Create;
  try
    Known.Sorted := True; // IndexOf() ignores the case, like Windows
    for I := 0 to GetArrayLength(Own) - 1 do
      Known.Add(Own[I]);
    for I := 0 to GetArrayLength(Lines) - 1 do
      if FileExists(App + '\' + Lines[I]) and (Known.IndexOf(Lines[I]) < 0) then
      begin
        Count := GetArrayLength(Result);
        SetArrayLength(Result, Count + 1);
        Result[Count] := Lines[I];
      end;
  finally
    Known.Free;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  App: String;
  Own, Others: TArrayOfString;
begin
  App := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  ExtractTemporaryFile(FileList);
  // With a wizard, Inno Setup asks the player whether it may close the app. Without one there is nobody to ask.
  if WizardSilent and AppRunning(App) then
  begin
    Result := FmtMessage(SetupMessage(msgSetupAppRunningError), ['{#AppName}']);
    exit;
  end;
  ReadFileList(App, Own);
  Others := PlayersFiles(App, Own);
  if not IsOwnFolder(App, Own) and (GetArrayLength(Others) > 0) then
    Result := FmtMessage('The folder %1 has other files in it, and %2 would be replaced.' + #13#10#13#10 +
      'Go back and choose another folder.', [App, Others[0]]);
end;

// Called for every file. Before the first one nothing has changed yet, and the app is closed.
procedure BeforeFile;
var
  App, Path: String;
  Others, Lines: TArrayOfString;
  I, Number: Integer;
begin
  if Copying then
    exit;
  Copying := True;
  App := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  Resumed := Unfinished(App);
  ReadFileList(App, FilesBefore);
  // A file of the player with the name of a file that is new in this version. In a folder of its own the installer can't ask
  // for another one.
  Others := PlayersFiles(App, FilesBefore);
  for I := 0 to GetArrayLength(Others) - 1 do
  begin
    Path := App + '\' + Others[I];
    Number := 1;
    while FileOrDirExists(Path + '.old' + IntToStr(Number)) do
      Number := Number + 1;
    Log('Keeping ' + Path + ' as .old' + IntToStr(Number));
    RenameFile(Path, Path + '.old' + IntToStr(Number));
  end;
  SetArrayLength(Lines, 1);
  Lines[0] := UnfinishedMark;
  for I := 0 to GetArrayLength(FilesBefore) - 1 do
  begin
    SetArrayLength(Lines, I + 2);
    Lines[I + 1] := FilesBefore[I];
  end;
  AddLines(Lines, ExpandConstant('{tmp}\') + FileList);
  SaveStringsToUTF8File(App + '\' + UnfinishedList, Lines, False);
end;

// Inno Setup makes the uninstaller and an empty log first, and fills the log last. Without a log that uninstaller is of no
// use, and the next one would be put beside it.
procedure DeleteUnfinishedUninstaller(App: String);
var
  Found: TFindRec;
begin
  if FindFirst(App + '\unins???.dat', Found) then
  begin
    repeat
      if (Found.SizeLow = 0) and (Found.SizeHigh = 0) then
      begin
        DeleteFile(App + '\' + ChangeFileExt(Found.Name, '.exe'));
        DeleteFile(App + '\' + Found.Name);
      end;
    until not FindNext(Found);
    FindClose(Found);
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
  if (CurStep = ssInstall) and Unfinished(App) then
    DeleteUnfinishedUninstaller(App);
  if CurStep <> ssPostInstall then
    exit;
  // Files that this version does not have any more
  Keep := TStringList.Create;
  try
    Keep.Sorted := True;
    AddLines(Lines, ExpandConstant('{tmp}\') + FileList);
    for I := 0 to GetArrayLength(Lines) - 1 do
      if ListedPath(App, Lines[I], Path) then
        Keep.Add(Path);
    if Resumed then
      DeleteHalfCopied(App, FilesBefore);
    DeleteListed(App, FilesBefore, Keep);
  finally
    Keep.Free;
  end;
  ForgetUpdate(App);
  DeleteFile(App + '\' + UnfinishedList);
  Finished := True;
end;

procedure DeinitializeSetup;
var
  App: String;
begin
  if not Copying or Finished then
    exit;
  App := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  if (GetArrayLength(FilesBefore) > 0) or FileExists(App + '\chiaki.exe') then
    SuppressibleMsgBox('The installation did not finish, and {#AppName} may not start like this. Run this installer again.' + #13#10#13#10 +
      'Your settings are not affected.', mbError, MB_OK, IDOK)
  else
  begin
    // Inno Setup has removed the files of a first installation again
    DeleteFile(App + '\' + UnfinishedList);
    RemoveDir(App);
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

// Inno Setup removes what this installer installed. The rest came from the app's own updater.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  App, Dir: String;
  Lines, Previous: TArrayOfString;
  Nothing: TStringList;
  Found: TFindRec;
begin
  App := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  // After the player has said yes, because the app may be started while the question is open
  if CurUninstallStep = usAppMutexCheck then
    while AppRunning(App) do
      if SuppressibleMsgBox(FmtMessage(SetupMessage(msgUninstallAppRunningError), ['{#AppName}']), mbError, MB_OKCANCEL, IDCANCEL) <> IDOK then
        Abort;
  if CurUninstallStep <> usUninstall then
    exit;
  Nothing := TStringList.Create;
  try
    ReadFileList(App, Lines);
    if Unfinished(App) then
      DeleteHalfCopied(App, Lines);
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
          AddOwnList(Previous, Dir + '\' + FileList);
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
    ForgetUpdate(App);
    DelTree(App + '\.update-probe-*', False, True, False);
    DeleteFile(App + '\.update.lock');
    DeleteFile(App + '\' + UnfinishedList);
  finally
    Nothing.Free;
  end;
end;
