@echo off
rem Builds the test build of the reporter with its helpers for src\run_tests.py. x64 Native Tools Command Prompt.
rem   build_tests.bat [folder]    default: test next to this file; run_tests.py finds another one through NMTEG_REPORTER_TEST
cd /d "%~dp0"
set "OUT=%~f1"
if "%~1"=="" set "OUT=%~dp0test"
if not exist "%OUT%\obj" mkdir "%OUT%\obj"
set CF=/nologo /GS /W3 /MT /EHsc /DUNICODE /D_UNICODE /utf-8 "/Fo%OUT%\obj\\"
cl %CF% /O1 /DNMTEG_TEST src\reporter.cpp "/Fe%OUT%\NMTEGReport_test.exe" /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTINPUT:src\NMTEGReport.manifest /OPT:REF /OPT:ICF || exit /b 1
cl %CF% /O2 src\dummy.cpp "/Fe%OUT%\dummy.exe" /link /SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup user32.lib || exit /b 2
cl %CF% /O2 src\deskrun.cpp "/Fe%OUT%\deskrun.exe" /link /SUBSYSTEM:CONSOLE || exit /b 3
