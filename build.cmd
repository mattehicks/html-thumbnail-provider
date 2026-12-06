@echo off
rem Builds build\HtmlThumbProvider.dll and build\thumbtest.exe (x64, static CRT).
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (echo vswhere.exe not found & exit /b 1)
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo No Visual Studio install with the MSVC x64 toolset found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

cd /d "%~dp0"
if not exist build mkdir build

set "CFLAGS=/nologo /std:c++17 /EHsc /O2 /W4 /MT /permissive- /DUNICODE /D_UNICODE /DNOMINMAX"
set "LIBS=ole32.lib oleaut32.lib shlwapi.lib shell32.lib windowscodecs.lib advapi32.lib gdi32.lib user32.lib"

cl %CFLAGS% /LD src\dllmain.cpp src\provider.cpp src\render.cpp /Fobuild\ /Fdbuild\ /Febuild\HtmlThumbProvider.dll /link /DEF:src\exports.def %LIBS% || exit /b 1
cl %CFLAGS% tools\thumbtest.cpp /Fobuild\ /Fdbuild\ /Febuild\thumbtest.exe /link %LIBS% || exit /b 1

echo.
echo Build OK: %~dp0build\HtmlThumbProvider.dll
