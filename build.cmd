@echo off
setlocal
cd /d "%~dp0"
for /f "tokens=*" %%v in ('"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "VS=%%v"
if not defined VS exit /b 1
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
if not exist out mkdir out
set "flags=/nologo /std:c++20 /utf-8 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /DNOMINMAX /D_WIN32_WINNT=0x0A00"
set "libs=user32.lib shell32.lib shlwapi.lib gdi32.lib ole32.lib oleaut32.lib uuid.lib d2d1.lib dwrite.lib comctl32.lib"
if /i "%1"=="native-test" (
 cl %flags% native-test.cpp /Foout\native-test.obj /Feout\native-test.exe /link /MANIFEST:EMBED %libs%
) else if /i "%1"=="test" (
 cl %flags% /DTESTING main.cpp /Foout\tests.obj /Feout\tests.exe /link /MANIFEST:EMBED /SUBSYSTEM:WINDOWS %libs%
) else (
 cl %flags% main.cpp /Foout\main.obj /Feout\Trifolium.exe /link /MANIFEST:EMBED /SUBSYSTEM:WINDOWS %libs%
)
exit /b %errorlevel%
