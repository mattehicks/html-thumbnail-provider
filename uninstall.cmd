@echo off
rem Unregisters the provider, restores any handler it replaced, and removes the install folder.
setlocal
set "DEST=%ProgramFiles%\HtmlThumbProvider"

net session >nul 2>&1 || (echo This script must run as administrator. & exit /b 1)
if exist "%DEST%\HtmlThumbProvider.dll" regsvr32 /s /u "%DEST%\HtmlThumbProvider.dll"

echo Restarting Explorer to release the DLL...
taskkill /f /im explorer.exe >nul 2>&1
rem ping as a delay: timeout.exe fails when there is no console attached
ping -n 3 127.0.0.1 >nul
del /f /q "%LocalAppData%\Microsoft\Windows\Explorer\thumbcache_*.db" >nul 2>&1
start "" explorer.exe

rmdir /s /q "%DEST%" >nul 2>&1
if exist "%DEST%" echo Some files in %DEST% are still in use; delete the folder after a reboot.
echo Done.
