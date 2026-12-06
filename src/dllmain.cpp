#include "common.h"
#include <shlobj.h>
#include <new>
#include <string>

// {7C3A9F1E-5B2D-4E8A-9C61-2F4B8D0E6A73}
const CLSID CLSID_HtmlThumbProvider =
    { 0x7c3a9f1e, 0x5b2d, 0x4e8a, { 0x9c, 0x61, 0x2f, 0x4b, 0x8d, 0x0e, 0x6a, 0x73 } };

HINSTANCE g_hInst = nullptr;
static long g_cDllRef = 0;

void DllAddRef() { InterlockedIncrement(&g_cDllRef); }
void DllRelease() { InterlockedDecrement(&g_cDllRef); }

namespace {

const wchar_t kThumbHandlerIID[] = L"{e357fccd-a995-4576-b01f-234630154e96}";
const wchar_t kName[] = L"HTML Thumbnail Provider";
const wchar_t* const kExts[] = { L".html", L".htm" };
const wchar_t kApprovedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Approved";
const wchar_t kPreviousKey[] = HTP_CONFIG_KEY L"\\Previous";

// Locations where a per-extension thumbnail handler can be bound.
struct Binding { const wchar_t* prefix; const wchar_t* tag; };
const Binding kBindings[] = {
    { L"Software\\Classes\\",                         L"Classes" },
    { L"Software\\Classes\\SystemFileAssociations\\", L"SFA" },
};

class ClassFactory : public IClassFactory
{
public:
    ClassFactory() { DllAddRef(); }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_ref); }
    IFACEMETHODIMP_(ULONG) Release() override
    {
        long r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return r;
    }
    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override
    {
        if (outer) return CLASS_E_NOAGGREGATION;
        return CreateHtmlThumbProvider(riid, ppv);
    }
    IFACEMETHODIMP LockServer(BOOL lock) override
    {
        if (lock) DllAddRef(); else DllRelease();
        return S_OK;
    }

private:
    ~ClassFactory() { DllRelease(); }
    long m_ref = 1;
};

std::wstring ClsidString()
{
    wchar_t buf[64] = {};
    StringFromGUID2(CLSID_HtmlThumbProvider, buf, ARRAYSIZE(buf));
    return buf;
}

LONG SetSz(const std::wstring& subkey, const wchar_t* name, const std::wstring& value)
{
    HKEY k = nullptr;
    LONG r = RegCreateKeyExW(HKEY_LOCAL_MACHINE, subkey.c_str(), 0, nullptr, 0,
                             KEY_WRITE | KEY_WOW64_64KEY, nullptr, &k, nullptr);
    if (r != ERROR_SUCCESS) return r;
    r = RegSetValueExW(k, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r;
}

LONG SetDword(const std::wstring& subkey, const wchar_t* name, DWORD value)
{
    HKEY k = nullptr;
    LONG r = RegCreateKeyExW(HKEY_LOCAL_MACHINE, subkey.c_str(), 0, nullptr, 0,
                             KEY_WRITE | KEY_WOW64_64KEY, nullptr, &k, nullptr);
    if (r != ERROR_SUCCESS) return r;
    r = RegSetValueExW(k, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    RegCloseKey(k);
    return r;
}

bool GetSz(const std::wstring& subkey, const wchar_t* name, std::wstring& out)
{
    wchar_t buf[512] = {};
    DWORD cb = sizeof(buf);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, subkey.c_str(), name, RRF_RT_REG_SZ, nullptr, buf, &cb) != ERROR_SUCCESS)
        return false;
    out = buf;
    return true;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (clsid != CLSID_HtmlThumbProvider) return CLASS_E_CLASSNOTAVAILABLE;
    ClassFactory* f = new (std::nothrow) ClassFactory();
    if (!f) return E_OUTOFMEMORY;
    HRESULT hr = f->QueryInterface(riid, ppv);
    f->Release();
    return hr;
}

STDAPI DllCanUnloadNow()
{
    return g_cDllRef > 0 ? S_FALSE : S_OK;
}

// Registers machine-wide (HKLM) so the handler also loads in high-integrity
// processes, e.g. when UAC is disabled. Requires administrator rights.
STDAPI DllRegisterServer()
{
    wchar_t module[MAX_PATH] = {};
    if (!GetModuleFileNameW(g_hInst, module, ARRAYSIZE(module)))
        return HRESULT_FROM_WIN32(GetLastError());

    const std::wstring clsid = ClsidString();
    const std::wstring clsidKey = L"Software\\Classes\\CLSID\\" + clsid;

    LONG r = SetSz(clsidKey, nullptr, kName);
    if (r == ERROR_SUCCESS) r = SetSz(clsidKey + L"\\InprocServer32", nullptr, module);
    if (r == ERROR_SUCCESS) r = SetSz(clsidKey + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    // The shell's isolated thumbnail host only initializes handlers via IInitializeWithStream.
    // We need the real file path (so relative CSS/images resolve), which requires opting out.
    if (r == ERROR_SUCCESS) r = SetDword(clsidKey, L"DisableProcessIsolation", 1);
    if (r != ERROR_SUCCESS) return HRESULT_FROM_WIN32(r);

    for (const wchar_t* ext : kExts) {
        for (const Binding& b : kBindings) {
            const std::wstring key = std::wstring(b.prefix) + ext + L"\\ShellEx\\" + kThumbHandlerIID;
            std::wstring prev;
            if (GetSz(key, nullptr, prev) && _wcsicmp(prev.c_str(), clsid.c_str()) != 0) {
                // Remember a handler we are replacing so unregister can restore it.
                SetSz(kPreviousKey, (std::wstring(b.tag) + L"|" + ext).c_str(), prev);
            }
            r = SetSz(key, nullptr, clsid);
            if (r != ERROR_SUCCESS) return HRESULT_FROM_WIN32(r);
        }
    }

    SetSz(kApprovedKey, clsid.c_str(), kName);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}

STDAPI DllUnregisterServer()
{
    const std::wstring clsid = ClsidString();

    for (const wchar_t* ext : kExts) {
        for (const Binding& b : kBindings) {
            const std::wstring key = std::wstring(b.prefix) + ext + L"\\ShellEx\\" + kThumbHandlerIID;
            std::wstring cur;
            if (!GetSz(key, nullptr, cur) || _wcsicmp(cur.c_str(), clsid.c_str()) != 0)
                continue;  // not ours; leave it alone
            std::wstring prev;
            if (GetSz(kPreviousKey, (std::wstring(b.tag) + L"|" + ext).c_str(), prev))
                SetSz(key, nullptr, prev);
            else
                RegDeleteTreeW(HKEY_LOCAL_MACHINE, key.c_str());
        }
    }

    RegDeleteTreeW(HKEY_LOCAL_MACHINE, (L"Software\\Classes\\CLSID\\" + clsid).c_str());
    RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, kApprovedKey, clsid.c_str());
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kPreviousKey);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}
