; NMTEG Patch installer. Build: ISCC.exe /DGameExe=<path to generalszh.exe> installer\nmteg-patch.iss
#ifndef GameExe
  #define GameExe "..\build\vc6-release\GeneralsMD\generalszh.exe"
#endif
#ifndef PatchVersion
  #define PatchVersion "1.0.0"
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

[Icons]
Name: "{userdesktop}\Zero Hour (NMTEG Patch)"; Filename: "{app}\zh_nmteg.exe"; WorkingDir: "{app}"
Name: "{userprograms}\Zero Hour (NMTEG Patch)"; Filename: "{app}\zh_nmteg.exe"; WorkingDir: "{app}"

[Run]
Filename: "{app}\zh_nmteg.exe"; WorkingDir: "{app}"; Description: "Запустить игру"; Flags: postinstall nowait skipifsilent unchecked

[Code]
const
  GameFolder = 'Command & Conquer Generals - Zero Hour';
  GameRegKey = 'SOFTWARE\Electronic Arts\EA Games\Command and Conquer Generals Zero Hour';

var
  FoundDir: String;

function GetSystemMetrics(Index: Integer): Integer;
external 'GetSystemMetrics@user32.dll stdcall';

function IsGameDir(const Dir: String): Boolean;
begin
  Result := (Dir <> '') and FileExists(AddBackslash(Dir) + 'INIZH.big') and FileExists(AddBackslash(Dir) + 'BINKW32.DLL');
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

function FindGame: String;
var
  Steam, Dir: String;
  Lines: TArrayOfString;
  I: Integer;
begin
  Result := '';
  if not RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', Steam) then
    RegQueryStringValue(HKLM32, 'SOFTWARE\Valve\Steam', 'InstallPath', Steam);
  if Steam <> '' then
  begin
    StringChangeEx(Steam, '/', '\', True);
    Dir := AddBackslash(Steam) + 'steamapps\common\' + GameFolder;
    if IsGameDir(Dir) then
    begin
      Result := Dir;
      exit;
    end;
    if LoadStringsFromFile(AddBackslash(Steam) + 'steamapps\libraryfolders.vdf', Lines) then
      for I := 0 to GetArrayLength(Lines) - 1 do
      begin
        Dir := VdfPath(Lines[I]);
        if Dir <> '' then
        begin
          Dir := AddBackslash(Dir) + 'steamapps\common\' + GameFolder;
          if IsGameDir(Dir) then
          begin
            Result := Dir;
            exit;
          end;
        end;
      end;
  end;
  if RegQueryStringValue(HKLM32, GameRegKey, 'InstallPath', Dir) and IsGameDir(Dir) then
    Result := RemoveBackslashUnlessRoot(Dir);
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
  FoundDir := FindGame;
  if (FoundDir = '') and not WizardSilent then
    case MsgBox('Игра Zero Hour не найдена. Сначала купите и установите её в Steam.' + #13#10#13#10 +
      'Да — открыть страницу игры в Steam' + #13#10 + 'Нет — указать папку с игрой вручную', mbConfirmation, MB_YESNOCANCEL) of
      IDYES:
        begin
          ShellExec('open', 'https://store.steampowered.com/app/2732960', '', '', SW_SHOWNORMAL, ewNoWait, Code);
          Result := False;
        end;
      IDCANCEL:
        Result := False;
    end;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = wpSelectDir) and (FoundDir <> '');
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpSelectDir) and not IsGameDir(WizardDirValue) then
  begin
    MsgBox('В этой папке нет игры Zero Hour. Выберите папку, где лежит файл INIZH.big.', mbError, MB_OK);
    Result := False;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Test: String;
begin
  Result := '';
  if not IsGameDir(WizardDirValue) then
  begin
    Result := 'В папке нет игры Zero Hour: ' + WizardDirValue;
    exit;
  end;
  Test := AddBackslash(WizardDirValue) + 'nmteg_write_test.tmp';
  if SaveStringToFile(Test, 'x', False) then
    DeleteFile(Test)
  else
    Result := 'Нет прав на запись в папку игры. Запустите установщик от имени администратора.';
end;

function HasRussian: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\00RussianZH.big'));
end;

{ The localisation is not part of this patch. It is used only when its files or its original installer lie next to this setup. }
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
    InstallRussian;
    WriteDefaultOptions;
    if not RegKeyExists(HKLM32, GameRegKey) then
      SuppressibleMsgBox('Один раз запустите игру через Steam (кнопка «Играть»), чтобы Steam закончил её настройку. После этого запускайте её ярлыком «Zero Hour (NMTEG Patch)».', mbInformation, MB_OK, IDOK);
  end;
end;
