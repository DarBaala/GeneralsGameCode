; NMTEG Zero Hour 64 - installer for friends (Inno Setup 6). Installs over a bought Zero Hour, no original game files inside.
; Build (the game exe is a required parameter, the final build does not exist yet):
;   ISCC.exe /DGameExe="D:\path\generalszh.exe" [/DRussianDir="<folder with 00RussianZH.big and Russian_VS_small.bik>"]
;            [/DRussianBik=<path of Russian_VS_small.bik>] [/DTexturesBig=...] [/DReporterDir=...] [/DCrtDir=...] [/DPatchVersion=...] nmteg-zh64.iss
;
; Layout: the 64-bit exe, its Visual C++ runtime and the crash reporter go into {app}\NMTEG64 (so 32-bit programs in the game
; folder never pick up 64-bit runtime DLLs); the shortcut starts it with -useCwd and the game folder as working folder.
; Textures and the Russian localisation go into the game folder itself.
; Every file this setup may replace is listed in KeptFiles ([Code]). Before the first file is copied, SaveAll() (in
; PrepareToInstall) moves each of them away and checks the result: on the first install into {app}\NMTEG64\backup (or a
; ".none" mark if there was none), on a reinstall into {app}\NMTEG64\backup\run. If one fails, everything moved goes back,
; nothing is copied, setup shows a message and ends with an error (code 7 when silent). If the copying fails or is cancelled
; later, DeinitializeSetup puts the moved files back. Uninstall removes our files and puts the saved originals back.
; Saves and replays are never touched. In an existing Options.ini only the line CameraWASD is set, by the tick box "wasd", and
; on the first install of this patch the line Resolution (the size of the screen); an update or a repair leaves Resolution alone.
; The language of the texts and the voices (nmteg-language.iss) are asked for on the first install only and go into the lines
; TextLanguage and VoiceLanguage; without these lines the texts are Russian, as they were before there was a choice.
; A light setup (NMTEG-ZH64-Update-<version>.exe, /DNeeded="|<file name>|<file name>|") leaves out big files that are the same as in
; the last release. PrepareToInstall looks at each of them (size and SHA-256) before anything is changed and stops if one is
; missing or different; then the full setup is needed. release_files.ps1 finds out which files these are, build.cmd makes both.
; An old 32-bit "NMTEG Patch" (AppId 6B0C1C4E-...) is offered for removal with its own uninstaller before the files are copied.

#ifndef GameExe
  #error Pass the 64-bit game exe: ISCC /DGameExe="<path>\generalszh.exe" nmteg-zh64.iss
#endif
#ifndef PatchVersion
  #define PatchVersion "3.1.0"
#endif
#ifndef TexturesBig
  #define TexturesBig "C:\zh64\textures\pack_300\!ZH_HD_Textures.big"
#endif
#ifndef StartScreen
  ; big picture of the start screen, made from the splash of the game, so it is not in git
  #define StartScreen "C:\zh64\ui\startart\StartScreen_ZeroHour.jpg"
#endif
#ifndef StartScreenEn
  ; the same with the English name of the game, made by ..\text\start_picture_en.ps1
  #define StartScreenEn "C:\zh64\ui\startart\StartScreen_ZeroHour_EN.jpg"
#endif
#ifndef LookDir
  ; backgrounds of this setup, made by look\look.ps1; they hold a picture of the game, so they are not in git either
  #define LookDir "C:\zh64\ui\setuplook"
#endif
#ifndef ReporterDir
  #define ReporterDir "C:\zh64\reporter"
#endif
#ifndef ShadersFile
  ; ready shaders for the renderer, made by pack_shaders.py; the game works without this file
  #define ShadersFile "C:\zh64\release\shaders\Shaders.dat"
#endif
#ifndef MapsFile
  ; maps of players for both games, made by maps\pack_maps.py; the maps belong to their authors, so they are not in git
  #define MapsFile "C:\zh64\release\maps\NMTEG_Maps.ctr"
#endif
#ifndef RoomsDir
  ; made by build.cmd: NMTEGRooms.exe, EOSSDK-Win64-Shipping.dll, NMTEGRooms.ini (product keys, never in git), EOS_THIRD_PARTY.txt
  #define RoomsDir "C:\zh64\release\rooms-pkg"
#endif
#ifndef CrtDir
  ; app-local Visual C++ 2015-2019 runtime, same toolset (14.29) as the game build
  #define CrtDir "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Redist\MSVC\14.29.30133\x64\Microsoft.VC142.CRT"
#endif
#ifdef RussianDir
  #ifndef RussianBik
    #define RussianBik RussianDir + "\Russian_VS_small.bik"
  #endif
#endif
#ifdef ContraDir
  #define ContraFile FileOpen(AddBackslash(ContraDir) + "contra.ver")
  #define ContraVersion Trim(FileRead(ContraFile))
  #expr FileClose(ContraFile)
#endif
#define TexturesName "!ZH_HD_Textures.big"
#ifdef Needed
  #define IsNeeded(str Name) Pos("|" + Name + "|", Needed) > 0
#else
  #define IsNeeded(str Name) 0
#endif
; the line in NeededProblem ([Code]) for one of them
#define NeededLine(str Path, str Source) "  if (Result = '') and not IsRight(Dir + '" + Path + "', " + Str(FileSize(Source)) + ", '" + GetSHA256OfFile(Source) + "') then Result := '" + Path + "';"
#define ExeName "zh_nmteg64.exe"
; the icon of the shortcuts: a file with a name that Windows has no old picture of (the exe had another icon before 3.1.0)
#define IconName "GeneralsNMTEG.ico"
#define GameSub "NMTEG64"
#define DataDir "NMTEG64"
#define OldAppKey "{6B0C1C4E-3C1B-4E0B-9A57-7F2C52A0D6E1}_is1"
#define OurAppKey "{9E3F6A21-5B7C-4D2E-8F14-3A6C0B9D7E52}_is1"
#ifndef OutName
  #ifdef Needed
    #define OutName "NMTEG-ZH64-Update-" + PatchVersion
  #else
    #define OutName "NMTEG-ZH64-Setup-" + PatchVersion
  #endif
#endif
#define GameMutex "685EAFF2-3216-4265-B047-251C5F4B82F3"

[Setup]
AppId={{9E3F6A21-5B7C-4D2E-8F14-3A6C0B9D7E52}
AppName=Generals NMTEG
AppVersion={#PatchVersion}
AppPublisher=NMTEG
AppPublisherURL=https://t.me/generals_nmteg
AppSupportURL=https://t.me/generals_nmteg
AppComments={cm:Comments}
DefaultDirName={code:GetGameDir}
AppendDefaultDirName=no
UsePreviousAppDir=no
DirExistsWarning=no
DisableWelcomePage=no
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallFilesDir={app}\{#DataDir}
UninstallDisplayIcon={app}\{#GameSub}\{#ExeName}
; tests (/TestMode=1) leave no entry in the list of programs
CreateUninstallRegKey=not TestMode
UninstallDisplayName=Generals NMTEG
SetupIconFile=..\..\GeneralsMD\Code\Main\Generals.ico
OutputDir=out
OutputBaseFilename={#OutName}
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
LZMANumBlockThreads=2
WizardStyle=modern dark hidebevels
; the look: see nmteg-look.iss
WizardBackColor=#0a1119
WizardImageFile=
WizardSmallImageFile=
MinVersion=10.0
ShowLanguageDialog=auto
LanguageDetectionMethod=uilanguage
; the game (original and 64-bit) holds this mutex while it runs: setup and uninstall ask to close it
AppMutex={#GameMutex}
CloseApplications=no
; the exe was replaced: Windows forgets the old pictures of its icons (a white page in the taskbar after 3.1.0)
ChangesAssociations=yes

[Languages]
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"; InfoBeforeFile: "INFO_RU.txt"
Name: "en"; MessagesFile: "compiler:Default.isl"; InfoBeforeFile: "INFO_EN.txt"

[CustomMessages]
ru.Comments=Неофициальная 64-битная версия Zero Hour. Не связана с Electronic Arts.
en.Comments=Unofficial 64-bit version of Zero Hour. Not affiliated with Electronic Arts.
ru.Shortcut=Generals NMTEG
en.Shortcut=Generals NMTEG
ru.Wasd=Двигать камеру клавишами W, A, S, D (стрелки тоже работают; приказы на этих буквах - с Alt, например «стоп» = Alt+S)
en.Wasd=Move the camera with W, A, S, D (the arrow keys work too; orders on these letters need Alt, for example stop = Alt+S)
ru.WasdGroup=Управление:
en.WasdGroup=Controls:
ru.RunGame=Запустить игру
en.RunGame=Start the game
ru.NotFound=Игра Zero Hour не найдена на этом компьютере. Нужна купленная и установленная игра (например, в Steam).%n%nДа - открыть страницу игры в Steam%nНет - указать папку с игрой вручную
en.NotFound=Zero Hour was not found on this computer. A bought and installed copy is needed (for example on Steam).%n%nYes - open the game page on Steam%nNo - choose the game folder by hand
ru.Searching=Ищу игру Zero Hour на всех дисках...%nЭто займёт не больше минуты.
en.Searching=Looking for Zero Hour on all drives...%nThis takes at most a minute.
ru.PickTitle=Выбор игры
en.PickTitle=Choose the game
ru.PickSub=Найдено несколько копий Zero Hour
en.PickSub=Several copies of Zero Hour were found
ru.PickText=Выберите, в какую из них установить.
en.PickText=Choose where to install.
ru.Other=Другая папка...
en.Other=Another folder...
ru.NoGameHere=В этой папке нет игры Zero Hour. Выберите папку, где лежат файлы INIZH.big и WindowZH.big.
en.NoGameHere=This folder does not hold Zero Hour. Choose the folder with INIZH.big and WindowZH.big.
ru.NoIniZH=В этой папке нет файла INIZH.big, а без него Zero Hour не работает. Возможно, файл удалил или переименовал другой мод.%n%nУстановите чистую Zero Hour 1.04 в новую папку, потом наш патч.%nИнструкция: https://t.me/general_nmteg_guide/4
en.NoIniZH=The file INIZH.big is missing in this folder, and Zero Hour does not work without it. Another mod may have deleted or renamed it.%n%nInstall a clean Zero Hour 1.04 into a new folder, then our patch.%nGuide: https://t.me/general_nmteg_guide/4
ru.IniZHNamed=Там лежит похожий файл: %1
en.IniZHNamed=There is a similar file: %1
ru.OtherMod=Похоже, в этой папке уже стоит другой мод. Он меняет правила игры, и вместе с ним наша версия может не запуститься.%n%nПосторонний файл: %1%n%nЛучше установить чистую Zero Hour 1.04 в новую папку, потом туда наш патч.%nИнструкция: https://t.me/general_nmteg_guide/4%n%nВсё равно установить сюда?
en.OtherMod=Another mod seems to be in this folder already. It changes the rules of the game, and our version may not start together with it.%n%nForeign file: %1%n%nIt is better to install a clean Zero Hour 1.04 into a new folder and then our patch there.%nGuide: https://t.me/general_nmteg_guide/4%n%nInstall here anyway?
ru.Protected=Папка игры защищена от записи. Windows спросит разрешение администратора, нажмите «Да».
en.Protected=The game folder is write-protected. Windows will ask for administrator permission, press "Yes".
ru.NoAdmin=Windows не дала права администратора, установка не началась (код %1).%n%nЗакройте установщик, нажмите на его файл правой кнопкой и выберите «Запуск от имени администратора». Если окно Windows с вопросом не появилось, посмотрите на панель задач: там может мигать значок щита.
en.NoAdmin=Windows did not give administrator permission, the setup has not started (code %1).%n%nClose the setup, right-click its file and choose "Run as administrator". If you did not see the question from Windows, look at the taskbar: a shield icon may be flashing there.
ru.NoGameAt=В папке нет игры Zero Hour: %1
en.NoGameAt=This folder does not hold Zero Hour: %1
ru.NoWrite=Нет прав на запись в папку игры. Запустите установщик от имени администратора.
en.NoWrite=No permission to write into the game folder. Run the setup as administrator.
ru.BackupFail=Не удалось сохранить копию файла %1. Установка остановлена, игра не изменена.
en.BackupFail=Could not save a copy of %1. Setup stopped, the game was not changed.
ru.NeedFull=Это быстрое обновление, в нём только изменившиеся файлы. Ему нужен файл из прошлой версии, а он отсутствует или отличается: %1%n%nИгра не изменена. Нужен полный установщик NMTEG-ZH64-Setup-{#PatchVersion}.exe, ссылка есть на t.me/generals_nmteg
en.NeedFull=This is a quick update, it only holds the files that changed. It needs a file of the last version, and that one is missing or different: %1%n%nThe game was not changed. You need the full setup NMTEG-ZH64-Setup-{#PatchVersion}.exe, the link is at t.me/generals_nmteg
ru.NeedFullUpdate=Быстрое обновление не подошло: файл игры отсутствует или отличается: %1%n%nИгра не изменена. Сейчас она откроется снова и предложит полное обновление.
en.NeedFullUpdate=The quick update does not suit this game: a file is missing or different: %1%n%nThe game was not changed. It opens again now and offers the full update.
ru.Looking=Проверяю файлы игры...%nОбычно это меньше минуты.
en.Looking=Checking the game files...%nThis usually takes less than a minute.
ru.CopyFail=Установка не завершилась. Все заменённые файлы возвращены, игра в прежнем состоянии.
en.CopyFail=Setup did not finish. All replaced files were put back, the game is as it was before.
ru.UndoFail=Установка не завершилась, и файл %1 вернуть не удалось. Его копия лежит в %2.
en.UndoFail=Setup did not finish, and the file %1 could not be put back. Its copy is in %2.
ru.SteamOnce=Один раз запустите игру через Steam (кнопка «Играть»), чтобы Steam закончил её настройку. Потом запускайте ярлыком «Generals NMTEG».
en.SteamOnce=Start the game once through Steam (the "Play" button) so that Steam finishes its set-up. Then use the "Generals NMTEG" shortcut.
ru.NeedGenerals=Для Zero Hour нужна ещё и обычная игра Generals, а её файлы (W3D.big) не найдены. Без них игра не запустится.%n%nУстановите Generals или положите её папку рядом с папкой Zero Hour. В версии из Steam уже есть и то и другое.%n%nВсё равно продолжить установку?
en.NeedGenerals=Zero Hour also needs the base game Generals, and its files (W3D.big) were not found. The game will not start without them.%n%nInstall Generals, or put its folder beside the folder of Zero Hour. The Steam version already holds both.%n%nInstall anyway?
ru.OldTitle=Старая версия
en.OldTitle=Old version
ru.OldSub=Найден старый 32-битный NMTEG Patch
en.OldSub=The old 32-bit NMTEG Patch was found
ru.OldText=Новая 64-битная версия его заменяет. Старый патч будет удалён его собственным деинсталлятором до установки, файлы игры он не трогает.
en.OldText=The new 64-bit version replaces it. The old patch is removed with its own uninstaller before the setup copies files; it does not touch the game files.
ru.OldRemove=Удалить старый NMTEG Patch (рекомендуется)
en.OldRemove=Remove the old NMTEG Patch (recommended)
ru.OldFail=Старый NMTEG Patch удалить не удалось. Его можно удалить потом в Параметрах Windows - Приложения.
en.OldFail=The old NMTEG Patch could not be removed. You can remove it later in Windows Settings - Apps.
ru.TestAdmin=Тестовый режим: нужны права администратора, тест остановлен.
en.TestAdmin=Test mode: administrator rights would be needed, test stopped.
ru.RestoreFail=Не удалось вернуть исходный файл %1. Его копия лежит в %2.
en.RestoreFail=Could not put back the original file %1. Its copy is in %2.

[Tasks]
Name: "wasd"; Description: "{cm:Wasd}"; GroupDescription: "{cm:WasdGroup}"

[Files]
; backgrounds of the setup itself, first in the archive, so that they are there at once
Source: "{#LookDir}\h-*.png"; Flags: dontcopy
Source: "{#LookDir}\p-*.png"; Flags: dontcopy
; game: 64-bit exe under its own name, the original generalszh.exe stays as it is
Source: "{#GameExe}"; DestDir: "{app}\{#GameSub}"; DestName: "{#ExeName}"; Flags: ignoreversion
Source: "..\..\GeneralsMD\Code\Main\Generals.ico"; DestDir: "{app}\{#GameSub}"; DestName: "{#IconName}"; Flags: ignoreversion
; ready shaders: no hitch when an effect is seen for the first time
Source: "{#ShadersFile}"; DestDir: "{app}\{#GameSub}"; DestName: "Shaders.dat"; Flags: ignoreversion
; maps of players for the original game and for Contra. Not a *.big: the original game would load it, too
Source: "{#MapsFile}"; DestDir: "{app}\{#GameSub}"; DestName: "NMTEG_Maps.ctr"; Flags: ignoreversion
; the people who supported the project, for games without internet; the others read the current list from the repository
Source: "..\..\supporters.txt"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
; Visual C++ runtime beside the exe (app-local), so no separate runtime setup and no administrator rights are needed
Source: "{#CrtDir}\msvcp140.dll"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
Source: "{#CrtDir}\msvcp140_atomic_wait.dll"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
Source: "{#CrtDir}\vcruntime140.dll"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
Source: "{#CrtDir}\vcruntime140_1.dll"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
; light HD textures
#if !IsNeeded(TexturesName)
Source: "{#TexturesBig}"; DestDir: "{app}"; DestName: "{#TexturesName}"; Flags: ignoreversion overwritereadonly uninsremovereadonly
#endif
; picture of the start screen; the one of Contra lies in its folder
Source: "{#StartScreen}"; DestDir: "{app}"; DestName: "StartScreen_ZeroHour.jpg"; Flags: ignoreversion
Source: "{#StartScreenEn}"; DestDir: "{app}"; DestName: "StartScreen_ZeroHour_EN.jpg"; Flags: ignoreversion
#ifdef VoicesDir
; voices of ours, one file for each language, called <Language>.ctr; the game lists what lies in this folder
Source: "{#VoicesDir}\*.ctr"; DestDir: "{app}\{#GameSub}\Voices"; Flags: ignoreversion solidbreak
#endif
; crash reporter (the ini holds the report address; nothing is sent without the player's press)
Source: "{#ReporterDir}\NMTEGReport.exe"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
Source: "{#ReporterDir}\NMTEGReport.ini"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
; "NMTEG rooms": a separate program with the Epic Online Services library, started by the game only for rooms
Source: "{#RoomsDir}\NMTEGRooms.exe"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
Source: "{#RoomsDir}\EOSSDK-Win64-Shipping.dll"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
Source: "{#RoomsDir}\NMTEGRooms.ini"; DestDir: "{app}\{#GameSub}"; Flags: ignoreversion
Source: "{#RoomsDir}\EOS_THIRD_PARTY.txt"; DestDir: "{app}\{#DataDir}"; Flags: ignoreversion
Source: "README_RU.txt"; DestDir: "{app}\{#DataDir}"; Flags: ignoreversion
Source: "README_EN.txt"; DestDir: "{app}\{#DataDir}"; Flags: ignoreversion
Source: "LICENSE.txt"; DestDir: "{app}\{#DataDir}"; Flags: ignoreversion
Source: "THIRD_PARTY.txt"; DestDir: "{app}\{#DataDir}"; Flags: ignoreversion
#ifdef ContraDir
; The mod Contra beside the program. Its archives are called *.ctr: the original game loads every *.big below its folder.
; A block of its own in the setup, so that an update that finds the same files here skips it (ContraWanted). contra.ver comes last:
; it is there only when everything before it was copied (SaveAll takes the old one away first).
; Contra4_Icons.ctr is small and ours: it changes more often than the mod, so it is always copied and has its own block.
#define FindHandle
#define FindResult
#define ContraBreak " solidbreak"
#if !IsNeeded("Contra4_Icons.ctr")
Source: "{#ContraDir}\Contra4_Icons.ctr"; DestDir: "{app}\{#GameSub}\Contra"; Flags: ignoreversion solidbreak
#endif
#sub EmitContraFile
  #define ContraName FindGetFileName(FindHandle)
  #if ContraName != "contra.ver" && ContraName != "Contra4_Icons.ctr" && !IsNeeded(ContraName)
Source: "{#ContraDir}\{#ContraName}"; DestDir: "{app}\{#GameSub}\Contra"; Flags: ignoreversion{#ContraBreak}; Check: ContraWanted('{#ContraName}', {#Str(FileSize(AddBackslash(ContraDir) + ContraName))}, '{#GetSHA256OfFile(AddBackslash(ContraDir) + ContraName)}')
    #define ContraBreak ""
  #endif
#endsub
#for {FindHandle = FindResult = FindFirst(AddBackslash(ContraDir) + "*", 0); FindResult; FindResult = FindNext(FindHandle)} EmitContraFile
; the archives and the mark, for the code below
#define public ContraNames ""
#sub AddContraName
  #define public ContraNames ContraNames + GameSub + "\Contra\" + FindGetFileName(FindHandle) + "|"
#endsub
#for {FindHandle = FindResult = FindFirst(AddBackslash(ContraDir) + "*.ctr", 0); FindResult; FindResult = FindNext(FindHandle)} AddContraName
#define public ContraNames ContraNames + GameSub + "\Contra\contra.ver"
Source: "{#ContraDir}\contra.ver"; DestDir: "{app}\{#GameSub}\Contra"; Flags: ignoreversion
#endif
#ifdef RussianDir
; Siberian Studio localisation, as in the old script: an existing one is neither replaced nor removed.
; Missing() is checked when the file is copied, i.e. after an old patch was removed in PrepareToInstall.
Source: "{#RussianDir}\00RussianZH.big"; DestDir: "{app}"; Check: Missing('00RussianZH.big')
Source: "{#RussianBik}"; DestName: "Russian_VS_small.bik"; DestDir: "{app}\Data\Movies"; Check: Missing('Data\Movies\Russian_VS_small.bik')
#endif

[InstallDelete]
; the shortcuts had another name before 3.1.0
Type: files; Name: "{code:DesktopDir}\Zero Hour 64 (NMTEG).lnk"
Type: files; Name: "{code:ProgramsDir}\Zero Hour 64 (NMTEG).lnk"

[UninstallDelete]
; what a setup ended by force left and no later setup removed
Type: files; Name: "{app}\is-*.tmp"
Type: files; Name: "{app}\Data\Movies\is-*.tmp"
Type: files; Name: "{app}\{#GameSub}\is-*.tmp"
Type: files; Name: "{app}\{#GameSub}\Contra\is-*.tmp"
Type: filesandordirs; Name: "{app}\{#DataDir}\backup\run"

[Icons]
; in /TestMode the shortcuts go to /TestDesktop and /TestPrograms, never to the user's desktop or Start menu
; a desktop shortcut that the player deleted does not come back with an update
Name: "{code:DesktopDir}\{cm:Shortcut}"; Filename: "{app}\{#GameSub}\{#ExeName}"; Parameters: "-useCwd"; WorkingDir: "{app}"; IconFilename: "{app}\{#GameSub}\{#IconName}"; Check: DesktopWanted
Name: "{code:ProgramsDir}\{cm:Shortcut}"; Filename: "{app}\{#GameSub}\{#ExeName}"; Parameters: "-useCwd"; WorkingDir: "{app}"; IconFilename: "{app}\{#GameSub}\{#IconName}"

[Run]
Filename: "{app}\{#GameSub}\{#ExeName}"; Parameters: "-useCwd"; WorkingDir: "{app}"; Description: "{cm:RunGame}"; Flags: postinstall nowait skipifsilent unchecked; Check: not TestMode

#include "nmteg-look.iss"

[Code]
const
  GameFolder = 'Command & Conquer Generals - Zero Hour';
  GameRegKey = 'SOFTWARE\Electronic Arts\EA Games\Command and Conquer Generals Zero Hour';
  BaseRegKey = 'SOFTWARE\Electronic Arts\EA Games\Generals';
  SteamUrl = 'https://store.steampowered.com/app/2732960';
  DRIVE_FIXED = 3;
  SearchDepth = 6;
  SearchTimeLimit = 60000;
  { every file Keep() may save; uninstall walks this list }
  KeptFiles = '{#GameSub}\{#ExeName}|{#GameSub}\msvcp140.dll|{#GameSub}\msvcp140_atomic_wait.dll|{#GameSub}\vcruntime140.dll|{#GameSub}\vcruntime140_1.dll|!ZH_HD_Textures.big|{#GameSub}\NMTEGReport.exe|{#GameSub}\NMTEGReport.ini|{#GameSub}\NMTEGRooms.exe|{#GameSub}\EOSSDK-Win64-Shipping.dll|{#GameSub}\NMTEGRooms.ini';
  { the big files of Contra are only ours, so nothing of them is ever kept for uninstall; they only go into backup\run }
#ifdef ContraDir
  ContraFiles = '{#ContraNames}';
#else
  ContraFiles = '';
#endif
  { not saved by a light setup, because it does not copy it }
#if IsNeeded(TexturesName)
  NotSaved = '{#TexturesName}|';
#else
  NotSaved = '';
#endif

var
  FoundDir: String;
  Games: TStringList;
  GamePage: TInputOptionWizardPage;
  OldPage: TInputOptionWizardPage;
  OldUninstaller: String;
  { the player wants to install here in spite of the other mod }
  AcceptedDir: String;
  Restarting: Boolean;
  { SaveAll: what was moved in this run (target name -> saved path, '' = there was no file), for the undo }
  MovedNames, MovedTo, MarksMade: TStringList;
  Prepared, SameContra, CopyStarted, CopyDone, NoDesktop, FirstInstall: Boolean;
  { files that were read to the end in this run: path -> right or not }
  LookedAt, LookedRight: TStringList;

{ Test switches (for TESTPLAN.md; harmless in normal use):
  /TestMode=1          test run: registry only from HKCU\Software\NMTEGTest\<usual path>, Steam only from /SteamRoot,
                       drive search only below /ScanRoot, no usual launcher folders, no entry in the list of programs,
                       shortcuts only to /TestDesktop, /TestPrograms and /TestPins, Options.ini only to /TestDocs, never runas
  /UPDATE=1            (not a test) started by the game after the player agreed to update: waits for the game to end, keeps
                       the camera keys as the player set them, opens the game again
  /FindOnly=<file>     only search for the game, write the found folders to <file>, end without a window
  /CheckFolder=<file>  only look at the folder /GameDir, write what the player would be told about it to <file> (nothing: an
                       empty file), end without a window
  /SteamRoot=<dir>     use this folder as the Steam folder
  /ScanRoot=<dir>      drive search starts here instead of all fixed drives
  /NoDriveScan=1       no drive search }
function TestMode: Boolean;
begin
  Result := ExpandConstant('{param:TestMode|0}') = '1';
end;

function Updating: Boolean;
begin
  Result := ExpandConstant('{param:UPDATE|0}') = '1';
end;

function RegTest: Boolean;
begin
  Result := TestMode or (ExpandConstant('{param:RegTest|0}') = '1');
end;

function TestPlace(const Param: String; const Normal: String): String;
begin
  if TestMode then
  begin
    Result := ExpandConstant('{param:' + Param + '|}');
    if Result = '' then
      Result := ExpandConstant('{tmp}\nmteg_test_' + Param);   { removed with the setup's temp folder }
  end
  else
    Result := ExpandConstant(Normal);
end;

function DesktopDir(Param: String): String;
begin
  Result := TestPlace('TestDesktop', '{userdesktop}');
end;

function ProgramsDir(Param: String): String;
begin
  Result := TestPlace('TestPrograms', '{userprograms}');
end;

{ Our game was here before, but its shortcut is not on the desktop: the player removed it. Looked up before anything is changed. }
procedure LookAtDesktop;
var
  Desktop: String;
begin
  Desktop := AddBackslash(DesktopDir(''));
  NoDesktop := FileExists(ExpandConstant('{app}\{#GameSub}\{#ExeName}')) and not FileExists(Desktop + CustomMessage('Shortcut') + '.lnk')
    and not FileExists(Desktop + 'Zero Hour 64 (NMTEG).lnk');
end;

function DesktopWanted: Boolean;
begin
  Result := not NoDesktop;
end;

{ The new icon for our other shortcuts too: renamed ones on the desktop and the one that the player pinned to the taskbar. Only
  those that start our exe; everything else in them stays. }
procedure SetIcons(const Dir: String);
var
  Find: TFindRec;
  Shell, Link: Variant;
  Icon: String;
begin
  Icon := ExpandConstant('{app}\{#GameSub}\{#IconName}') + ',0';
  if FindFirst(AddBackslash(Dir) + '*.lnk', Find) then
  try
    Shell := CreateOleObject('WScript.Shell');
    repeat
      try
        Link := Shell.CreateShortcut(AddBackslash(Dir) + Find.Name);
        if (CompareText(Link.TargetPath, ExpandConstant('{app}\{#GameSub}\{#ExeName}')) = 0) and (CompareText(Link.IconLocation, Icon) <> 0) then
        begin
          Link.IconLocation := Icon;
          Link.Save;
          Log('New icon: ' + Find.Name);
        end;
      except
        Log('Icon of ' + Find.Name + ' not changed: ' + GetExceptionMessage);
      end;
    until not FindNext(Find);
  finally
    FindClose(Find);
  end;
end;

function RK(const Key: String): String;
begin
  if RegTest then
    Result := 'Software\NMTEGTest\' + Key
  else
    Result := Key;
end;

{ This patch is not on the computer yet: no program and no saved files in the game folder, no entry in the list of programs.
  Looked up before anything is changed. }
function IsFirstInstall: Boolean;
var
  Key: String;
begin
  Key := RK('SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{#OurAppKey}');
  Result := not Updating and not FileExists(AddBackslash(WizardDirValue) + '{#GameSub}\{#ExeName}') and not DirExists(AddBackslash(WizardDirValue) + '{#DataDir}\backup')
    and not RegKeyExists(HKCU, Key);
  if Result and not RegTest then
    Result := not RegKeyExists(HKLM32, Key) and not RegKeyExists(HKLM64, Key);
  Log('First install: ' + IntToStr(Ord(Result)));
end;

function GetSystemMetrics(Index: Integer): Integer;
external 'GetSystemMetrics@user32.dll stdcall';

function GetDriveType(Root: String): Cardinal;
external 'GetDriveTypeW@kernel32.dll stdcall';

function GetTickCount: DWORD;
external 'GetTickCount@kernel32.dll stdcall';

{ Zero Hour itself: its data archives. WindowZH.big is in every edition (Steam, EA App, Origin, First Decade, disc). }
function IsGameDir(const Dir: String): Boolean;
begin
  Result := (Dir <> '') and FileExists(AddBackslash(Dir) + 'INIZH.big') and
    (FileExists(AddBackslash(Dir) + 'WindowZH.big') or FileExists(AddBackslash(Dir) + 'BINKW32.DLL'));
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

{ Launchers register either the game folder itself, a folder above it, or a file inside it. }
procedure AddGameNear(Dir: String);
var
  Find: TFindRec;
begin
  StringChangeEx(Dir, '/', '\', True);
  Dir := RemoveBackslashUnlessRoot(RemoveQuotes(Trim(Dir)));
  if Length(Dir) < 4 then
    exit;
  if FileExists(Dir) then
    Dir := ExtractFileDir(Dir);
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

{ A small window for waits before the wizard shows anything itself; none in a test and with /VERYSILENT. }
function ShowWait(const Message: String): TSetupForm;
var
  Text: TNewStaticText;
begin
  Result := nil;
  if TestMode or (Pos('/verysilent', Lowercase(GetCmdTail)) > 0) then
    exit;
  Result := CreateCustomForm(ScaleX(380), ScaleY(70), False, False);
  Result.Caption := 'Generals NMTEG';
  Result.Position := poScreenCenter;
  Text := TNewStaticText.Create(Result);
  Text.Parent := Result;
  Text.Left := ScaleX(16);
  Text.Top := ScaleY(16);
  Text.Caption := CustomMessage(Message);
  LookWaitSize(Result);
  Result.Show;
  LookWait(Result, Text);
  Result.Update;
end;

{ TRUE: the file has exactly this content. It is read only once per run. }
function IsRight(const Name: String; Size: Integer; const Sum: String): Boolean;
var
  Here: Integer;
  I: Integer;
  Start: DWORD;
  Form: TSetupForm;
begin
  Result := FileSize(Name, Here) and (Here = Size);
  if not Result then
    exit;
  if LookedAt = nil then
  begin
    LookedAt := TStringList.Create;
    LookedRight := TStringList.Create;
  end;
  I := LookedAt.IndexOf(Name);
  if I >= 0 then
  begin
    Result := LookedRight[I] = '1';
    exit;
  end;
  Form := ShowWait('Looking');
  Start := GetTickCount;
  try
    Result := CompareText(GetSHA256OfFile(Name), Sum) = 0;
  except
    Result := False;
    Log(GetExceptionMessage);
  end;
  if Form <> nil then
    Form.Free;
  LookedAt.Add(Name);
  LookedRight.Add(IntToStr(Ord(Result)));
  Log('Read ' + Name + ' in ' + IntToStr(GetTickCount - Start) + ' ms, as expected: ' + IntToStr(Ord(Result)));
end;

#ifdef ContraDir
function ReadSameContra: Boolean;
var
  Mark: AnsiString;
begin
  Result := LoadStringFromFile(ExpandConstant('{app}\{#GameSub}\Contra\contra.ver'), Mark) and (Trim(String(Mark)) = '{#ContraVersion}');
end;

{ FALSE: this file of Contra is here already, from the same edition of the mod. Setup also asks before the installation starts,
  to add up the sizes; then the size of the file is enough. From PrepareToInstall on the content counts. }
function ContraWanted(const Name: String; Size: Integer; const Sum: String): Boolean;
var
  Path: String;
  Here: Integer;
begin
  Path := ExpandConstant('{app}\{#GameSub}\Contra\') + Name;
  if Prepared then
    Result := not (SameContra and IsRight(Path, Size, Sum))
  else
    Result := not (ReadSameContra and FileSize(Path, Here) and (Here = Size));
end;
#endif

{ Light setup: the first of the big files left out that is missing or different in the game folder; '' = all are right. }
function NeededProblem(const Dir: String): String;
begin
  Result := '';
#if IsNeeded(TexturesName)
  #emit NeededLine(TexturesName, TexturesBig)
#endif
#ifdef ContraDir
#sub EmitNeeded
  #define NeededName FindGetFileName(FindHandle)
  #if IsNeeded(NeededName)
    #emit NeededLine(GameSub + "\Contra\" + NeededName, AddBackslash(ContraDir) + NeededName)
  #endif
#endsub
#for {FindHandle = FindResult = FindFirst(AddBackslash(ContraDir) + "*.ctr", 0); FindResult; FindResult = FindNext(FindHandle)} EmitNeeded
#endif
end;

{ What this setup is going to write into the folder of Contra: archives and the mark contra.ver. }
function ContraToCopy: String;
begin
  Result := '';
#ifdef ContraDir
#sub EmitToCopy
  #define CopyName FindGetFileName(FindHandle)
  #if CopyName == "Contra4_Icons.ctr" && !IsNeeded(CopyName)
  Result := Result + '|{#GameSub}\Contra\{#CopyName}';
  #elif !IsNeeded(CopyName)
  if ContraWanted('{#CopyName}', {#Str(FileSize(AddBackslash(ContraDir) + CopyName))}, '{#GetSHA256OfFile(AddBackslash(ContraDir) + CopyName)}') then
    Result := Result + '|{#GameSub}\Contra\{#CopyName}';
  #endif
#endsub
#for {FindHandle = FindResult = FindFirst(AddBackslash(ContraDir) + "*.ctr", 0); FindResult; FindResult = FindNext(FindHandle)} EmitToCopy
  Result := Result + '|{#GameSub}\Contra\contra.ver';
#endif
end;

{ Library path from a libraryfolders.vdf line. New format:  "path"  "D:\\SteamLibrary"
  Old format (before 2021):  "1"  "D:\\SteamLibrary" }
function VdfPath(Line: String): String;
var
  Tok: array of String;
  P, N: Integer;
begin
  Result := '';
  SetArrayLength(Tok, 0);
  N := 0;
  while N < 2 do
  begin
    P := Pos('"', Line);
    if P = 0 then
      break;
    Delete(Line, 1, P);
    P := Pos('"', Line);
    if P = 0 then
      break;
    SetArrayLength(Tok, N + 1);
    Tok[N] := Copy(Line, 1, P - 1);
    Delete(Line, 1, P);
    N := N + 1;
  end;
  if N < 2 then
    exit;
  if (Lowercase(Tok[0]) = 'path') or ((StrToIntDef(Tok[0], -1) >= 0) and (Pos(':', Tok[1]) > 0)) then
  begin
    Result := Tok[1];
    StringChangeEx(Result, '\\', '\', True);
  end;
end;

procedure AddSteamLibraries(const VdfFile: String);
var
  Lines: TArrayOfString;
  Dir: String;
  I: Integer;
begin
  if LoadStringsFromFile(VdfFile, Lines) then
    for I := 0 to GetArrayLength(Lines) - 1 do
    begin
      Dir := VdfPath(Lines[I]);
      if Dir <> '' then
        AddGame(AddBackslash(Dir) + 'steamapps\common\' + GameFolder);
    end;
end;

{ Steam: the main folder and every library from libraryfolders.vdf (new and old place of the file). }
procedure FindInSteam;
var
  Steam: String;
begin
  Steam := ExpandConstant('{param:SteamRoot|}');
  if (Steam = '') and RegTest then
    RegQueryStringValue(HKCU, RK('Software\Valve\Steam'), 'SteamPath', Steam)
  else if Steam = '' then
    if not RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', Steam) then
      if not RegQueryStringValue(HKLM32, 'SOFTWARE\Valve\Steam', 'InstallPath', Steam) then
        if IsWin64 then
          RegQueryStringValue(HKLM64, 'SOFTWARE\Valve\Steam', 'InstallPath', Steam);
  if Steam = '' then
    exit;
  StringChangeEx(Steam, '/', '\', True);
  Steam := AddBackslash(Steam);
  AddGame(Steam + 'steamapps\common\' + GameFolder);
  AddSteamLibraries(Steam + 'steamapps\libraryfolders.vdf');
  AddSteamLibraries(Steam + 'config\libraryfolders.vdf');
end;

{ Every string value of the key may be a folder: the value names differ between the disc, EA App, Origin and collection editions. }
procedure FindInKey(Root: Integer; const Key: String);
var
  Names: TArrayOfString;
  Value: String;
  I: Integer;
begin
  if RegGetValueNames(Root, Key, Names) then
    for I := 0 to GetArrayLength(Names) - 1 do
      if RegQueryStringValue(Root, Key, Names[I], Value) and (Pos(':\', Value) > 0) then
      begin
        Value := RemoveQuotes(Trim(Value));
        if DirExists(Value) or FileExists(Value) then
          AddGameNear(Value);
      end;
end;

function IsGameName(const Name: String): Boolean;
var
  S: String;
begin
  S := Lowercase(Name);
  Result := (Pos('zero hour', S) > 0) or (Pos('zerohour', S) > 0) or (Pos('generals', S) > 0) or
    (Pos('command and conquer', S) > 0) or (Pos('command & conquer', S) > 0) or (Pos('first decade', S) > 0) or
    (Pos('ultimate collection', S) > 0);
end;

procedure FindInSubkeys(Root: Integer; const Key: String; All: Boolean);
var
  Names: TArrayOfString;
  I: Integer;
begin
  if RegGetSubkeyNames(Root, Key, Names) then
    for I := 0 to GetArrayLength(Names) - 1 do
      if All or IsGameName(Names[I]) then
        FindInKey(Root, Key + '\' + Names[I]);
end;

procedure FindInUninstall(Root: Integer);
var
  Names: TArrayOfString;
  Key, Name, Dir: String;
  I: Integer;
begin
  Key := RK('SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall');
  if RegGetSubkeyNames(Root, Key, Names) then
    for I := 0 to GetArrayLength(Names) - 1 do
      if RegQueryStringValue(Root, Key + '\' + Names[I], 'DisplayName', Name) and IsGameName(Name) then
      begin
        if RegQueryStringValue(Root, Key + '\' + Names[I], 'InstallLocation', Dir) then
          AddGameNear(Dir);
        if RegQueryStringValue(Root, Key + '\' + Names[I], 'DisplayIcon', Dir) then
        begin
          if Pos(',', Dir) > 0 then
            Dir := Copy(Dir, 1, Pos(',', Dir) - 1);
          AddGameNear(Dir);
        end;
      end;
end;

{ EA App / Origin / retail / The First Decade write their keys under these roots (32-bit view mostly). }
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
  if RegTest then
  begin
    SetArrayLength(Roots, 1);
    Roots[0] := HKCU;
  end;
  for I := 0 to GetArrayLength(Roots) - 1 do
  begin
    FindInSubkeys(Roots[I], RK('SOFTWARE\Electronic Arts\EA Games'), False);
    FindInSubkeys(Roots[I], RK('SOFTWARE\Electronic Arts'), False);
    FindInSubkeys(Roots[I], RK('SOFTWARE\EA Games'), False);
    FindInSubkeys(Roots[I], RK('SOFTWARE\Origin Games'), True);   { subkeys are offer ids, not names }
    FindInUninstall(Roots[I]);
  end;
  if RegTest then
    exit;
  { usual folders of EA App and Origin }
  AddGameNear(ExpandConstant('{commonpf64}\EA Games'));
  AddGameNear(ExpandConstant('{commonpf32}\EA Games'));
  AddGameNear(ExpandConstant('{commonpf32}\Origin Games'));
  AddGameNear(ExpandConstant('{commonpf32}\EA Games\Command & Conquer The First Decade'));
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
    if ExpandConstant('{param:ScanRoot|}') <> '' then
      Level.Add(ExpandConstant('{param:ScanRoot|}'))
    else if not TestMode then
      for I := 0 to 25 do
      begin
        Drive := Chr(Ord('A') + I) + ':\';
        if GetDriveType(Drive) = DRIVE_FIXED then
          Level.Add(Drive);
      end;
    if not WizardSilent then
      Form := ShowWait('Searching');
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

{ /GameDir= wins; /ScanOnly=1 skips Steam and registry (tests with made-up folders); /NoDriveScan=1 skips the drive scan. }
procedure FindGames;
var
  I: Integer;
begin
  Games := TStringList.Create;
  AddGame(ExpandConstant('{param:GameDir|}'));
  if Games.Count = 0 then
  begin
    if not TestMode then
      AddGame(ExpandConstant('{src}'));
    if ExpandConstant('{param:ScanOnly|0}') <> '1' then
    begin
      FindInSteam;
      FindInRegistry;
    end;
    if (Games.Count = 0) and (ExpandConstant('{param:NoDriveScan|0}') <> '1') then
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
  if (Result = '') and TestMode then
  begin
    Result := ExpandConstant('{param:GameDir|}');
    if Result = '' then
      Result := ExpandConstant('{tmp}\nmteg_test_nogame');
  end
  else if Result = '' then
    Result := ExpandConstant('{sd}\');
end;

function FolderWarning(const Dir: String; var NoGame: Boolean): String; forward;

function InitializeSetup: Boolean;
var
  Code: Integer;
  NoGame: Boolean;
begin
  Result := True;
  if Updating then
  begin
    { the game has just started this setup and is on its way out }
    Code := 0;
    while CheckForMutexes('{#GameMutex}') and (Code < 240) do
    begin
      Sleep(250);
      Code := Code + 1;
    end;
    Log('Update: waited ' + IntToStr(Code * 250) + ' ms for the game');
    Sleep(500);
  end;
  if ExpandConstant('{param:CheckFolder|}') <> '' then
  begin
    SaveStringsToUTF8File(ExpandConstant('{param:CheckFolder|}'), [FolderWarning(ExpandConstant('{param:GameDir|}'), NoGame)], False);
    Result := False;
    exit;
  end;
  FindGames;
  if ExpandConstant('{param:FindOnly|}') <> '' then
  begin
    SaveStringToFile(ExpandConstant('{param:FindOnly|}'), Games.Text, False);
    Result := False;
    exit;
  end;
  if (FoundDir = '') and not WizardSilent then
    case LookMsgBox(CustomMessage('NotFound'), mbConfirmation, MB_YESNOCANCEL) of
      IDYES:
        begin
          ShellExec('open', SteamUrl, '', '', SW_SHOWNORMAL, ewNoWait, Code);
          Result := False;
        end;
      IDCANCEL:
        Result := False;
    end;
end;

{ Old 32-bit NMTEG Patch: its Inno uninstall entry (HKCU for a normal install, HKLM after an administrator install). }
function FindOldPatch: String;
var
  Key, S: String;
  Roots: array of Integer;
  I: Integer;
begin
  Result := '';
  Key := RK('SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{#OldAppKey}');
  SetArrayLength(Roots, 3);
  Roots[0] := HKCU;
  Roots[1] := HKLM32;
  Roots[2] := HKLM64;
  if RegTest then
    SetArrayLength(Roots, 1);
  for I := 0 to GetArrayLength(Roots) - 1 do
    if RegQueryStringValue(Roots[I], Key, 'UninstallString', S) then
    begin
      S := RemoveQuotes(Trim(S));
      if FileExists(S) then
      begin
        Result := S;
        exit;
      end;
    end;
end;

{ Runs the old uninstaller silently and waits until it is gone (the Inno uninstaller hands over to a copy in TEMP). }
function RemoveOldPatch: Boolean;
var
  Code: Integer;
  Start: DWORD;
begin
  Result := False;
  if not Exec(OldUninstaller, '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_HIDE, ewWaitUntilTerminated, Code) then
    exit;
  Start := GetTickCount;
  while FileExists(OldUninstaller) and (GetTickCount - Start < 60000) do
    Sleep(250);
  Result := not FileExists(OldUninstaller);
  Log('Old NMTEG Patch removal: ' + IntToStr(Code) + ', gone: ' + IntToStr(Ord(Result)));
end;

procedure InitializeWizard;
var
  I: Integer;
begin
  OldUninstaller := FindOldPatch;
  if OldUninstaller <> '' then
  begin
    OldPage := CreateInputOptionPage(wpWelcome, CustomMessage('OldTitle'), CustomMessage('OldSub'), CustomMessage('OldText'), False, False);
    OldPage.Add(CustomMessage('OldRemove'));
    OldPage.Values[0] := ExpandConstant('{param:KeepOld|0}') <> '1';
  end;
  if Games.Count < 2 then
    exit;
  GamePage := CreateInputOptionPage(wpWelcome, CustomMessage('PickTitle'), CustomMessage('PickSub'), CustomMessage('PickText'), True, True);
  for I := 0 to Games.Count - 1 do
    GamePage.Add(Games[I]);
  GamePage.Add(CustomMessage('Other'));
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

{ The base game Generals, looked for as the game does it: below the game folder, at the registry path, beside the game
  folder and one level higher. }
function HasBase(const Dir: String): Boolean;
begin
  Result := (Dir <> '') and FileExists(AddBackslash(Dir) + 'W3D.big') and FileExists(AddBackslash(Dir) + 'INI.big') and
    FileExists(AddBackslash(Dir) + 'Textures.big') and FileExists(AddBackslash(Dir) + 'Terrain.big');
end;

function BaseBelow(const Parent: String): Boolean;
var
  Find: TFindRec;
begin
  Result := False;
  if (Parent <> '') and FindFirst(AddBackslash(Parent) + '*', Find) then
  try
    repeat
      if (Find.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0) and (Find.Name <> '.') and (Find.Name <> '..') then
        Result := HasBase(AddBackslash(Parent) + Find.Name);
    until Result or not FindNext(Find);
  finally
    FindClose(Find);
  end;
end;

function FindBase(const GameDir: String): Boolean;
var
  Dir, Up: String;
begin
  Dir := RemoveBackslashUnlessRoot(GameDir);
  Up := ExtractFileDir(Dir);
  Result := HasBase(Dir) or BaseBelow(Dir) or BaseBelow(Up);
  if not Result and (ExtractFileDir(Up) <> Up) then
    Result := BaseBelow(ExtractFileDir(Up));
  if not Result and RegQueryStringValue(HKCU, RK(BaseRegKey), 'InstallPath', Dir) then
    Result := HasBase(Dir);
  if not Result and not RegTest and RegQueryStringValue(HKLM32, BaseRegKey, 'InstallPath', Dir) then
    Result := HasBase(Dir);
end;

{ ---- signs of another mod in the game folder ----
  Only rules of the game count: a control bar, a language, sounds, maps or textures do no harm. A clean game of any edition has
  no such loose file and no such archive of another name. When something cannot be read, nothing is said. }
function OneOf(const Name, List: String): Boolean;
begin
  Result := Pos('|' + Lowercase(Name) + '|', '|' + List + '|') > 0;
end;

{ EnglishZH.big, AudioGermanZH.big, INI.big and so on: the archives of Generals and Zero Hour from Steam, EA and the discs; and ours. }
function IsKnownArchive(Name: String): Boolean;
var
  Languages: String;
begin
  Name := Lowercase(Name);
  Result := OneOf(Name, '!zh_hd_textures.big|00russianzh.big') or (Pos('!contra', Name) = 1);
  if Result then
    exit;
  Name := ChangeFileExt(Name, '');
  if (Length(Name) > 2) and (Copy(Name, Length(Name) - 1, 2) = 'zh') then
    Name := Copy(Name, 1, Length(Name) - 2);
  Languages := 'english|german|german2|french|spanish|italian|polish|korean|chinese|brazilian|russian|japanese';
  Result := OneOf(Name, 'audio|gensec|ini|maps|music|patch|patchdata|patchini|patchwindow|shaders|speech|terrain|textures|w3d|window|' + Languages);
  if not Result and (Pos('audio', Name) = 1) then
    Result := OneOf(Copy(Name, 6, 99), Languages);
  if not Result and (Pos('speech', Name) = 1) then
    Result := OneOf(Copy(Name, 7, 99), Languages);
  if not Result and (Pos('w3d', Name) = 1) then
    Result := OneOf(Copy(Name, 4, 99), Languages);
end;

const
  RuleFiles = 'object.ini|weapon.ini|armor.ini|locomotor.ini|science.ini|specialpower.ini|playertemplate.ini|upgrade.ini|objectcreationlist.ini';

{ The list of contents of a .big archive names rules of the game. }
function HoldsRules(const FileName: String): Boolean;
var
  F: TFileStream;
  Head: AnsiString;
  Names, Rest: String;
  Size, I: Integer;
begin
  Result := False;
  try
    F := TFileStream.Create(FileName, fmOpenRead or fmShareDenyNone);
    try
      SetLength(Head, 16);
      if (F.Read(Head, 16) <> 16) or (Copy(Head, 1, 3) <> 'BIG') then
        exit;
      { length of the list }
      Size := Ord(Head[13]) * 16777216 + Ord(Head[14]) * 65536 + Ord(Head[15]) * 256 + Ord(Head[16]);
      if (Size < 16) or (Size > 8388608) then
        Size := 8388608;
      if Size > F.Size then
        Size := F.Size;
      Size := Size - 16;
      if Size <= 0 then
        exit;
      SetLength(Head, Size);
      Size := F.Read(Head, Size);
      SetLength(Head, Size);
    finally
      F.Free;
    end;
  except
    Log('Not read: ' + FileName);
    exit;
  end;
  Names := Lowercase(String(Head));
  StringChangeEx(Names, '/', '\', True);
  Result := Pos('data\ini\object\', Names) > 0;
  Rest := RuleFiles + '|';
  while not Result and (Rest <> '') do
  begin
    I := Pos('|', Rest);
    Result := (Pos('data\ini\' + Copy(Rest, 1, I - 1) + #0, Names) > 0) or (Pos('data\ini\default\' + Copy(Rest, 1, I - 1) + #0, Names) > 0);
    Rest := Copy(Rest, I + 1, Length(Rest));
  end;
end;

{ The first .ini file in this folder or below. }
function FirstIni(const Dir: String; Depth: Integer): String;
var
  Find: TFindRec;
begin
  Result := '';
  if FindFirst(AddBackslash(Dir) + '*', Find) then
  try
    repeat
      if Find.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0 then
      begin
        if CompareText(ExtractFileExt(Find.Name), '.ini') = 0 then
          Result := AddBackslash(Dir) + Find.Name;
      end
      else if (Find.Name <> '.') and (Find.Name <> '..') and (Depth > 0) then
        Result := FirstIni(AddBackslash(Dir) + Find.Name, Depth - 1);
    until (Result <> '') or not FindNext(Find);
  finally
    FindClose(Find);
  end;
end;

{ The game opens every *.big in its folder and below, so all of them are looked at. IniZH: size of the INIZH.big in use; a copy
  of it under another name brings nothing new. }
function FindOtherArchive(const Dir: String; Depth, IniZH: Integer): String;
var
  Find: TFindRec;
begin
  Result := '';
  if FindFirst(AddBackslash(Dir) + '*', Find) then
  try
    repeat
      if Find.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0 then
      begin
        if (CompareText(ExtractFileExt(Find.Name), '.big') = 0) and not IsKnownArchive(Find.Name) and
           not ((Pos('inizh', Lowercase(Find.Name)) > 0) and (Integer(Find.SizeLow) = IniZH)) and HoldsRules(AddBackslash(Dir) + Find.Name) then
          Result := AddBackslash(Dir) + Find.Name;
      end
      else if (Find.Name <> '.') and (Find.Name <> '..') and (Depth > 0) and (CompareText(Find.Name, '{#GameSub}') <> 0) then
        Result := FindOtherArchive(AddBackslash(Dir) + Find.Name, Depth - 1, IniZH);
    until (Result <> '') or not FindNext(Find);
  finally
    FindClose(Find);
  end;
end;

{ For a folder without INIZH.big: the same file under another name, such as INIZH.big.bak. }
function FindRenamedIniZH(const Dir: String): String;
var
  Find: TFindRec;
begin
  Result := '';
  if FindFirst(AddBackslash(Dir) + '*INIZH*', Find) then
  try
    repeat
      if (Find.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0) and (Find.SizeHigh = 0) and (Find.SizeLow > 10485760) and (Find.SizeLow < 104857600) then
        Result := Find.Name;
    until (Result <> '') or not FindNext(Find);
  finally
    FindClose(Find);
  end;
end;

{ '' when nothing speaks for another mod, otherwise the file that does. A backup such as INIZH.big.bak beside the INIZH.big in
  use says nothing: the game does not open it. }
function OtherModIn(Dir: String): String;
var
  Names, Name: String;
  I, IniZH: Integer;
begin
  Dir := RemoveBackslashUnlessRoot(Dir);
  Result := FirstIni(Dir + '\Data\INI\Object', 6);
  Names := RuleFiles + '|';
  while (Result = '') and (Names <> '') do
  begin
    I := Pos('|', Names);
    Name := Copy(Names, 1, I - 1);
    Names := Copy(Names, I + 1, Length(Names));
    if FileExists(Dir + '\Data\INI\' + Name) then
      Result := Dir + '\Data\INI\' + Name
    else if FileExists(Dir + '\Data\INI\Default\' + Name) then
      Result := Dir + '\Data\INI\Default\' + Name;
  end;
  if not FileSize(Dir + '\INIZH.big', IniZH) then
    IniZH := -1;
  if Result = '' then
    Result := FindOtherArchive(Dir, 6, IniZH);
  if Result <> '' then
    Result := Copy(Result, Length(Dir) + 2, Length(Result));
end;

{ What the player is told about this folder; '' when nothing. NoGame: it cannot be used at all. }
function FolderWarning(const Dir: String; var NoGame: Boolean): String;
var
  Name: String;
begin
  Result := '';
  NoGame := not IsGameDir(Dir);
  if not NoGame then
  begin
    Name := OtherModIn(Dir);
    if Name <> '' then
      Result := FmtMessage(CustomMessage('OtherMod'), [Name]);
    exit;
  end;
  if FileExists(AddBackslash(Dir) + 'WindowZH.big') and not FileExists(AddBackslash(Dir) + 'INIZH.big') then
  begin
    Result := CustomMessage('NoIniZH');
    Name := FindRenamedIniZH(Dir);
    if Name <> '' then
      Result := Result + #13#10#13#10 + FmtMessage(CustomMessage('IniZHNamed'), [Name]);
  end
  else
    Result := CustomMessage('NoGameHere');
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Code: Integer;
  Warning: String;
  NoGame: Boolean;
begin
  Result := True;
  if WizardSilent then
    exit;
  if (GamePage <> nil) and (CurPageID = GamePage.ID) and (GamePage.SelectedValueIndex < Games.Count) then
    WizardForm.DirEdit.Text := Games[GamePage.SelectedValueIndex];
  if (CurPageID = wpSelectDir) and not IsGameDir(WizardDirValue) then
  begin
    LookMsgBox(FolderWarning(WizardDirValue, NoGame), mbError, MB_OK);
    Result := False;
  end;
  { also when the folder was found without the player; asked once for each folder }
  if (CurPageID = wpReady) and IsGameDir(WizardDirValue) and (CompareText(AcceptedDir, WizardDirValue) <> 0) and
     (ExpandConstant('{param:OtherModAccepted|0}') <> '1') then
  begin
    Warning := FolderWarning(WizardDirValue, NoGame);
    if Warning <> '' then
    begin
      Log('Another mod: ' + Warning);
      if LookMsgBox(Warning, mbConfirmation, MB_YESNO or MB_DEFBUTTON2) <> IDYES then
      begin
        Result := False;
        exit;
      end;
    end;
    AcceptedDir := WizardDirValue;
  end;
  if (CurPageID = wpReady) and IsGameDir(WizardDirValue) and not FindBase(WizardDirValue) then
    if LookMsgBox(CustomMessage('NeedGenerals'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) <> IDYES then
    begin
      Result := False;
      exit;
    end;
  { Steam lets every user write to its games, other launchers usually do not. }
  if (CurPageID = wpReady) and not IsAdmin and IsGameDir(WizardDirValue) and not CanWrite(WizardDirValue) then
  begin
    Result := False;
    if TestMode then
    begin
      LookMsgBox(CustomMessage('TestAdmin'), mbError, MB_OK);
      exit;
    end;
    if LookMsgBox(CustomMessage('Protected'), mbInformation, MB_OKCANCEL) <> IDOK then
      exit;
    if ShellExec('runas', ExpandConstant('{srcexe}'), '/GameDir="' + WizardDirValue + '" /OtherModAccepted=1 /LANG=' + ActiveLanguage, '', SW_SHOWNORMAL, ewNoWait, Code) then
    begin
      Restarting := True;
      WizardForm.Close;
    end
    else
      LookMsgBox(FmtMessage(CustomMessage('NoAdmin'), [IntToStr(Code)]), mbError, MB_OK);
  end;
end;

{ ---- backup of replaced files ---- }
function GameRoot: String;
begin
  Result := ExpandConstant('{app}\');
end;

function BackupDir: String;
begin
  Result := GameRoot + '{#DataDir}\backup\';
end;

function SplitNames(const List: String): TStringList;
var
  Rest: String;
begin
  Result := TStringList.Create;
  Rest := List + '|';
  while Pos('|', Rest) > 0 do
  begin
    if Pos('|', Rest) > 1 then
      Result.Add(Copy(Rest, 1, Pos('|', Rest) - 1));
    Delete(Rest, 1, Pos('|', Rest));
  end;
end;

{ Puts back everything SaveAll moved in this run (last first) and removes what this run created. }
procedure UndoAll;
var
  I: Integer;
  Target: String;
begin
  if MovedNames = nil then
    exit;
  for I := MovedNames.Count - 1 downto 0 do
  begin
    Target := GameRoot + MovedNames[I];
    if FileExists(Target) then
      DeleteFile(Target);
    if MovedTo[I] <> '' then
    begin
      if RenameFile(MovedTo[I], Target) then
        Log('Put back ' + MovedNames[I])
      else
        LookSuppressibleMsgBox(FmtMessage(CustomMessage('UndoFail'), [Target, MovedTo[I]]), mbError, MB_OK, IDOK);
    end;
  end;
  for I := 0 to MarksMade.Count - 1 do
    DeleteFile(MarksMade[I]);
  MovedNames.Clear;
  MovedTo.Clear;
  MarksMade.Clear;
  DelTree(BackupDir + 'run', True, True, True);
  { only empty folders go }
  RemoveDir(GameRoot + '{#GameSub}\Contra');
  RemoveDir(BackupDir + '{#GameSub}');
  RemoveDir(BackupDir);
  RemoveDir(GameRoot + '{#GameSub}');
end;

{ Before the first file is copied: move every file this setup replaces out of the way and check it. The first install
  moves into backup\ (the original, used by uninstall; "<name>.none" = there was no file); a reinstall or update keeps that
  first copy, so our own file is never taken for the original, and moves the current file into backup\run\ (only for the undo).
  The same for what is copied of Contra: Contra4_Icons.ctr holds game data and must always be the one of the program beside it.
  Returns '' or the name that failed; on a failure everything is already put back. }
function SaveAll: String;
var
  Names: TStringList;
  I: Integer;
  Name, Target, Saved: String;
  Before, After: Int64;
  Ok: Boolean;
begin
  Result := '';
  if MovedNames = nil then
  begin
    MovedNames := TStringList.Create;
    MovedTo := TStringList.Create;
    MarksMade := TStringList.Create;
  end;
  Name := KeptFiles;
  if NotSaved <> '' then
    StringChangeEx(Name, NotSaved, '', True);
  Names := SplitNames(Name + ContraToCopy);
  try
    for I := 0 to Names.Count - 1 do
    begin
      Name := Names[I];
      Target := GameRoot + Name;
      if (Pos('{#GameSub}\Contra\', Name) = 1) or FileExists(BackupDir + Name) or FileExists(BackupDir + Name + '.none') then
        Saved := BackupDir + 'run\' + Name
      else
        Saved := BackupDir + Name;
      Ok := not DirExists(Target);
      if Ok and FileExists(Target) then
      begin
        Ok := FileSize64(Target, Before);
        if Ok then
          Ok := ForceDirectories(ExtractFileDir(Saved));
        if Ok and FileExists(Saved) then
          Ok := DeleteFile(Saved);
        if Ok then
          Ok := RenameFile(Target, Saved);
        if Ok then
        begin
          MovedNames.Add(Name);
          MovedTo.Add(Saved);
          Ok := not FileExists(Target);
          if Ok then
            Ok := FileSize64(Saved, After);
          if Ok then
            Ok := After = Before;
        end;
        if Ok then
          Log('Saved ' + Name + ' -> ' + Saved);
      end
      else if Ok then
      begin
        MovedNames.Add(Name);
        MovedTo.Add('');
        if Saved = BackupDir + Name then
        begin
          Ok := ForceDirectories(ExtractFileDir(Saved));
          if Ok then
            Ok := SaveStringToFile(Saved + '.none', '', False);
          if Ok then
            Ok := FileExists(Saved + '.none');
          if Ok then
            MarksMade.Add(Saved + '.none');
        end;
      end;
      if not Ok then
      begin
        Result := Name;
        break;
      end;
    end;
  finally
    Names.Free;
  end;
  if Result <> '' then
  begin
    Log('Saving ' + Result + ' failed: putting everything back, nothing is copied');
    UndoAll;
  end;
end;

{ A setup that was ended by force (power cut, Task Manager) could not put back what it had moved into backup\run. }
procedure FinishOldUndo;
var
  Names: TStringList;
  I: Integer;
begin
  if not DirExists(BackupDir + 'run') then
    exit;
  Names := SplitNames(KeptFiles + '|' + ContraFiles);
  try
    for I := 0 to Names.Count - 1 do
      if FileExists(BackupDir + 'run\' + Names[I]) and not FileExists(GameRoot + Names[I]) then
        Log('An earlier setup did not finish, put back ' + Names[I] + ': ' + IntToStr(Ord(RenameFile(BackupDir + 'run\' + Names[I], GameRoot + Names[I]))));
  finally
    Names.Free;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Failed: String;
begin
  Result := '';
  if not IsGameDir(WizardDirValue) then
  begin
    Result := FmtMessage(CustomMessage('NoGameAt'), [WizardDirValue]);
    exit;
  end;
  if not CanWrite(WizardDirValue) then
  begin
    if TestMode then
      Result := CustomMessage('TestAdmin')
    else
      Result := CustomMessage('NoWrite');
    exit;
  end;
  LookAtDesktop;
  FirstInstall := IsFirstInstall;
  Prepared := True;
  FinishOldUndo;
#ifdef ContraDir
  SameContra := ReadSameContra;
#endif
  Failed := NeededProblem(GameRoot);
  if Failed <> '' then
  begin
    if Updating then
      Result := FmtMessage(CustomMessage('NeedFullUpdate'), [Failed])
    else
      Result := FmtMessage(CustomMessage('NeedFull'), [Failed]);
    Log('Light setup refused, nothing was changed: ' + Failed);
    exit;
  end;
  { old patch first, so that its files are gone before Missing() and SaveAll look at the folder }
  if (OldPage <> nil) and OldPage.Values[0] then
    if not RemoveOldPatch then
      LookSuppressibleMsgBox(CustomMessage('OldFail'), mbInformation, MB_OK, IDOK);
  Failed := SaveAll;
  if Failed <> '' then
    Result := FmtMessage(CustomMessage('BackupFail'), [Failed]);
end;

function Missing(const Name: String): Boolean;
begin
  Result := not FileExists(ExpandConstant('{app}\') + Name);
end;

{ The game picks low graphics on modern hardware by itself, so new players get proper defaults. }
function UserDataDir: String;
var
  Leaf: String;
begin
  if not RegQueryStringValue(HKLM32, GameRegKey, 'UserDataLeafName', Leaf) or (Leaf = '') then
    Leaf := 'Command and Conquer Generals Zero Hour Data';
  Result := AddBackslash(TestPlace('TestDocs', '{userdocs}')) + Leaf;
end;

procedure WriteDefaultOptions;
var
  Dir: String;
begin
  Dir := UserDataDir;
  { same three keys, ASCII with CRLF, as the game writes; Resolution = current size of the primary monitor (setup is DPI aware) }
  if FileExists(Dir + '\Options.ini') or not ForceDirectories(Dir) then
    exit;
  SaveStringToFile(Dir + '\Options.ini',
    'IdealStaticGameLOD = High' + #13#10 +
    'Resolution = ' + IntToStr(GetSystemMetrics(0)) + ' ' + IntToStr(GetSystemMetrics(1)) + #13#10 +
    'StaticGameLOD = High' + #13#10, False);
end;

{ Sets one line in an existing Options.ini, every other byte of the file stays. Add: the line is added when it is missing. }
procedure SetOption(const Key, Value: String; const Add: Boolean);
var
  Name, Line, Eol: String;
  Rest, Part, Text, Old: AnsiString;
  P: Integer;
  Found: Boolean;
begin
  Name := UserDataDir + '\Options.ini';
  if not LoadStringFromFile(Name, Rest) then
    exit;
  Old := Rest;
  Text := '';
  Found := False;
  while Length(Rest) > 0 do
  begin
    P := Pos(#10, Rest);
    if P = 0 then
      P := Length(Rest);
    Part := Copy(Rest, 1, P);
    Delete(Rest, 1, P);
    Line := String(Part);
    P := Pos('=', Line);
    if (P > 0) and (Lowercase(Trim(Copy(Line, 1, P - 1))) = Lowercase(Key)) then
    begin
      Eol := '';
      if Pos(#13, Line) > 0 then Eol := #13;
      if Pos(#10, Line) > 0 then Eol := Eol + #10;
      Part := AnsiString(Key + ' = ' + Value + Eol);
      Found := True;
    end;
    Text := Text + Part;
  end;
  if not Found then
  begin
    if not Add then
      exit;
    if (Length(Text) > 0) and (Text[Length(Text)] <> #10) then
      Text := Text + #13#10;
    Text := Text + AnsiString(Key + ' = ' + Value) + #13#10;
  end;
  if (Text <> Old) and not SaveStringToFile(Name, Text, False) then
    Log('Could not write ' + Key + ' into ' + Name);
end;

{ Tick box "wasd". Without the tick a line that is there becomes "no", and nothing is added. }
procedure SetCameraWasd(const Enable: Boolean);
begin
  if Enable then
    SetOption('CameraWASD', 'yes', True)
  else
    SetOption('CameraWASD', 'no', False);
end;

{ First install: an Options.ini of the old game often has a small size, so it gets the current size of the primary monitor. }
procedure SetScreenSize;
var
  Width, Height: Integer;
begin
  Width := GetSystemMetrics(0);
  Height := GetSystemMetrics(1);
  Log('Screen: ' + IntToStr(Width) + ' x ' + IntToStr(Height));
  if (Width >= 800) and (Width <= 16384) and (Height >= 600) and (Height <= 16384) then
    SetOption('Resolution', IntToStr(Width) + ' ' + IntToStr(Height), True);
end;

{ After an update the game opens again. A setup with administrator rights leaves that to Explorer: the game must not get them. }
procedure ReopenGame;
var
  Code: Integer;
  Exe, Link: String;
begin
  Exe := ExpandConstant('{app}\{#GameSub}\{#ExeName}');
  if not FileExists(Exe) then
    exit;
  Link := ProgramsDir('') + '\' + CustomMessage('Shortcut') + '.lnk';
  if TestMode then
    Log('Update: would open the game again, admin ' + IntToStr(Ord(IsAdmin)) + ', shortcut there ' + IntToStr(Ord(FileExists(Link))))
  else if not IsAdmin then
    Exec(Exe, '-useCwd', ExpandConstant('{app}'), SW_SHOWNORMAL, ewNoWait, Code)
  else if FileExists(Link) then
    Exec(ExpandConstant('{win}\explorer.exe'), '"' + Link + '"', '', SW_SHOWNORMAL, ewNoWait, Code);
end;

{ A setup that was ended by force (power cut, Task Manager) leaves its unfinished copies is-*.tmp, of Contra up to 900 MB. }
procedure RemoveUnfinished;
begin
  DelTree(GameRoot + 'is-*.tmp', False, True, False);
  DelTree(GameRoot + 'Data\Movies\is-*.tmp', False, True, False);
  DelTree(GameRoot + '{#GameSub}\is-*.tmp', False, True, False);
  DelTree(GameRoot + '{#GameSub}\Contra\is-*.tmp', False, True, False);
end;

{ see nmteg-language.iss }
procedure WriteLanguages; forward;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Names: TStringList;
  I: Integer;
begin
  if CurStep = ssInstall then
  begin
    CopyStarted := True;
    RemoveUnfinished;
  end;
  if (CurStep = ssDone) and Updating then
    ReopenGame;
  if CurStep = ssPostInstall then
  begin
    { all files are copied: the moved originals stay in backup\, the undo copies of a reinstall go }
    CopyDone := True;
    Names := SplitNames(KeptFiles);
    try
      for I := 0 to Names.Count - 1 do
        if not FileExists(GameRoot + Names[I]) then
          Log('Warning: missing after copy: ' + Names[I]);
    finally
      Names.Free;
    end;
    { an antivirus may still look at a file that was just moved: a few more tries }
    I := 0;
    while not DelTree(BackupDir + 'run', True, True, True) and DirExists(BackupDir + 'run') and (I < 10) do
    begin
      I := I + 1;
      Sleep(300);
    end;
    try
      SetIcons(DesktopDir(''));
      SetIcons(TestPlace('TestPins', '{userappdata}\Microsoft\Internet Explorer\Quick Launch\User Pinned\TaskBar'));
    except
      Log('Shortcuts not looked at: ' + GetExceptionMessage);
    end;
    WriteDefaultOptions;
    if FirstInstall then
      SetScreenSize;
    if not Updating then
      SetCameraWasd(WizardIsTaskSelected('wasd'));
    if FirstInstall then
      WriteLanguages;
    if Pos('\steamapps\', Lowercase(ExpandConstant('{app}\'))) > 0 then
    begin
      if not RegKeyExists(HKLM32, GameRegKey) and not TestMode then
        LookSuppressibleMsgBox(CustomMessage('SteamOnce'), mbInformation, MB_OK, IDOK);
    end;
    Log('Base game Generals found: ' + IntToStr(Ord(FindBase(ExpandConstant('{app}')))));
  end;
end;

{ Copying failed or was cancelled after SaveAll: Inno has rolled back its own files; now the moved files go back. }
procedure DeinitializeSetup;
begin
  LookEnding := True;
  if (MovedNames <> nil) and (MovedNames.Count > 0) and not CopyDone then
  begin
    Log('Setup did not finish (copy started: ' + IntToStr(Ord(CopyStarted)) + '): putting the moved files back');
    UndoAll;
    LookSuppressibleMsgBox(CustomMessage('CopyFail'), mbError, MB_OK, IDOK);
  end;
#ifdef Needed
  { the game knows that it had started this light setup: it offers the full one now }
  if Updating and Prepared and not CopyDone then
    ReopenGame;
#endif
end;

{ Uninstall: Inno has removed our files; now the saved originals go back, then the backup folder is removed. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Names: TStringList;
  I: Integer;
  Target, Saved, Rest: String;
  AllBack: Boolean;
begin
  if CurUninstallStep <> usPostUninstall then
    exit;
  Names := TStringList.Create;
  AllBack := True;
  try
    Rest := KeptFiles + '|';
    while Pos('|', Rest) > 0 do
    begin
      Names.Add(Copy(Rest, 1, Pos('|', Rest) - 1));
      Delete(Rest, 1, Pos('|', Rest));
    end;
    for I := 0 to Names.Count - 1 do
    begin
      Target := ExpandConstant('{app}\') + Names[I];
      Saved := BackupDir + Names[I];
      if FileExists(Saved) then
      begin
        if FileExists(Target) then
          DeleteFile(Target);
        if RenameFile(Saved, Target) or FileCopy(Saved, Target, False) then
        begin
          DeleteFile(Saved);
          Log('Restored original ' + Names[I]);
        end
        else
        begin
          AllBack := False;
          LookSuppressibleMsgBox(FmtMessage(CustomMessage('RestoreFail'), [Target, Saved]), mbError, MB_OK, IDOK);
        end;
      end;
      DeleteFile(Saved + '.none');
    end;
  finally
    Names.Free;
  end;
  if AllBack then
  begin
    DelTree(ExpandConstant('{app}\{#DataDir}\backup'), True, True, True);
    RemoveDir(ExpandConstant('{app}\{#DataDir}'));
  end;
end;

#include "nmteg-look-pages.iss"
#include "nmteg-language.iss"
