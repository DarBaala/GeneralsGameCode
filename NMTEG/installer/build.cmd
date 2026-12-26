@echo off
rem Builds the setup at low priority (2 LZMA threads, set in the script).
rem   build.cmd "<64-bit game exe>" [version] [output name]
rem Refuses to run while C:\zh64\WINDOW_RUN exists (the user is playing).
setlocal
if exist "C:\zh64\WINDOW_RUN" ( echo WINDOW_RUN exists: not compiling. & exit /b 9 )
if "%~1"=="" ( echo usage: build.cmd "<game exe>" [version] [output name] & exit /b 2 )
set "VER=%~2"
if "%VER%"=="" set "VER=2.0.0"
set "ROOMS=C:\zh64\release\rooms-pkg"
for %%F in (NMTEGRooms.exe EOSSDK-Win64-Shipping.dll NMTEGRooms.ini EOS_THIRD_PARTY.txt) do if not exist "%ROOMS%\%%F" ( echo missing %ROOMS%\%%F & exit /b 3 )
set "OUTDEF="
if not "%~3"=="" set "OUTDEF=/DOutName=%~3"
set "ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
set "RUS=C:\Program Files (x86)\Steam\steamapps\common\Command & Conquer Generals - Zero Hour"
start "" /b /low /wait "%ISCC%" /Q %OUTDEF% "/DGameExe=%~1" "/DPatchVersion=%VER%" "/DRoomsDir=%ROOMS%" "/DRussianDir=%RUS%" "/DRussianBik=%RUS%\Data\Movies\Russian_VS_small.bik" "%~dp0nmteg-zh64.iss"
exit /b %errorlevel%
