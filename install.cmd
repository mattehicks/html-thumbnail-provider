@echo off
rem Installs the provider to "%ProgramFiles%\HtmlThumbProvider", registers it machine-wide,
rem clears the Explorer thumbnail cache and restarts Explorer. Run as administrator.
setlocal
rem Release zip: DLL next to this script. Source tree: build\ output.
set "SRC=%~dp0HtmlThumbProvider.dll"
if not exist "%SRC%" set "SRC=%~dp0build\HtmlThumbProvider.dll"
set "DEST=%ProgramFiles%\HtmlThumbProvider"

net session >nul 2>&1 || (echo This script must run as administrator. & exit /b 1)
if not exist "%SRC%" (echo %SRC% not found. Run build.cmd first. & exit /b 1)
if not exist "%DEST%" mkdir "%DEST%"

rem A loaded DLL cannot be overwritten but can be renamed; move the old one aside.
del /f /q "%DEST%\*.old" >nul 2>&1
if exist "%DEST%\HtmlThumbProvider.dll" ren "%DEST%\HtmlThumbProvider.dll" "HtmlThumbProvider.%RANDOM%.old"
copy /y "%SRC%" "%DEST%\HtmlThumbProvider.dll" >nul || (echo Copy failed. & exit /b 1)

regsvr32 /s "%DEST%\HtmlThumbProvider.dll" || (echo regsvr32 failed. & exit /b 1)
echo Registered %DEST%\HtmlThumbProvider.dll

if /i "%~1"=="/nocache" goto :done
echo Clearing thumbnail cache and restarting Explorer...
taskkill /f /im explorer.exe >nul 2>&1
rem ping as a delay: timeout.exe fails when there is no console attached
ping -n 3 127.0.0.1 >nul
del /f /q "%LocalAppData%\Microsoft\Windows\Explorer\thumbcache_*.db" >nul 2>&1
start "" explorer.exe

:done
echo Done.
