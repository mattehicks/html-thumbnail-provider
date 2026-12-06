#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <unknwn.h>
#include <propsys.h>
#include <shobjidl.h>
#include <thumbcache.h>

// {7C3A9F1E-5B2D-4E8A-9C61-2F4B8D0E6A73}
extern const CLSID CLSID_HtmlThumbProvider;

extern HINSTANCE g_hInst;

void DllAddRef();
void DllRelease();

HRESULT CreateHtmlThumbProvider(REFIID riid, void** ppv);

// Registry key (HKLM, overridable per value in HKCU) holding runtime settings.
#define HTP_CONFIG_KEY L"Software\\HtmlThumbnailProvider"
