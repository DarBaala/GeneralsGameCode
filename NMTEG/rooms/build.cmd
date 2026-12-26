@echo off
rem Builds NMTEGRooms.exe (64-bit, static runtime).
rem   build.cmd [EOS SDK folder] [output folder]
rem The SDK folder holds Include, Lib and Bin; without an argument EOS_SDK is used.
rem Without a compiler on PATH, ENV64 (a batch file that sets up the x64 compiler) or vswhere is used.
setlocal
set "SDK=%~1"
if "%SDK%"=="" set "SDK=%EOS_SDK%"
if "%SDK%"=="" ( echo Give the EOS SDK folder as the first argument or in EOS_SDK. & exit /b 2 )
if not exist "%SDK%\Include\eos_sdk.h" ( echo No eos_sdk.h in "%SDK%\Include". & exit /b 2 )
set "OUT=%~2"
if "%OUT%"=="" set "OUT=%~dp0out"
where cl >nul 2>nul && goto :compiler
if not "%ENV64%"=="" call "%ENV64%" >nul
where cl >nul 2>nul && goto :compiler
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul
:compiler
if not exist "%OUT%" mkdir "%OUT%"
set "OBJ=%OUT%\obj"
if not exist "%OBJ%" mkdir "%OBJ%"
cl /nologo /std:c++17 /EHsc /O2 /MT /W3 /I "%SDK%\Include" /I "%SDK%\Include\Windows" /Fo"%OBJ%\\" "%~dp0rooms.cpp" /Fe"%OUT%\NMTEGRooms.exe" /link /SUBSYSTEM:CONSOLE "%SDK%\Lib\EOSSDK-Win64-Shipping.lib" || exit /b 1
copy /y "%SDK%\Bin\EOSSDK-Win64-Shipping.dll" "%OUT%\" >nul || exit /b 1
echo Built "%OUT%\NMTEGRooms.exe"
