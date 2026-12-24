@echo off
rem Builds NMTEGReport.exe. Run it in an "x64 Native Tools Command Prompt" of Visual Studio. Static runtime, x64.
cd /d "%~dp0"
if not exist obj mkdir obj
cl /nologo /O1 /GS /W3 /MT /EHsc /DUNICODE /D_UNICODE /utf-8 /Foobj\ src\reporter.cpp /FeNMTEGReport.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTINPUT:src\NMTEGReport.manifest /OPT:REF /OPT:ICF
