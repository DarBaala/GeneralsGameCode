@echo off
rem Builds the setups at low priority (2 LZMA threads, set in the script).
rem   build.cmd "<64-bit game exe>" <version> [output name] [nocontra]
rem With an output name (tests): one full setup of that name. Without: everything a release needs, in out\ :
rem   NMTEG-ZH64-Setup-<version>.exe   the full setup, for new players and as the way out when the light one does not suit
rem   NMTEG-ZH64-Update-<version>.exe  the light setup without the big files that are the same as in the last published release
rem                                    (released-files.txt beside this script; without that list no light setup is made)
rem   update.txt                       what the games read; released-files.txt: the list for the next release, see release_files.ps1
rem Refuses to run while C:\zh64\WINDOW_RUN exists (the user is playing).
setlocal
if exist "C:\zh64\WINDOW_RUN" ( echo WINDOW_RUN exists: not compiling. & exit /b 9 )
if "%~1"=="" ( echo usage: build.cmd "<game exe>" ^<version^> [output name] & exit /b 2 )
set "VER=%~2"
if "%VER%"=="" ( echo give the version & exit /b 2 )
findstr /c:"NMTEG_VERSION \"%VER%\"" "%~dp0..\..\Core\GameEngine\Include\Common\NmtegVersion.h" >nul || ( echo the game says another version, see NmtegVersion.h & exit /b 4 )
set "ROOMS=C:\zh64\release\rooms-pkg"
for %%F in (NMTEGRooms.exe EOSSDK-Win64-Shipping.dll NMTEGRooms.ini EOS_THIRD_PARTY.txt) do if not exist "%ROOMS%\%%F" ( echo missing %ROOMS%\%%F & exit /b 3 )
if not defined TEXTURES set "TEXTURES=C:\zh64\textures\pack_300\!ZH_HD_Textures.big"
rem the mod Contra: *.ctr archives, its splash picture, font and contra.ver; without this folder the setup holds only the game
if not defined CONTRA set "CONTRA=C:\zh64\release\contra-pkg"
if not exist "%CONTRA%\contra.ver" set "CONTRA="
if "%~4"=="nocontra" set "CONTRA="
set "CONTRADEF="
if defined CONTRA set CONTRADEF="/DContraDir=%CONTRA%"
if defined CONTRA if not exist "%CONTRA%\Texts_English.str" ( echo missing %CONTRA%\Texts_English.str, make it with NMTEG\text\pack_contra_english.py & exit /b 3 )
rem voices of ours, <Language>.ctr; the setup and the game list what is there
if not defined VOICES set "VOICES=C:\zh64\release\voices"
set "VOICESDEF="
if exist "%VOICES%\*.ctr" set VOICESDEF="/DVoicesDir=%VOICES%"
set "OUTDEF="
if not "%~3"=="" set "OUTDEF=/DOutName=%~3"
set "OUT=%~dp0out"
set "ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
set "RUS=C:\Program Files (x86)\Steam\steamapps\common\Command & Conquer Generals - Zero Hour"
set "PS=powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0release_files.ps1""

if "%~3"=="" %PS% plan %VER% "%OUT%" "%TEXTURES%" "%CONTRA%" || exit /b 1
call :compile "%~1" || exit /b 1
if not "%~3"=="" exit /b 0
if exist "%OUT%\NMTEG-ZH64-Update-%VER%.exe" del "%OUT%\NMTEG-ZH64-Update-%VER%.exe"
if exist "%OUT%\needed.txt" (
	set /p NEEDED=<"%OUT%\needed.txt"
	call :light "%~1" || exit /b 1
)
%PS% write %VER% "%OUT%"
exit /b %errorlevel%

:light
set OUTDEF="/DNeeded=%NEEDED%"
:compile
start "" /b /low /wait "%ISCC%" /Q %OUTDEF% %CONTRADEF% %VOICESDEF% "/DGameExe=%~1" "/DPatchVersion=%VER%" "/DRoomsDir=%ROOMS%" "/DTexturesBig=%TEXTURES%" "/DRussianDir=%RUS%" "/DRussianBik=%RUS%\Data\Movies\Russian_VS_small.bik" "%~dp0nmteg-zh64.iss"
exit /b %errorlevel%
