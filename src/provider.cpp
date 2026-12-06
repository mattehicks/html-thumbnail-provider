#include "common.h"
#include "render.h"
#include <shlwapi.h>
#include <new>
#include <string>

class HtmlThumbProvider : public IThumbnailProvider,
                          public IInitializeWithFile,
                          public IInitializeWithItem
{
public:
    HtmlThumbProvider() { DllAddRef(); }

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override
    {
        static const QITAB qit[] = {
            QITABENT(HtmlThumbProvider, IThumbnailProvider),
            QITABENT(HtmlThumbProvider, IInitializeWithFile),
            QITABENT(HtmlThumbProvider, IInitializeWithItem),
            { nullptr, 0 },
        };
        return QISearch(this, qit, riid, ppv);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_ref); }
    IFACEMETHODIMP_(ULONG) Release() override
    {
        long r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return r;
    }

    // IInitializeWithFile
    IFACEMETHODIMP Initialize(LPCWSTR pszFilePath, DWORD) override
    {
        if (!pszFilePath) return E_INVALIDARG;
        if (!m_path.empty()) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        m_path = pszFilePath;
        return S_OK;
    }

    // IInitializeWithItem
    IFACEMETHODIMP Initialize(IShellItem* psi, DWORD) override
    {
        if (!psi) return E_INVALIDARG;
        if (!m_path.empty()) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        PWSTR p = nullptr;
        HRESULT hr = psi->GetDisplayName(SIGDN_FILESYSPATH, &p);
        if (SUCCEEDED(hr)) {
            m_path = p;
            CoTaskMemFree(p);
        }
        return hr;
    }

    // IThumbnailProvider
    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP* phbmp, WTS_ALPHATYPE* pdwAlpha) override
    {
        if (!phbmp || !pdwAlpha) return E_POINTER;
        *phbmp = nullptr;
        *pdwAlpha = WTSAT_RGB;
        return RenderHtmlThumbnail(m_path, cx, phbmp);
    }

private:
    ~HtmlThumbProvider() { DllRelease(); }

    long m_ref = 1;
    std::wstring m_path;
};

HRESULT CreateHtmlThumbProvider(REFIID riid, void** ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    HtmlThumbProvider* p = new (std::nothrow) HtmlThumbProvider();
    if (!p) return E_OUTOFMEMORY;
    HRESULT hr = p->QueryInterface(riid, ppv);
    p->Release();
    return hr;
}
