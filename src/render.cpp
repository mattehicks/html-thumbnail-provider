#include "render.h"
#include <shlwapi.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <string>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

namespace {

struct Config {
    DWORD allowNetwork = 0;     // 0 = block all DNS except localhost
    DWORD timeoutMs    = 15000; // hard kill for the browser process tree
    DWORD budgetMs     = 2000;  // --virtual-time-budget (lets JS/timers settle)
    DWORD width        = 1280;  // viewport
    DWORD height       = 960;
    DWORD log          = 0;     // 1 = append to %TEMP%\HtmlThumb\log.txt
    std::wstring browser;       // optional explicit msedge.exe / chrome.exe path
};

DWORD ReadDword(const wchar_t* name, DWORD def)
{
    for (HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE }) {
        DWORD v = 0, cb = sizeof(v);
        if (RegGetValueW(root, HTP_CONFIG_KEY, name, RRF_RT_REG_DWORD, nullptr, &v, &cb) == ERROR_SUCCESS)
            return v;
    }
    return def;
}

std::wstring ReadStr(HKEY root, const wchar_t* key, const wchar_t* name)
{
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD cb = sizeof(buf);
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, buf, &cb) != ERROR_SUCCESS)
        return L"";
    std::wstring s = buf;
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') s = s.substr(1, s.size() - 2);
    return s;
}

Config LoadConfig()
{
    Config c;
    c.allowNetwork = ReadDword(L"AllowNetwork", c.allowNetwork);
    c.timeoutMs    = std::clamp<DWORD>(ReadDword(L"TimeoutMs", c.timeoutMs), 2000, 120000);
    c.budgetMs     = std::clamp<DWORD>(ReadDword(L"VirtualTimeBudgetMs", c.budgetMs), 0, 60000);
    c.width        = std::clamp<DWORD>(ReadDword(L"ViewportWidth", c.width), 320, 3840);
    c.height       = std::clamp<DWORD>(ReadDword(L"ViewportHeight", c.height), 240, 3840);
    c.log          = ReadDword(L"Log", c.log);
    for (HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE }) {
        c.browser = ReadStr(root, HTP_CONFIG_KEY, L"BrowserPath");
        if (!c.browser.empty()) break;
    }
    return c;
}

std::wstring TempBase()
{
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(ARRAYSIZE(tmp), tmp);
    return std::wstring(tmp) + L"HtmlThumb";
}

void Log(const Config& c, const wchar_t* fmt, ...)
{
    if (!c.log) return;
    const std::wstring path = TempBase() + L"\\log.txt";
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"a, ccs=UTF-8") != 0 || !f) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fwprintf(f, L"%04u-%02u-%02u %02u:%02u:%02u.%03u [pid %lu] ", st.wYear, st.wMonth, st.wDay,
             st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, GetCurrentProcessId());
    va_list args;
    va_start(args, fmt);
    vfwprintf(f, fmt, args);
    va_end(args);
    fputwc(L'\n', f);
    fclose(f);
}

bool FileExists(const std::wstring& p)
{
    if (p.empty()) return false;
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring FindBrowser(const Config& c)
{
    if (FileExists(c.browser)) return c.browser;

    const std::wstring appPaths = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\";
    for (const wchar_t* exe : { L"msedge.exe", L"chrome.exe" }) {
        for (HKEY root : { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER }) {
            std::wstring p = ReadStr(root, (appPaths + exe).c_str(), nullptr);
            if (FileExists(p)) return p;
        }
    }
    for (const wchar_t* candidate : {
             L"%ProgramFiles(x86)%\\Microsoft\\Edge\\Application\\msedge.exe",
             L"%ProgramFiles%\\Microsoft\\Edge\\Application\\msedge.exe",
             L"%ProgramFiles%\\Google\\Chrome\\Application\\chrome.exe",
             L"%LocalAppData%\\Google\\Chrome\\Application\\chrome.exe" }) {
        wchar_t buf[MAX_PATH] = {};
        ExpandEnvironmentStringsW(candidate, buf, ARRAYSIZE(buf));
        if (FileExists(buf)) return buf;
    }
    return L"";
}

void RemoveDirRetry(const std::wstring& dir)
{
    for (int i = 0; i < 20; ++i) {
        std::error_code ec;
        fs::remove_all(dir, ec);
        if (!fs::exists(dir, ec)) return;
        Sleep(100);
    }
}

// Remove work directories left behind by a crashed or killed host process.
void SweepStale(const std::wstring& base)
{
    std::error_code ec;
    const auto cutoff = fs::file_time_type::clock::now() - std::chrono::minutes(30);
    for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        if (it->last_write_time(ec) < cutoff) fs::remove_all(it->path(), ec);
    }
}

// Runs the command line inside a kill-on-close job so the whole browser
// process tree is torn down on timeout or when we are done.
bool RunAndWait(std::wstring cmd, const Config& c, DWORD* exitCode)
{
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li));
    }

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};

    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) {
        Log(c, L"CreateProcess failed: %lu", GetLastError());
        if (job) CloseHandle(job);
        return false;
    }
    if (job && !AssignProcessToJobObject(job, pi.hProcess))
        Log(c, L"AssignProcessToJobObject failed: %lu", GetLastError());
    ResumeThread(pi.hThread);

    const bool finished = WaitForSingleObject(pi.hProcess, c.timeoutMs) == WAIT_OBJECT_0;
    if (!finished) {
        Log(c, L"timeout after %lu ms; killing browser", c.timeoutMs);
        if (job) TerminateJobObject(job, 1); else TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    *exitCode = 0;
    GetExitCodeProcess(pi.hProcess, exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (job) CloseHandle(job);  // kills any surviving child processes
    return finished;
}

HRESULT LoadScaledBitmap(const std::wstring& file, UINT cx, HBITMAP* out)
{
    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return hr;

    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                            WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) return hr;
    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) return hr;

    UINT w = 0, h = 0;
    hr = frame->GetSize(&w, &h);
    if (FAILED(hr) || !w || !h) return FAILED(hr) ? hr : E_FAIL;

    UINT tw = w, th = h;
    if (cx && (w > cx || h > cx)) {
        if (w >= h) { tw = cx; th = std::max<UINT>(1, static_cast<UINT>(1ULL * h * cx / w)); }
        else        { th = cx; tw = std::max<UINT>(1, static_cast<UINT>(1ULL * w * cx / h)); }
    }

    ComPtr<IWICBitmapScaler> scaler;
    hr = factory->CreateBitmapScaler(&scaler);
    if (SUCCEEDED(hr)) hr = scaler->Initialize(frame.Get(), tw, th, WICBitmapInterpolationModeFant);
    ComPtr<IWICFormatConverter> conv;
    if (SUCCEEDED(hr)) hr = factory->CreateFormatConverter(&conv);
    if (SUCCEEDED(hr)) hr = conv->Initialize(scaler.Get(), GUID_WICPixelFormat32bppBGRA,
                                             WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return hr;

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = static_cast<LONG>(tw);
    bi.bmiHeader.biHeight = -static_cast<LONG>(th);  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hbmp) return E_OUTOFMEMORY;

    hr = conv->CopyPixels(nullptr, tw * 4, tw * 4 * th, static_cast<BYTE*>(bits));
    if (FAILED(hr)) { DeleteObject(hbmp); return hr; }
    *out = hbmp;
    return S_OK;
}

} // namespace

HRESULT RenderHtmlThumbnail(const std::wstring& path, UINT cx, HBITMAP* phbmp)
{
    if (!phbmp) return E_POINTER;
    *phbmp = nullptr;
    if (path.empty()) return E_UNEXPECTED;

    const Config c = LoadConfig();
    const std::wstring base = TempBase();
    CreateDirectoryW(base.c_str(), nullptr);
    SweepStale(base);

    const std::wstring browser = FindBrowser(c);
    if (browser.empty()) {
        Log(c, L"no Edge/Chrome executable found");
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }

    GUID g;
    CoCreateGuid(&g);
    wchar_t gs[40] = {};
    StringFromGUID2(g, gs, ARRAYSIZE(gs));
    const std::wstring work = base + L"\\" + gs;
    if (!CreateDirectoryW(work.c_str(), nullptr)) return HRESULT_FROM_WIN32(GetLastError());
    const std::wstring shot = work + L"\\shot.png";

    wchar_t url[4096] = {};
    DWORD cch = ARRAYSIZE(url);
    HRESULT hr = UrlCreateFromPathW(path.c_str(), url, &cch, 0);
    if (FAILED(hr)) { RemoveDirRetry(work); return hr; }

    std::wstring cmd = L"\"" + browser + L"\""
        L" --headless --disable-gpu --hide-scrollbars --mute-audio --noerrdialogs"
        L" --no-first-run --no-default-browser-check --disable-extensions --disable-sync"
        L" --disable-background-networking --disable-component-update"
        L" --user-data-dir=\"" + work + L"\\profile\""
        L" --window-size=" + std::to_wstring(c.width) + L"," + std::to_wstring(c.height) +
        L" --screenshot=\"" + shot + L"\"";
    if (c.budgetMs)
        cmd += L" --virtual-time-budget=" + std::to_wstring(c.budgetMs);
    if (!c.allowNetwork)
        cmd += L" --host-resolver-rules=\"MAP * ~NOTFOUND , EXCLUDE localhost\"";
    cmd += L" \"" + std::wstring(url) + L"\"";

    Log(c, L"render cx=%u file=%s", cx, path.c_str());
    const ULONGLONG t0 = GetTickCount64();
    DWORD exitCode = 0;
    const bool finished = RunAndWait(cmd, c, &exitCode);
    Log(c, L"browser finished=%d exit=%lu elapsed=%llums", finished ? 1 : 0, exitCode, GetTickCount64() - t0);

    hr = E_FAIL;
    if (FileExists(shot)) hr = LoadScaledBitmap(shot, cx, phbmp);
    else Log(c, L"no screenshot produced");
    if (FAILED(hr)) Log(c, L"result hr=0x%08lX", static_cast<unsigned long>(hr));

    RemoveDirRetry(work);
    return hr;
}
