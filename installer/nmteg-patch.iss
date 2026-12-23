; NMTEG Patch installer. Build: ISCC.exe /DGameExe=<path to generalszh.exe> installer\nmteg-patch.iss
; Add /DRussianDir=<folder with 00RussianZH.big and Russian_VS_small.bik> to embed the Siberian Studio localisation.
; Those files are third-party and are not part of this repository.
#ifndef GameExe
  #define GameExe "..\build\vc6-release\GeneralsMD\generalszh.exe"
#endif
#ifndef PatchVersion
  #define PatchVersion "1.1.0"
#endif
#define SourceUrl "https://github.com/DarBaala/GeneralsGameCode/tree/zh-patch"
#define RusInstaller "CnC_Generals_ZH_Russian_R3.exe"

[Setup]
AppId={{6B0C1C4E-3C1B-4E0B-9A57-7F2C52A0D6E1}
AppName=NMTEG Patch
AppVersion={#PatchVersion}
AppPublisher=NMTEG
AppPublisherURL=https://t.me/nmteg
AppSupportURL=https://t.me/nmteg
AppComments=Неофициальный патч. Не связан с Electronic Arts.
DefaultDirName={code:GetGameDir}
AppendDefaultDirName=no
UsePreviousAppDir=no
DirExistsWarning=no
DisableWelcomePage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
UninstallFilesDir={app}\NMTEG_Patch
UninstallDisplayIcon={app}\zh_nmteg.exe
OutputDir=..\build\dist
OutputBaseFilename=NMTEG-Patch-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
MinVersion=10.0
#ifndef NoGameMutex
AppMutex=685EAFF2-3216-4265-B047-251C5F4B82F3
#endif

[Languages]
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"

[Files]
Source: "{#GameExe}"; DestDir: "{app}"; DestName: "zh_nmteg.exe"; Flags: ignoreversion
Source: "..\LICENSE.md"; DestDir: "{app}\NMTEG_Patch"; Flags: ignoreversion
Source: "README_RU.txt"; DestDir: "{app}\NMTEG_Patch"; Flags: ignoreversion
#ifdef RussianDir
; An already installed localisation is neither replaced nor removed on uninstall.
Source: "{#RussianDir}\00RussianZH.big"; DestDir: "{app}"; Flags: onlyifdoesntexist
Source: "{#RussianDir}\Russian_VS_small.bik"; DestDir: "{app}\Data\Movies"; Flags: onlyifdoesntexist
#endif

[Icons]
Name: "{userdesktop}\Zero Hour (NMTEG Patch)"; Filename: "{app}\zh_nmteg.exe"; WorkingDir: "{app}"
Name: "{userprograms}\Zero Hour (NMTEG Patch)"; Filename: "{app}\zh_nmteg.exe"; WorkingDir: "{app}"

[Run]
Filename: "{app}\zh_nmteg.exe"; WorkingDir: "{app}"; Description: "Запустить игру"; Flags: postinstall nowait skipifsilent unchecked

[Code]
const
  GameFolder = 'Command & Conquer Generals - Zero Hour';
  GameRegKey = 'SOFTWARE\Electronic Arts\EA Games\Command and Conquer Generals Zero Hour';
  BaseRegKey = 'SOFTWARE\Electronic Arts\EA Games\Generals';
  SteamUrl = 'https://store.steampowered.com/app/2732960';
  DRIVE_FIXED = 3;
  SearchDepth = 6;
  SearchTimeLimit = 60000;

var
  FoundDir: String;
  Games: TStringList;
  GamePage: TInputOptionWizardPage;
  Restarting: Boolean;

function GetSystemMetrics(Index: Integer): Integer;
external 'GetSystemMetrics@user32.dll stdcall';

function GetDriveType(Root: String): Cardinal;
external 'GetDriveTypeW@kernel32.dll stdcall';

function GetTickCount: DWORD;
external 'GetTickCount@kernel32.dll stdcall';

{ Zero Hour itself: its data archive next to its Bink library. }
function IsGameDir(const Dir: String): Boolean;
begin
  Result := (Dir <> '') and FileExists(AddBackslash(Dir) + 'INIZH.big') and FileExists(AddBackslash(Dir) + 'BINKW32.DLL');
end;

procedure AddGame(Dir: String);
var
  I: Integer;
begin
  StringChangeEx(Dir, '/', '\', True);
  Dir := RemoveBackslashUnlessRoot(RemoveQuotes(Trim(Dir)));
  if not IsGameDir(Dir) then
    exit;
  for I := 0 to Games.Count - 1 do
    if CompareText(Games[I], Dir) = 0 then
      exit;
  Games.Add(Dir);
end;

{ Launchers register either the game folder itself or a folder above it. }
procedure AddGameNear(Dir: String);
var
  Find: TFindRec;
begin
  StringChangeEx(Dir, '/', '\', True);
  Dir := RemoveBackslashUnlessRoot(RemoveQuotes(Trim(Dir)));
  if Length(Dir) < 4 then
    exit;
  AddGame(Dir);
  if FindFirst(AddBackslash(Dir) + '*', Find) then
  try
    repeat
      if (Find.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0) and (Find.Name <> '.') and (Find.Name <> '..') then
        AddGame(AddBackslash(Dir) + Find.Name);
    until not FindNext(Find);
  finally
    FindClose(Find);
  end;
end;

{ Returns the value of a line like:  "path"  "D:\\SteamLibrary" }
function VdfPath(Line: String): String;
var
  P: Integer;
begin
  Result := '';
  P := Pos('"path"', Line);
  if P = 0 then
    exit;
  Delete(Line, 1, P + 5);
  P := Pos('"', Line);
  if P = 0 then
    exit;
  Delete(Line, 1, P);
  P := Pos('"', Line);
  if P = 0 then
    exit;
  Result := Copy(Line, 1, P - 1);
  StringChangeEx(Result, '\\', '\', True);
end;

procedure FindInSteam;
var
  Steam, Dir: String;
  Lines: TArrayOfString;
  I: Integer;
begin
  if not RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', Steam) then
    RegQueryStringValue(HKLM32, 'SOFTWARE\Valve\Steam', 'InstallPath', Steam);
  if Steam = '' then
    exit;
  StringChangeEx(Steam, '/', '\', True);
  AddGame(AddBackslash(Steam) + 'steamapps\common\' + GameFolder);
  if LoadStringsFromFile(AddBackslash(Steam) + 'steamapps\libraryfolders.vdf', Lines) then
    for I := 0 to GetArrayLength(Lines) - 1 do
    begin
      Dir := VdfPath(Lines[I]);
      if Dir <> '' then
        AddGame(AddBackslash(Dir) + 'steamapps\common\' + GameFolder);
    end;
end;

{ Every string value of the key may be a folder: the value names differ between the disc, EA App and collection editions. }
procedure FindInKey(Root: Integer; const Key: String);
var
  Names: TArrayOfString;
  Value: String;
  I: Integer;
begin
  if RegGetValueNames(Root, Key, Names) then
    for I := 0 to GetArrayLength(Names) - 1 do
      if RegQueryStringValue(Root, Key, Names[I], Value) and (Pos(':\', Value) > 0) and DirExists(RemoveQuotes(Value)) then
        AddGameNear(Value);
end;

function IsGameName(const Name: String): Boolean;
var
  S: String;
begin
  S := Lowercase(Name);
  Result := (Pos('zero hour', S) > 0) or (Pos('zerohour', S) > 0) or (Pos('generals', S) > 0) or
    (Pos('command and conquer', S) > 0) or (Pos('command & conquer', S) > 0) or (Pos('first decade', S) > 0);
end;

procedure FindInSubkeys(Root: Integer; const Key: String);
var
  Names: TArrayOfString;
  I: Integer;
begin
  if RegGetSubkeyNames(Root, Key, Names) then
    for I := 0 to GetArrayLength(Names) - 1 do
      if IsGameName(Names[I]) then
        FindInKey(Root, Key + '\' + Names[I]);
end;

procedure FindInUninstall(Root: Integer);
var
  Names: TArrayOfString;
  Key, Name, Dir: String;
  I: Integer;
begin
  Key := 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall';
  if RegGetSubkeyNames(Root, Key, Names) then
    for I := 0 to GetArrayLength(Names) - 1 do
      if RegQueryStringValue(Root, Key + '\' + Names[I], 'DisplayName', Name) and IsGameName(Name) and
        RegQueryStringValue(Root, Key + '\' + Names[I], 'InstallLocation', Dir) then
        AddGameNear(Dir);
end;

procedure FindInRegistry;
var
  Roots: array of Integer;
  I: Integer;
begin
  SetArrayLength(Roots, 2);
  Roots[0] := HKLM32;
  Roots[1] := HKCU;
  if IsWin64 then
  begin
    SetArrayLength(Roots, 3);
    Roots[2] := HKLM64;
  end;
  for I := 0 to GetArrayLength(Roots) - 1 do
  begin
    FindInSubkeys(Roots[I], 'SOFTWARE\Electronic Arts\EA Games');
    FindInSubkeys(Roots[I], 'SOFTWARE\EA Games');
    FindInUninstall(Roots[I]);
  end;
end;

{ Folders that are large and never hold games. }
function IsSkippedDir(const Name: String; Depth: Integer): Boolean;
var
  S: String;
begin
  S := Lowercase(Name);
  Result := (S = '.') or (S = '..') or (S = '$recycle.bin') or (S = 'system volume information') or
    (Copy(S, 1, 1) = '.') or (S = 'node_modules') or (S = 'appdata') or (S = 'winsxs') or (S = 'windowsapps') or
    (S = 'windows kits') or (S = 'microsoft visual studio') or (S = 'microsoft sdks') or (S = 'dotnet') or (S = '__pycache__') or
    (S = 'site-packages') or
    ((Depth = 0) and ((S = 'windows') or (S = 'windows.old') or (S = 'programdata') or (S = 'recovery')));
end;

{ Looks through all local drives level by level, so that usual places come first. }
procedure FindOnDrives;
var
  Form: TSetupForm;
  Text: TNewStaticText;
  Level, Next: TStringList;
  Find: TFindRec;
  Drive, Dir: String;
  I, Depth: Integer;
  Start: DWORD;
begin
  Level := TStringList.Create;
  Next := TStringList.Create;
  Form := nil;
  try
    for I := 0 to 25 do
    begin
      Drive := Chr(Ord('A') + I) + ':\';
      if GetDriveType(Drive) = DRIVE_FIXED then
        Level.Add(Drive);
    end;
    if not WizardSilent then
    begin
      Form := CreateCustomForm(ScaleX(380), ScaleY(70), False, False);
      Form.Caption := 'NMTEG Patch';
      Form.Position := poScreenCenter;
      Text := TNewStaticText.Create(Form);
      Text.Parent := Form;
      Text.Left := ScaleX(16);
      Text.Top := ScaleY(16);
      Text.Caption := 'Ищу игру Zero Hour на всех дисках...' + #13#10 + 'Это займёт не больше минуты.';
      Form.Show;
      Form.Update;
    end;
    Start := GetTickCount;
    for Depth := 0 to SearchDepth do
    begin
      Next.Clear;
      for I := 0 to Level.Count - 1 do
      begin
        if GetTickCount - Start > SearchTimeLimit then
        begin
          Log('Drive search stopped by the time limit at depth ' + IntToStr(Depth));
          exit;
        end;
        Dir := AddBackslash(Level[I]);
        if FileExists(Dir + 'INIZH.big') then
          AddGame(Dir);
        if (Depth < SearchDepth) and FindFirst(Dir + '*', Find) then
        try
          repeat
            if (Find.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0) and (Find.Attributes and FILE_ATTRIBUTE_REPARSE_POINT = 0) and
              not IsSkippedDir(Find.Name, Depth) then
              Next.Add(Dir + Find.Name);
          until not FindNext(Find);
        finally
          FindClose(Find);
        end;
      end;
      if Games.Count > 0 then
        break;
      Level.Assign(Next);
    end;
    Log('Drive search finished in ' + IntToStr(GetTickCount - Start) + ' ms');
  finally
    if Form <> nil then
      Form.Free;
    Level.Free;
    Next.Free;
  end;
end;

procedure FindGames;
var
  I: Integer;
begin
  Games := TStringList.Create;
  AddGame(ExpandConstant('{param:GameDir|}'));
  if Games.Count = 0 then
  begin
    AddGame(ExpandConstant('{src}'));
    if ExpandConstant('{param:ScanOnly|0}') <> '1' then
    begin
      FindInSteam;
      FindInRegistry;
    end;
    if Games.Count = 0 then
      FindOnDrives;
  end;
  for I := 0 to Games.Count - 1 do
    Log('Game found: ' + Games[I]);
  if Games.Count > 0 then
    FoundDir := Games[0];
end;

function GetGameDir(Param: String): String;
begin
  Result := FoundDir;
  if Result = '' then
    Result := ExpandConstant('{sd}\');
end;

function InitializeSetup: Boolean;
var
  Code: Integer;
begin
  Result := True;
  FindGames;
  if (FoundDir = '') and not WizardSilent then
    case MsgBox('Игра Zero Hour не найдена на этом компьютере. Сначала купите и установите её, например в Steam.' + #13#10#13#10 +
      'Да — открыть страницу игры в Steam' + #13#10 + 'Нет — указать папку с игрой вручную', mbConfirmation, MB_YESNOCANCEL) of
      IDYES:
        begin
          ShellExec('open', SteamUrl, '', '', SW_SHOWNORMAL, ewNoWait, Code);
          Result := False;
        end;
      IDCANCEL:
        Result := False;
    end;
end;

procedure InitializeWizard;
var
  I: Integer;
begin
  if Games.Count < 2 then
    exit;
  GamePage := CreateInputOptionPage(wpWelcome, 'Выбор игры', 'Найдено несколько копий Zero Hour',
    'Выберите, в какую из них установить патч.', True, True);
  for I := 0 to Games.Count - 1 do
    GamePage.Add(Games[I]);
  GamePage.Add('Другая папка...');
  GamePage.SelectedValueIndex := 0;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = wpSelectDir) and (FoundDir <> '');
  if Result and (GamePage <> nil) then
    Result := GamePage.SelectedValueIndex < Games.Count;
end;

function CanWrite(const Dir: String): Boolean;
var
  Test: String;
begin
  Test := AddBackslash(Dir) + 'nmteg_write_test.tmp';
  Result := SaveStringToFile(Test, 'x', False);
  if Result then
    DeleteFile(Test);
end;

procedure CancelButtonClick(CurPageID: Integer; var Cancel, Confirm: Boolean);
begin
  if Restarting then
    Confirm := False;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Code: Integer;
begin
  Result := True;
  { A silent setup also gets here and must keep the folder given with /DIR. }
  if WizardSilent then
    exit;
  if (GamePage <> nil) and (CurPageID = GamePage.ID) and (GamePage.SelectedValueIndex < Games.Count) then
    WizardForm.DirEdit.Text := Games[GamePage.SelectedValueIndex];
  if (CurPageID = wpSelectDir) and not IsGameDir(WizardDirValue) then
  begin
    MsgBox('В этой папке нет игры Zero Hour. Выберите папку, где лежит файл INIZH.big.', mbError, MB_OK);
    Result := False;
  end;
  { Steam lets every user write to its games, other launchers usually do not. }
  if (CurPageID = wpReady) and not IsAdmin and IsGameDir(WizardDirValue) and not CanWrite(WizardDirValue) then
  begin
    Result := False;
    if MsgBox('Папка игры защищена от записи. Windows спросит разрешение администратора, нажмите «Да».', mbInformation, MB_OKCANCEL) <> IDOK then
      exit;
    if ShellExec('runas', ExpandConstant('{srcexe}'), '/GameDir="' + WizardDirValue + '"', '', SW_SHOWNORMAL, ewNoWait, Code) then
    begin
      Restarting := True;
      WizardForm.Close;
    end;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not IsGameDir(WizardDirValue) then
  begin
    Result := 'В папке нет игры Zero Hour: ' + WizardDirValue;
    exit;
  end;
  if not CanWrite(WizardDirValue) then
    Result := 'Нет прав на запись в папку игры. Запустите установщик от имени администратора.';
end;

#ifndef RussianDir
function HasRussian: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\00RussianZH.big'));
end;

{ Without RussianDir the localisation is not embedded. It is used only when its files or its original installer lie next to this setup. }
procedure InstallRussian;
var
  Dir: String;
  Code: Integer;
begin
  if HasRussian then
    exit;
  Dir := ExpandConstant('{src}\');
  if FileExists(Dir + '00RussianZH.big') then
  begin
    WizardForm.StatusLabel.Caption := 'Копирование русификатора Siberian Studio...';
    if not FileCopy(Dir + '00RussianZH.big', ExpandConstant('{app}\00RussianZH.big'), True) then
      SuppressibleMsgBox('Не удалось скопировать русификатор. Игра будет на английском.', mbInformation, MB_OK, IDOK)
    else if FileExists(Dir + 'Russian_VS_small.bik') then
      FileCopy(Dir + 'Russian_VS_small.bik', ExpandConstant('{app}\Data\Movies\Russian_VS_small.bik'), True);
  end
  else if FileExists(Dir + '{#RusInstaller}') and not WizardSilent then
  begin
    { This installer has no working silent mode, so it is shown to the user. }
    WizardForm.StatusLabel.Caption := 'Завершите установку русификатора в его окне...';
    ShellExec('', Dir + '{#RusInstaller}', '/DIR="' + ExpandConstant('{app}') + '"', '', SW_SHOWNORMAL, ewWaitUntilTerminated, Code);
  end;
end;
#endif

{ The game picks low graphics on modern hardware by itself, so new players get proper defaults. Existing settings stay. }
procedure WriteDefaultOptions;
var
  Leaf, Dir: String;
begin
  if not RegQueryStringValue(HKLM32, GameRegKey, 'UserDataLeafName', Leaf) or (Leaf = '') then
    Leaf := 'Command and Conquer Generals Zero Hour Data';
  Dir := ExpandConstant('{userdocs}\') + Leaf;
  if FileExists(Dir + '\Options.ini') or not ForceDirectories(Dir) then
    exit;
  SaveStringToFile(Dir + '\Options.ini',
    'IdealStaticGameLOD = High' + #13#10 +
    'Resolution = ' + IntToStr(GetSystemMetrics(0)) + ' ' + IntToStr(GetSystemMetrics(1)) + #13#10 +
    'StaticGameLOD = High' + #13#10, False);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
#ifndef RussianDir
    InstallRussian;
#endif
    WriteDefaultOptions;
    if Pos('\steamapps\', Lowercase(ExpandConstant('{app}\'))) > 0 then
    begin
      if not RegKeyExists(HKLM32, GameRegKey) then
        SuppressibleMsgBox('Один раз запустите игру через Steam (кнопка «Играть»), чтобы Steam закончил её настройку. После этого запускайте её ярлыком «Zero Hour (NMTEG Patch)».', mbInformation, MB_OK, IDOK);
    end
    else if not DirExists(ExpandConstant('{app}\ZH_Generals')) and not RegValueExists(HKLM32, BaseRegKey, 'InstallPath') and
      not RegValueExists(HKCU, BaseRegKey, 'InstallPath') then
      SuppressibleMsgBox('Для Zero Hour нужна ещё и обычная игра Generals, а записи о её установке в Windows нет. Если игра не запустится, переустановите Generals и Zero Hour.', mbInformation, MB_OK, IDOK);
  end;
end;
