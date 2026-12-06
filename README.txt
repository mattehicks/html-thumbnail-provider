HTML Thumbnail Provider
=======================

Windows Explorer thumbnail handler for .html / .htm files. Explorer shows a
rendered picture of the page (top 1280x960 of the viewport) instead of the
browser icon.

How it works
------------
- 64-bit C++ COM DLL implementing IThumbnailProvider + IInitializeWithFile /
  IInitializeWithItem.
- On a thumbnail request it runs headless Edge (or Chrome) with a throwaway
  profile in %TEMP%\HtmlThumb\<guid>, takes --screenshot, scales the PNG with
  WIC, returns the bitmap, and deletes the work folder.
- The browser runs inside a kill-on-close job object with a hard timeout, so a
  hung page cannot leave processes behind.
- Explorer caches the result; a file is re-rendered only when it changes.
- Registered machine-wide (HKLM), so it also works when UAC is disabled
  (high-integrity Explorer ignores per-user COM registrations).
- DisableProcessIsolation=1 is set on the CLSID: the shell's isolated thumbnail
  host only supports stream-initialized handlers, and this handler needs the
  real file path so relative CSS / images / scripts resolve. The handler runs
  in the calling process (Explorer); the heavy work happens in the separate
  browser process.

Requirements
------------
- Windows 10/11 x64
- Microsoft Edge (or Google Chrome)
- To build: Visual Studio 2019+ or Build Tools with the "MSVC x64/x86 build tools"
  component

Install from a release
----------------------
Download HtmlThumbProvider-<version>-x64.zip from the GitHub Releases page,
extract it, and run install.cmd from an elevated prompt. uninstall.cmd removes it.

Build / install / remove (from an elevated prompt)
--------------------------------------------------
  build.cmd                 -> build\HtmlThumbProvider.dll, build\thumbtest.exe
  install.cmd               -> copies to "%ProgramFiles%\HtmlThumbProvider",
                               registers, clears the thumbnail cache, restarts Explorer
  install.cmd /nocache      -> same, without clearing the cache / restarting Explorer
  uninstall.cmd             -> unregisters (restores any handler it replaced),
                               restarts Explorer, removes the install folder

Reinstalling over a DLL that Explorer has loaded works: the old file is renamed
to *.old and removed on the next install.

Testing without Explorer
------------------------
  build\thumbtest.exe build\HtmlThumbProvider.dll page.html out.png 256
      Loads the DLL directly; no registration needed.
  build\thumbtest.exe --shell page.html out.png 256
      Goes through the shell (IShellItemImageFactory), i.e. the same path as
      Explorer, using the installed registration and the thumbnail cache.

Settings
--------
Optional values under HKLM\Software\HtmlThumbnailProvider (a value under
HKCU\Software\HtmlThumbnailProvider overrides it for the current user).
Clear the thumbnail cache after changing them, or existing thumbnails stay.

  AllowNetwork         DWORD   0      0 = block all DNS except localhost (pages
                                      render without CDN CSS/fonts/images);
                                      1 = allow network requests while rendering
  TimeoutMs            DWORD   15000  hard kill for the browser (2000-120000)
  VirtualTimeBudgetMs  DWORD   2000   time given to JS/timers before the
                                      screenshot (0 disables the flag)
  ViewportWidth        DWORD   1280
  ViewportHeight       DWORD   960
  Log                  DWORD   0      1 = append to %TEMP%\HtmlThumb\log.txt
  BrowserPath          REG_SZ         explicit msedge.exe / chrome.exe path;
                                      default: Edge from App Paths, then Chrome

Clearing the thumbnail cache manually
-------------------------------------
  taskkill /f /im explorer.exe
  del /f /q "%LocalAppData%\Microsoft\Windows\Explorer\thumbcache_*.db"
  start explorer.exe

Registry footprint
------------------
  HKLM\Software\Classes\CLSID\{7C3A9F1E-5B2D-4E8A-9C61-2F4B8D0E6A73}
  HKLM\Software\Classes\.html\ShellEx\{e357fccd-a995-4576-b01f-234630154e96}
  HKLM\Software\Classes\.htm\ShellEx\{e357fccd-a995-4576-b01f-234630154e96}
  HKLM\Software\Classes\SystemFileAssociations\.html\ShellEx\{e357fccd-...}
  HKLM\Software\Classes\SystemFileAssociations\.htm\ShellEx\{e357fccd-...}
  HKLM\Software\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved
  HKLM\Software\HtmlThumbnailProvider (settings; Previous\ holds replaced handlers)
