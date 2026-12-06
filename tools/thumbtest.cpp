// thumbtest: exercise the provider without Explorer.
//   thumbtest <path\to\HtmlThumbProvider.dll> <file.html> <out.png> [size]   direct (no registration needed)
//   thumbtest --shell <file.html> <out.png> [size]                           through the shell (uses registration)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <propsys.h>
#include <shobjidl.h>
#include <thumbcache.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdio>
#include <cwchar>

using Microsoft::WRL::ComPtr;

static const CLSID CLSID_HtmlThumbProvider =
    { 0x7c3a9f1e, 0x5b2d, 0x4e8a, { 0x9c, 0x61, 0x2f, 0x4b, 0x8d, 0x0e, 0x6a, 0x73 } };

static HRESULT SavePng(HBITMAP hbmp, const wchar_t* out)
{
    ComPtr<IWICImagingFactory> f;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    ComPtr<IWICBitmap> bmp;
    if (SUCCEEDED(hr)) hr = f->CreateBitmapFromHBITMAP(hbmp, nullptr, WICBitmapIgnoreAlpha, &bmp);
    ComPtr<IWICStream> stream;
    if (SUCCEEDED(hr)) hr = f->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(out, GENERIC_WRITE);
    ComPtr<IWICBitmapEncoder> enc;
    if (SUCCEEDED(hr)) hr = f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc);
    if (SUCCEEDED(hr)) hr = enc->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    ComPtr<IWICBitmapFrameEncode> frame;
    if (SUCCEEDED(hr)) hr = enc->CreateNewFrame(&frame, nullptr);
    if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
    if (SUCCEEDED(hr)) hr = frame->WriteSource(bmp.Get(), nullptr);
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = enc->Commit();
    return hr;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc < 4) {
        fwprintf(stderr, L"usage:\n  thumbtest <dll> <file.html> <out.png> [size]\n"
                         L"  thumbtest --shell <file.html> <out.png> [size]\n");
        return 2;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    const bool viaShell = wcscmp(argv[1], L"--shell") == 0;
    const UINT size = argc > 4 ? static_cast<UINT>(_wtoi(argv[4])) : 256;
    wchar_t full[MAX_PATH] = {};
    GetFullPathNameW(argv[2], ARRAYSIZE(full), full, nullptr);

    HBITMAP hbmp = nullptr;
    HRESULT hr = S_OK;
    const ULONGLONG t0 = GetTickCount64();

    if (viaShell) {
        ComPtr<IShellItemImageFactory> factory;
        hr = SHCreateItemFromParsingName(full, nullptr, IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr)) {
            SIZE sz = { static_cast<LONG>(size), static_cast<LONG>(size) };
            hr = factory->GetImage(sz, SIIGBF_THUMBNAILONLY, &hbmp);
        }
    } else {
        HMODULE dll = LoadLibraryW(argv[1]);
        if (!dll) { fwprintf(stderr, L"LoadLibrary failed: %lu\n", GetLastError()); return 1; }
        using GetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
        auto getClassObject = reinterpret_cast<GetClassObjectFn>(GetProcAddress(dll, "DllGetClassObject"));
        if (!getClassObject) { fwprintf(stderr, L"DllGetClassObject not exported\n"); return 1; }

        ComPtr<IClassFactory> cf;
        hr = getClassObject(CLSID_HtmlThumbProvider, IID_PPV_ARGS(&cf));
        ComPtr<IInitializeWithFile> init;
        if (SUCCEEDED(hr)) hr = cf->CreateInstance(nullptr, IID_PPV_ARGS(&init));
        if (SUCCEEDED(hr)) hr = init->Initialize(full, STGM_READ);
        ComPtr<IThumbnailProvider> provider;
        if (SUCCEEDED(hr)) hr = init.As(&provider);
        WTS_ALPHATYPE alpha = WTSAT_UNKNOWN;
        if (SUCCEEDED(hr)) hr = provider->GetThumbnail(size, &hbmp, &alpha);
    }

    wprintf(L"GetThumbnail hr=0x%08lX elapsed=%llums\n", static_cast<unsigned long>(hr), GetTickCount64() - t0);
    if (SUCCEEDED(hr) && hbmp) {
        BITMAP bm = {};
        GetObjectW(hbmp, sizeof(bm), &bm);
        wprintf(L"bitmap %ldx%ld\n", bm.bmWidth, bm.bmHeight);
        hr = SavePng(hbmp, argv[3]);
        wprintf(L"save hr=0x%08lX -> %s\n", static_cast<unsigned long>(hr), argv[3]);
        DeleteObject(hbmp);
    }
    CoUninitialize();
    return FAILED(hr) ? 1 : 0;
}
