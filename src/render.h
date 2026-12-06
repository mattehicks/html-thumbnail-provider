#pragma once
#include "common.h"
#include <string>

// Renders the HTML file at `path` with a headless Chromium browser and returns a
// 32bpp top-down DIB whose longer side is at most `cx` pixels.
HRESULT RenderHtmlThumbnail(const std::wstring& path, UINT cx, HBITMAP* phbmp);
