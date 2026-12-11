@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cd /d "%~dp0"
if not exist build mkdir build
rc /nologo /fo build\trime.res trime.rc
if errorlevel 1 exit /b 1
cl /nologo /LD /EHsc /utf-8 /W3 /DUNICODE /D_UNICODE /I. guids.cpp service.cpp ui.cpp dllmain.cpp /Fobuild\ /Febuild\TRIME_fast.dll /link /DEF:TRIME.def build\trime.res ole32.lib oleaut32.lib uuid.lib user32.lib gdi32.lib advapi32.lib ws2_32.lib UIAutomationCore.lib d2d1.lib dwrite.lib
if errorlevel 1 exit /b 1
if not exist build\emoji mkdir build\emoji
xcopy /y /q emoji\*.png build\emoji\ >nul
copy /y emoji\catalog.txt build\emoji\ >nul
cl /nologo /EHsc /std:c++17 /utf-8 /W3 /DUNICODE /D_UNICODE renderer.cpp /Fobuild\ /Febuild\trime_renderer.exe /link user32.lib gdi32.lib shell32.lib shlwapi.lib advapi32.lib comdlg32.lib msimg32.lib windowscodecs.lib ole32.lib d2d1.lib dwrite.lib d3d11.lib dxgi.lib /SUBSYSTEM:WINDOWS
if errorlevel 1 exit /b 1
cl /nologo /EHsc /utf-8 /W3 /DUNICODE /D_UNICODE /I. guids.cpp trime-ctl.cpp /Fobuild\ /Febuild\trime-ctl.exe /link ole32.lib uuid.lib user32.lib
if errorlevel 1 exit /b 1
cl /nologo /EHsc /utf-8 /W3 /DUNICODE /D_UNICODE /I. type-test.cpp /Fobuild\ /Febuild\type-test.exe /link user32.lib /SUBSYSTEM:WINDOWS
if errorlevel 1 exit /b 1
cl /nologo /EHsc /utf-8 /W3 /DUNICODE /D_UNICODE learn.cpp /Fobuild\ /Febuild\trime-learn.exe /link user32.lib gdi32.lib ole32.lib oleaut32.lib UIAutomationCore.lib ws2_32.lib /SUBSYSTEM:WINDOWS
exit /b %errorlevel%
