@echo off
rem Builds the setup at low priority (2 LZMA threads, set in the script).
rem   build.cmd "<64-bit game exe>" [version] [output name]
rem Refuses to run while C:\zh64\WINDOW_RUN exists (the user is playing).
setlocal
if exist "C:\zh64\WINDOW_RUN" ( echo WINDOW_RUN exists: not compiling. & exit /b 9 )
if "%~1"=="" ( echo usage: build.cmd "<game exe>" [version] [output name] & exit /b 2 )
set "VER=%~2"
if "%VER%"=="" ( echo give the version & exit /b 2 )
findstr /c:"NMTEG_VERSION \"%VER%\"" "%~dp0..\..\Core\GameEngine\Include\Common\NmtegVersion.h" >nul || ( echo the game says another version, see NmtegVersion.h & exit /b 4 )
set "ROOMS=C:\zh64\release\rooms-pkg"
for %%F in (NMTEGRooms.exe EOSSDK-Win64-Shipping.dll NMTEGRooms.ini EOS_THIRD_PARTY.txt) do if not exist "%ROOMS%\%%F" ( echo missing %ROOMS%\%%F & exit /b 3 )
rem the mod Contra: *.ctr archives, its splash picture, font and contra.ver; without this folder the setup holds only the game
set "CONTRADEF="
if exist "C:\zh64\release\contra-pkg\contra.ver" set "CONTRADEF=/DContraDir=C:\zh64\release\contra-pkg"
if "%~4"=="nocontra" set "CONTRADEF="
set "OUTDEF="
if not "%~3"=="" set "OUTDEF=/DOutName=%~3"
set "ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
set "RUS=C:\Program Files (x86)\Steam\steamapps\common\Command & Conquer Generals - Zero Hour"
start "" /b /low /wait "%ISCC%" /Q %OUTDEF% %CONTRADEF% "/DGameExe=%~1" "/DPatchVersion=%VER%" "/DRoomsDir=%ROOMS%" "/DRussianDir=%RUS%" "/DRussianBik=%RUS%\Data\Movies\Russian_VS_small.bik" "%~dp0nmteg-zh64.iss"
if errorlevel 1 exit /b 1
rem update.txt: the game reads it from the newest release, so every release needs it beside the setup
if "%~3"=="" powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0update_txt.ps1" "%~dp0out\NMTEG-ZH64-Setup-%VER%.exe" %VER%
exit /b %errorlevel%
