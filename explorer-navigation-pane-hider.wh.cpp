// ==WindhawkMod==
// @id              explorer-navigation-pane-hider-jsasay
// @name            Explorer Navigation Pane Hider
// @description     Hide Home, Gallery, OneDrive, and custom items from the Windows 11 File Explorer navigation pane (left sidebar). Customize rounded hover highlights, accent color, and transparency.
// @version         1.0.0
// @author          jsasay
// @github          https://github.com/jsasay
// @license         MIT
// @include         %SystemRoot%\explorer.exe
// @architecture    x86-64
// @compilerOptions -lcomctl32 -luxtheme -lgdi32 -lmsimg32 -ldwmapi
// ==/WindhawkMod==


// ==WindhawkModReadme==
/*
# Explorer Navigation Pane Hider

A customizable Windows 11 File Explorer navigation pane (left sidebar) hider, independently maintained by **jsasay**. Hide Home, Gallery, OneDrive, and other selected navigation items; customize the rounded hover/selection highlight, color, and transparency. Based on the original mod by **rinosaur681**:
https://github.com/rinosaur681

This fork retains the original navigation-item matching, pruning, timing, and custom-label functionality. It adds configurable rounded navigation highlights, Windows accent or custom colors, transparency, pinned-item gutter coverage, and optional Home/Gallery divider suppression without changing TreeView row metrics.

## Credits

- **rinosaur681** — original Hide Home, Gallery & OneDrive in Explorer mod and the underlying navigation-item hiding functionality. Original source: https://github.com/ramensoftware/windhawk-mods/blob/main/mods/hide-home-gallery-explorer.wh.cpp
- **VitalSkib** — source inspiration and adapted drawing implementation for the rounded navigation highlight, from Explorer Visual Tweaks Dark: https://github.com/VitalSkib/explorer-visual-tweaks-dark. The original MIT copyright and permission notice is retained in the relevant source section.
- **jsasay** — independent maintenance, integration, and additional customization features in this fork: https://github.com/jsasay

This is a separately maintained fork, not an update published by the original author. Original authorship and third-party attribution are preserved above and in the relevant source sections.

## Release 1.0.0

- Establishes an independently maintained release with a distinct mod ID and name.
- Retains the original Home, Gallery, OneDrive, and custom-label hiding options.
- Adds configurable rounded hover/selection highlights with Windows accent or custom color and adjustable transparency.
- Supports pinned-item gutter coverage and a static highlight (no animation or polling timers).
- Suppresses the Home/Gallery divider through a draw hook, without changing TreeView item-height or spacing fields.
- Includes navigation-tree diagnostic logging for investigating unexpected item indentation.
- Guards UNICODE definitions to avoid macro-redefinition warnings.

## Original functionality retained

- Eliminates flashing: periodic scans do a dry-run first and only freeze/redraw when deletions are needed.
- Optional OneDrive toggle with configurable label.
- Custom items hiding with exact/contains/startsWith matching and case sensitivity options.
- Timing controls for initial pruning and periodic scans.

## Search keywords

Windows 11, File Explorer, Explorer sidebar, navigation pane, left navigation pane, hide Home, hide Gallery, hide OneDrive, custom navigation items, rounded hover highlight, accent color, transparency, Windhawk.

## Notes

- Locale: matching is text-based ("Home", "Gallery", "OneDrive"). Adjust the strings in the settings if your OS is not English (UK/US).
- No registry changes are made. Unload the mod to restore the items immediately.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- hide:
  - home: true
  - gallery: true
  - onedrive: true
  - homeText: Home
  - galleryText: Gallery
  - onedriveText: OneDrive
  - customEnabled: false
  - customText: ""
  - customList: ""          # comma/semicolon/newline-separated list (e.g., "Network; This PC")
  - matchMode: exact        # exact | contains | startsWith
  - caseSensitive: false
  $name: Items to hide
  $description: Toggle specific items and adjust their labels for non-English systems. To hide custom items, enable 'customEnabled', type one item in 'customText' or multiple in 'customList' (separated by comma/semicolon or newline), and choose match mode.

- timing:
  - scanIntervalMs: 300
  - initialDelayMs: 0
  $name: Timing
  $description: Scan interval and optional first-time delay (per window). Use 0ms delay to hide immediately with no flash; use 200–400ms if you prefer to wait for Explorer to finish its initial layout before pruning.

- highlight:
  - enabled: true
    $name: Enable rounded highlight
  - useAccentColor: true
    $name: Use Windows accent color
    $description: Turn off to use the custom color below.
  - customColor: "4CC2FF"
    $name: Custom color (RRGGBB)
  - transparency: 55
    $name: Transparency (0-100%)
    $description: 0 = opaque, 100 = invisible.
  - cornerRadius: 9
    $name: Corner radius (0-18)
  - buttonHeight: 28
    $name: Highlight height (18-40 px)
    $description: Changes only the painted highlight, never Explorer's row height.
  - horizontalInset: 4
    $name: Left inset (0-16 px)
  - rightInset: 0
    $name: Right inset (pin side, 0-16 px)
    $description: Keep this at 0 to extend the highlight behind pinned-item icons instead of ending at the pin.
  $name: Navigation item highlight
  $description: Rounded hover and selected backgrounds for the left navigation pane.
*/
// ==/WindhawkModSettings==

#ifndef UNICODE
#define UNICODE 1
#endif
#ifndef _UNICODE
#define _UNICODE 1
#endif

#include <windhawk_utils.h>
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <dwmapi.h>
#include <string>
#include <vector>
#include <unordered_set>
#include <unordered_map>
#include <cwctype>
#include <cwchar>
#include <algorithm>
#include <cmath>
#include <atomic>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "dwmapi.lib")

struct {
    bool hideHome;
    bool hideGallery;
    bool hideOneDrive;
    std::wstring homeText;
    std::wstring galleryText;
    std::wstring onedriveText;

    bool customEnabled;
    bool customCaseSensitive;
    int customMatchMode; // 0=exact, 1=contains, 2=startsWith
    std::vector<std::wstring> customTexts;

    int scanIntervalMs;   // how often to scan (ms)
    int initialDelayMs;   // per-window first-time delay before pruning (ms)
} g_settings;

// ExplorerFrame draws the navigation-pane separator through CNscTree::DrawDivider.
// Suppress only that paint call when both Home and Gallery are hidden. Unlike
// changing TVITEMEXW fields, this does not change item height, row spacing, or layout.
class CNscTree;
struct _TREEITEM;
using CNscTreeDrawDividerFn = void(__cdecl*)(CNscTree*, HDC, _TREEITEM*);
static CNscTreeDrawDividerFn g_drawDividerOriginal = nullptr;

static void __cdecl HookedDrawNavigationDivider(
    CNscTree* tree, HDC hdc, _TREEITEM* item) {
    if (g_settings.hideHome && g_settings.hideGallery) {
        return; // Do not paint the line; preserve Explorer's reserved space.
    }

    if (g_drawDividerOriginal) {
        g_drawDividerOriginal(tree, hdc, item);
    }
}

static bool InstallNavigationDividerHook() {
    HMODULE hExplorerFrame = LoadLibraryExW(
        L"ExplorerFrame.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!hExplorerFrame) {
        Wh_Log(L"[ExplorerNavigationPaneHider] Failed to load ExplorerFrame.dll (error %lu)",
               GetLastError());
        return false;
    }

    const WindhawkUtils::SYMBOL_HOOK hooks[] = {
        {
            { L"private: void __cdecl CNscTree::DrawDivider(struct HDC__ *,struct _TREEITEM *)" },
            &g_drawDividerOriginal,
            HookedDrawNavigationDivider,
            FALSE
        }
    };

    if (!WindhawkUtils::HookSymbols(
            hExplorerFrame, hooks, ARRAYSIZE(hooks))) {
        Wh_Log(L"[ExplorerNavigationPaneHider] Couldn't hook CNscTree::DrawDivider; divider will remain visible");
        return false;
    }

    Wh_Log(L"[ExplorerNavigationPaneHider] Navigation divider draw hook installed");
    return true;
}


// ---------------------------------------------------------------------------
// Navigation-pane hover/selection highlight renderer.
// The drawing approach is adapted from Explorer Visual Tweaks Dark by VitalS
// (MIT License): https://github.com/VitalSkib/explorer-visual-tweaks-dark
// Copyright (c) 2026 VitalSkib. Permission notice and disclaimer:
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions: the above copyright
// notice and this permission notice shall be included in all copies or
// substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS",
// WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
// THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
// NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
// LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF
// CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
// SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
// Only the visual background is replaced; TreeView item bounds and row metrics
// are never changed.
// ---------------------------------------------------------------------------
using GetThemeClassNameFn = HRESULT (WINAPI*)(HTHEME, LPWSTR, int);
using DrawThemeBackgroundFn = HRESULT (WINAPI*)(
    HTHEME, HDC, int, int, const RECT*, const RECT*);
using DrawThemeBackgroundExFn = HRESULT (WINAPI*)(
    HTHEME, HDC, int, int, const RECT*, const DTBGOPTS*);

static GetThemeClassNameFn g_getThemeClassName = nullptr;
static DrawThemeBackgroundFn g_drawThemeBackgroundOriginal = nullptr;
static DrawThemeBackgroundExFn g_drawThemeBackgroundExOriginal = nullptr;

static std::atomic<bool> g_highlightEnabled{true};
static std::atomic<bool> g_highlightUseAccent{true};
static std::atomic<COLORREF> g_highlightCustomColor{RGB(0x4C, 0xC2, 0xFF)};
static std::atomic<int> g_highlightTransparency{55};
static std::atomic<int> g_highlightRadius{9};
static std::atomic<int> g_highlightHeight{28};
static std::atomic<int> g_highlightInset{4};
static std::atomic<int> g_highlightRightInset{0};

struct HighlightBitmap {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previousBitmap = nullptr;
    int width = 0;
    int height = 0;
    int radius = 0;
    int opacity = 0;
    COLORREF color = 0;
};

static constexpr size_t kHighlightCacheCount = 24;
static HighlightBitmap g_highlightCache[kHighlightCacheCount];
static size_t g_highlightCacheNext = 0;
static SRWLOCK g_highlightCacheLock = SRWLOCK_INIT;

static bool IsTreeViewTheme(HTHEME theme) {
    if (!g_getThemeClassName || !theme)
        return false;

    wchar_t className[128] = {};
    if (FAILED(g_getThemeClassName(
            theme, className, static_cast<int>(ARRAYSIZE(className))))) {
        return false;
    }

    size_t length = wcslen(className);
    constexpr wchar_t expected[] = L"TreeView";
    constexpr size_t expectedLength = ARRAYSIZE(expected) - 1;
    if (length < expectedLength)
        return false;

    const wchar_t* tail = className + length - expectedLength;
    return _wcsicmp(tail, expected) == 0 &&
           (tail == className ||
            (tail - className >= 2 && tail[-2] == L':' && tail[-1] == L':'));
}

static COLORREF GetWindowsAccentColor() {
    DWORD argb = 0;
    BOOL opaque = FALSE;
    if (SUCCEEDED(DwmGetColorizationColor(&argb, &opaque))) {
        return RGB((argb >> 16) & 0xFF,
                   (argb >> 8) & 0xFF,
                   argb & 0xFF);
    }
    return GetSysColor(COLOR_HIGHLIGHT);
}

static void DestroyHighlightBitmap(HighlightBitmap& entry) {
    if (entry.dc && entry.previousBitmap) {
        SelectObject(entry.dc, entry.previousBitmap);
    }
    if (entry.bitmap) {
        DeleteObject(entry.bitmap);
    }
    if (entry.dc) {
        DeleteDC(entry.dc);
    }
    entry = {};
}

static bool CreateHighlightBitmap(
    HighlightBitmap& entry,
    int width,
    int height,
    int radius,
    COLORREF color,
    int opacity) {
    if (width <= 0 || height <= 0 || opacity <= 0)
        return false;

    HDC screenDc = GetDC(nullptr);
    if (!screenDc)
        return false;

    entry.dc = CreateCompatibleDC(screenDc);
    if (!entry.dc) {
        ReleaseDC(nullptr, screenDc);
        return false;
    }

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    entry.bitmap = CreateDIBSection(
        screenDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDc);

    if (!entry.bitmap || !bits) {
        DestroyHighlightBitmap(entry);
        return false;
    }

    entry.previousBitmap = SelectObject(entry.dc, entry.bitmap);
    if (!entry.previousBitmap || entry.previousBitmap == HGDI_ERROR) {
        entry.previousBitmap = nullptr;
        DestroyHighlightBitmap(entry);
        return false;
    }

    radius = std::clamp(radius, 0, std::min(width, height) / 2);
    auto* pixels = static_cast<DWORD*>(bits);
    constexpr int kSamples = 4;
    constexpr int kSampleCount = kSamples * kSamples;
    const BYTE red = GetRValue(color);
    const BYTE green = GetGValue(color);
    const BYTE blue = GetBValue(color);

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int covered = 0;
            for (int sy = 0; sy < kSamples; ++sy) {
                for (int sx = 0; sx < kSamples; ++sx) {
                    const float px = x + (sx + 0.5f) / kSamples;
                    const float py = y + (sy + 0.5f) / kSamples;
                    bool inside = true;
                    if (radius > 0) {
                        const float cx = std::clamp(
                            px, static_cast<float>(radius),
                            static_cast<float>(width - radius));
                        const float cy = std::clamp(
                            py, static_cast<float>(radius),
                            static_cast<float>(height - radius));
                        const float dx = px - cx;
                        const float dy = py - cy;
                        inside = dx * dx + dy * dy <=
                                 static_cast<float>(radius * radius);
                    }
                    if (inside)
                        ++covered;
                }
            }

            const float coverage = static_cast<float>(covered) / kSampleCount;
            const BYTE alpha = static_cast<BYTE>(std::lround(
                coverage * (opacity / 100.0f) * 255.0f));
            const BYTE premulRed = static_cast<BYTE>((red * alpha) / 255);
            const BYTE premulGreen = static_cast<BYTE>((green * alpha) / 255);
            const BYTE premulBlue = static_cast<BYTE>((blue * alpha) / 255);
            pixels[static_cast<size_t>(y) * width + x] =
                (DWORD(alpha) << 24) |
                (DWORD(premulRed) << 16) |
                (DWORD(premulGreen) << 8) |
                DWORD(premulBlue);
        }
    }

    entry.width = width;
    entry.height = height;
    entry.radius = radius;
    entry.opacity = opacity;
    entry.color = color;
    return true;
}

static HighlightBitmap* GetHighlightBitmapLocked(
    int width, int height, int radius, COLORREF color, int opacity) {
    for (auto& entry : g_highlightCache) {
        if (entry.bitmap && entry.width == width && entry.height == height &&
            entry.radius == radius && entry.color == color &&
            entry.opacity == opacity) {
            return &entry;
        }
    }

    HighlightBitmap& entry = g_highlightCache[
        g_highlightCacheNext++ % kHighlightCacheCount];
    DestroyHighlightBitmap(entry);
    if (!CreateHighlightBitmap(entry, width, height, radius, color, opacity))
        return nullptr;
    return &entry;
}

static void ClearHighlightCache() {
    AcquireSRWLockExclusive(&g_highlightCacheLock);
    for (auto& entry : g_highlightCache)
        DestroyHighlightBitmap(entry);
    g_highlightCacheNext = 0;
    ReleaseSRWLockExclusive(&g_highlightCacheLock);
}

static bool DrawNavigationHighlight(
    HDC hdc, const RECT* itemRect, const RECT* clipRect) {
    if (!hdc || !itemRect)
        return false;

    const int transparency = std::clamp(
        g_highlightTransparency.load(), 0, 100);
    const int opacity = 100 - transparency;
    if (opacity <= 0)
        return true; // Fully transparent: suppress native fill, keep layout.

    const int dpi = std::max(96, GetDeviceCaps(hdc, LOGPIXELSY));
    const int leftInset = MulDiv(g_highlightInset.load(), dpi, 96);
    const int rightInset = MulDiv(g_highlightRightInset.load(), dpi, 96);
    const int desiredHeight = MulDiv(g_highlightHeight.load(), dpi, 96);
    const int itemHeight = itemRect->bottom - itemRect->top;
    const int drawLeft = itemRect->left + leftInset;
    const int drawRight = itemRect->right - rightInset;
    const int width = drawRight - drawLeft;
    const int height = std::min(desiredHeight, itemHeight - MulDiv(2, dpi, 96));
    if (width <= 0 || height <= 0)
        return true;

    // Center a fixed-height pill inside the TreeView's item bounds. This makes
    // unusually tall rows look like the neighboring rows without resizing them.
    RECT drawRect = {};
    drawRect.left = drawLeft;
    drawRect.right = drawRight;
    const int centerY = (itemRect->top + itemRect->bottom) / 2;
    drawRect.top = centerY - height / 2;
    drawRect.bottom = drawRect.top + height;

    const COLORREF color = g_highlightUseAccent.load()
        ? GetWindowsAccentColor()
        : g_highlightCustomColor.load();
    const int radius = std::min(
        std::max(0, MulDiv(g_highlightRadius.load(), dpi, 96)),
        std::min(width, height) / 2);

    AcquireSRWLockExclusive(&g_highlightCacheLock);
    HighlightBitmap* bitmap = GetHighlightBitmapLocked(
        width, height, radius, color, opacity);
    if (!bitmap) {
        ReleaseSRWLockExclusive(&g_highlightCacheLock);
        return false;
    }

    const int savedDc = SaveDC(hdc);
    bool clipOk = savedDc != 0;
    if (clipOk && clipRect) {
        clipOk = IntersectClipRect(
            hdc, clipRect->left, clipRect->top,
            clipRect->right, clipRect->bottom) != ERROR;
    }

    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    const bool drawn = clipOk && AlphaBlend(
        hdc, drawRect.left, drawRect.top, width, height,
        bitmap->dc, 0, 0, width, height, blend);

    if (savedDc)
        RestoreDC(hdc, savedDc);
    ReleaseSRWLockExclusive(&g_highlightCacheLock);
    return drawn;
}

static bool IsNavigationTreeWindow(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd))
        return false;
    wchar_t className[64] = {};
    GetClassNameW(hwnd, className, ARRAYSIZE(className));
    return wcscmp(className, L"SysTreeView32") == 0;
}

// Explorer frequently paints TreeView items through a memory/buffered HDC.
// WindowFromDC therefore cannot reliably identify the originating control.
// Resolve the navigation TreeView from the actual pointer position instead.
static HWND FindNavigationTreeUnderCursor() {
    POINT cursor{};
    if (!GetCursorPos(&cursor))
        return nullptr;

    HWND hwnd = WindowFromPoint(cursor);
    for (HWND current = hwnd; current; current = GetParent(current)) {
        if (IsNavigationTreeWindow(current))
            return current;
    }

    return nullptr;
}

static HWND FindNavigationTreeForDrawing(HDC hdc) {
    // Use the owning HWND when the theme API supplied a window DC. Buffered
    // drawing often has no HWND, so fall back to the control under the cursor.
    HWND hwnd = hdc ? WindowFromDC(hdc) : nullptr;
    for (HWND current = hwnd; current; current = GetParent(current)) {
        if (IsNavigationTreeWindow(current))
            return current;
    }
    return FindNavigationTreeUnderCursor();
}

static bool IsNavigationHighlightState(int state) {
    return state == TREIS_HOT || state == TREIS_SELECTED ||
           state == TREIS_SELECTEDNOTFOCUS || state == TREIS_HOTSELECTED;
}

static bool TryDrawNavigationHighlight(
    HTHEME theme, HDC hdc, int part, int state,
    const RECT* rect, const RECT* clipRect) {
    if (!g_highlightEnabled.load() || part != TVP_TREEITEM ||
        !IsNavigationHighlightState(state) || !IsTreeViewTheme(theme)) {
        return false;
    }

    HWND tree = FindNavigationTreeForDrawing(hdc);
    if (!tree)
        return false;

    // Paint the highlight directly in the row Explorer is currently drawing.
    // No interpolation, timers, polling, or cross-row clipping: hover changes
    // immediately to the row under the pointer without adding UI lag.
    return DrawNavigationHighlight(hdc, rect, clipRect);
}

static HRESULT WINAPI DrawThemeBackgroundHook(
    HTHEME theme, HDC hdc, int part, int state,
    const RECT* rect, const RECT* clipRect) {
    if (TryDrawNavigationHighlight(theme, hdc, part, state, rect, clipRect))
        return S_OK;
    return g_drawThemeBackgroundOriginal(
        theme, hdc, part, state, rect, clipRect);
}

static HRESULT WINAPI DrawThemeBackgroundExHook(
    HTHEME theme, HDC hdc, int part, int state,
    const RECT* rect, const DTBGOPTS* options) {
    const RECT* clipRect = nullptr;
    if (options && (options->dwFlags & DTBG_CLIPRECT))
        clipRect = &options->rcClip;

    if (TryDrawNavigationHighlight(theme, hdc, part, state, rect, clipRect))
        return S_OK;
    return g_drawThemeBackgroundExOriginal(
        theme, hdc, part, state, rect, options);
}

static bool InstallNavigationHighlightHooks() {
    HMODULE uxTheme = GetModuleHandleW(L"uxtheme.dll");
    if (!uxTheme)
        uxTheme = LoadLibraryW(L"uxtheme.dll");
    if (!uxTheme) {
        Wh_Log(L"[ExplorerNavigationPaneHider] Couldn't load uxtheme.dll; custom highlight disabled");
        return false;
    }

    // GetThemeClass is a private UxTheme export used to distinguish TreeView
    // drawing from other themed controls.
    g_getThemeClassName = reinterpret_cast<GetThemeClassNameFn>(
        GetProcAddress(uxTheme, MAKEINTRESOURCEA(74)));
    FARPROC drawThemeBackground = GetProcAddress(
        uxTheme, "DrawThemeBackground");
    FARPROC drawThemeBackgroundEx = GetProcAddress(
        uxTheme, "DrawThemeBackgroundEx");

    if (!g_getThemeClassName || !drawThemeBackground ||
        !drawThemeBackgroundEx) {
        Wh_Log(L"[ExplorerNavigationPaneHider] Required UxTheme drawing exports not found; custom highlight disabled");
        return false;
    }

    if (!Wh_SetFunctionHook(
            reinterpret_cast<void*>(drawThemeBackground),
            reinterpret_cast<void*>(DrawThemeBackgroundHook),
            reinterpret_cast<void**>(&g_drawThemeBackgroundOriginal)) ||
        !Wh_SetFunctionHook(
            reinterpret_cast<void*>(drawThemeBackgroundEx),
            reinterpret_cast<void*>(DrawThemeBackgroundExHook),
            reinterpret_cast<void**>(&g_drawThemeBackgroundExOriginal))) {
        Wh_Log(L"[ExplorerNavigationPaneHider] Couldn't install UxTheme hooks; custom highlight disabled");
        return false;
    }

    Wh_Log(L"[ExplorerNavigationPaneHider] Rounded navigation highlight hooks installed");
    return true;
}

static volatile bool g_stopWorker = false;
static HANDLE g_workerThread = NULL;

// Track windows we've done the initial prune for
static std::unordered_set<HWND> g_prunedOnce;
// Track first-seen ticks for windows to honor initialDelayMs
static std::unordered_map<HWND, ULONGLONG> g_firstSeenTick;

// ---------------- Utilities ----------------

// Case-insensitive wide string compare (exact)
static bool iequals(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        wint_t ca = towlower(a[i]);
        wint_t cb = towlower(b[i]);
        if (ca != cb) return false;
    }
    return true;
}

static std::wstring trim(const std::wstring& s) {
    size_t i = 0, j = s.size();
    while (i < j && iswspace(s[i])) ++i;
    while (j > i && iswspace(s[j - 1])) --j;
    return s.substr(i, j - i);
}

static std::vector<std::wstring> split_multi(const std::wstring& s) {
    std::vector<std::wstring> out;
    std::wstring token;
    for (wchar_t ch : s) {
        if (ch == L',' || ch == L';' || ch == L'\n' || ch == L'\r') {
            std::wstring t = trim(token);
            if (!t.empty()) out.push_back(t);
            token.clear();
        } else {
            token.push_back(ch);
        }
    }
    std::wstring t = trim(token);
    if (!t.empty()) out.push_back(t);
    return out;
}

static bool equals_cs(const std::wstring& a, const std::wstring& b) {
    return a == b;
}

static bool contains_ci(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return false;
    std::wstring h(hay), n(needle);
    for (auto& c : h) c = towlower(c);
    for (auto& c : n) c = towlower(c);
    return h.find(n) != std::wstring::npos;
}

static bool startswith_ci(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return false;
    if (hay.size() < needle.size()) return false;
    for (size_t i = 0; i < needle.size(); ++i) {
        if (towlower(hay[i]) != towlower(needle[i])) return false;
    }
    return true;
}

static bool match_string(const std::wstring& text, const std::wstring& pattern, bool caseSensitive, int mode) {
    if (pattern.empty()) return false;
    if (caseSensitive) {
        switch (mode) {
        case 0: return equals_cs(text, pattern);
        case 1: return text.find(pattern) != std::wstring::npos;
        case 2: return text.rfind(pattern, 0) == 0; // startsWith
        default: return equals_cs(text, pattern);
        }
    } else {
        switch (mode) {
        case 0: return iequals(text, pattern);
        case 1: return contains_ci(text, pattern);
        case 2: return startswith_ci(text, pattern);
        default: return iequals(text, pattern);
        }
    }
}

// Recursively find a child window by class name
static HWND FindChildByClass(HWND parent, const wchar_t* cls) {
    for (HWND h = FindWindowEx(parent, NULL, NULL, NULL); h; h = FindWindowEx(parent, h, NULL, NULL)) {
        wchar_t c[256] = {};
        GetClassNameW(h, c, 255);
        if (wcscmp(c, cls) == 0) {
            return h;
        }
        HWND deeper = FindChildByClass(h, cls);
        if (deeper)
            return deeper;
    }
    return NULL;
}

// Enumerate top-level Explorer windows (CabinetWClass) belonging to THIS process
static std::vector<HWND> GetExplorerWindows() {
    struct EnumCtx {
        std::vector<HWND>* windows;
        DWORD pid;
    } ctx{};

    std::vector<HWND> result;
    ctx.windows = &result;
    ctx.pid = GetCurrentProcessId();

    EnumWindows([](HWND hwnd, LPARAM lParam)->BOOL {
        auto* ctx = reinterpret_cast<EnumCtx*>(lParam);

        // Only consider visible CabinetWClass windows
        wchar_t cls[256] = {};
        GetClassNameW(hwnd, cls, 255);
        if (wcscmp(cls, L"CabinetWClass") != 0 || !IsWindowVisible(hwnd)) {
            return TRUE;
        }

        // Filter by process ID to avoid touching other explorer.exe instances
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == ctx->pid) {
            ctx->windows->push_back(hwnd);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    return result;
}


// Get the navigation pane TreeView (SysTreeView32) inside a CabinetWClass window
static HWND GetExplorerNavTree(HWND explorerHwnd) {
    // Win11 Explorer typically contains a SysTreeView32 under multiple nested hosts.
    // We recursively search for the first SysTreeView32 we can find.
    return FindChildByClass(explorerHwnd, L"SysTreeView32");
}

// Get the text of a TreeView item
static std::wstring GetTreeItemText(HWND hTree, HTREEITEM hItem) {
    wchar_t buf[512];
    TVITEMW tvi = {};
    tvi.mask = TVIF_TEXT;
    tvi.hItem = hItem;
    tvi.pszText = buf;
    tvi.cchTextMax = ARRAYSIZE(buf);
    if (SendMessageW(hTree, TVM_GETITEMW, 0, (LPARAM)&tvi)) {
        return std::wstring(buf);
    }
    return L"";
}

// Log the Explorer TreeView hierarchy to diagnose the extra Desktop indent.
// Moving shell-owned TreeView nodes without knowing their real parent can break
// Explorer's internal node bookkeeping, so this is deliberately diagnostic.
static void LogNavigationTreeLayoutLevel(
    HWND hTree, HTREEITEM first, int depth, const std::wstring& parentText,
    int* logged) {
    for (HTREEITEM item = first; item && *logged < 80;
         item = (HTREEITEM)SendMessageW(
             hTree, TVM_GETNEXTITEM, TVGN_NEXT, (LPARAM)item)) {
        std::wstring text = GetTreeItemText(hTree, item);
        RECT bounds{};
        *reinterpret_cast<HTREEITEM*>(&bounds) = item;
        SendMessageW(hTree, TVM_GETITEMRECT, FALSE, (LPARAM)&bounds);
        Wh_Log(L"[ExplorerNavigationPaneHider] NavTree depth=%d x=%ld text='%ls' parent='%ls'",
               depth, bounds.left, text.c_str(), parentText.c_str());
        ++*logged;

        HTREEITEM child = (HTREEITEM)SendMessageW(
            hTree, TVM_GETNEXTITEM, TVGN_CHILD, (LPARAM)item);
        if (child)
            LogNavigationTreeLayoutLevel(hTree, child, depth + 1, text, logged);
        if (*logged >= 80)
            break;
    }
}

static void LogNavigationTreeLayout(HWND hTree) {
    if (!hTree)
        return;
    HTREEITEM root = (HTREEITEM)SendMessageW(
        hTree, TVM_GETNEXTITEM, TVGN_ROOT, 0);
    int logged = 0;
    Wh_Log(L"[ExplorerNavigationPaneHider] ---- Navigation TreeView hierarchy ----");
    if (root)
        LogNavigationTreeLayoutLevel(hTree, root, 0, L"<root>", &logged);
    Wh_Log(L"[ExplorerNavigationPaneHider] ---- End navigation TreeView hierarchy (%d rows) ----", logged);
}

// Scroll the nav tree to the top without selecting the first item.
// Selecting the root here would leave Desktop highlighted after pruning.
static void ScrollNavToTop(HWND hTree) {
    if (!hTree) return;

    HTREEITEM root = (HTREEITEM)SendMessageW(
        hTree, TVM_GETNEXTITEM, TVGN_ROOT, 0);
    if (root) {
        SendMessageW(hTree, TVM_ENSUREVISIBLE, 0, (LPARAM)root);
    }

    SendMessageW(hTree, WM_VSCROLL, SB_TOP, 0);
}

// Recursively delete or count matching items, return count affected
static int PruneItemsCount(HWND hTree, HTREEITEM hItem, bool deleteItems) {
    if (!hItem) return 0;

    int affected = 0;

    // Store siblings first (because deleting current affects sibling pointers)
    std::vector<HTREEITEM> siblings;
    for (HTREEITEM s = hItem; s != NULL; s = (HTREEITEM)SendMessageW(hTree, TVM_GETNEXTITEM, TVGN_NEXT, (LPARAM)s)) {
        siblings.push_back(s);
    }

    for (HTREEITEM s : siblings) {
        // Recurse into children first
        HTREEITEM child = (HTREEITEM)SendMessageW(hTree, TVM_GETNEXTITEM, TVGN_CHILD, (LPARAM)s);
        if (child) {
            affected += PruneItemsCount(hTree, child, deleteItems);
        }

        // Check this item's text
        std::wstring text = GetTreeItemText(hTree, s);

        // Built-ins: exact for Home/Gallery, contains for OneDrive (to catch “OneDrive – Personal” etc.)
        bool matchHome     = g_settings.hideHome     && match_string(text, g_settings.homeText,     false, 0);
        bool matchGallery  = g_settings.hideGallery  && match_string(text, g_settings.galleryText,  false, 0);
        bool matchOneDrive = g_settings.hideOneDrive && match_string(text, g_settings.onedriveText, false, 1);

        // Custom list: user-configurable match mode + case sensitivity
        bool matchCustom = false;
        if (g_settings.customEnabled && !g_settings.customTexts.empty()) {
            for (const auto& pat : g_settings.customTexts) {
                if (match_string(text, pat, g_settings.customCaseSensitive, g_settings.customMatchMode)) {
                    matchCustom = true;
                    break;
                }
            }
        }

        if (matchHome || matchGallery || matchOneDrive || matchCustom) {
            if (deleteItems) {
                SendMessageW(hTree, TVM_DELETEITEM, 0, (LPARAM)s);
            }
            ++affected;
            // (No need to process its children further; deletion removes the subtree)
        }
    }

    return affected;
}

// Remove items from a given TreeView, return true if anything changed
static bool RemoveHomeAndGallery(HWND hTree) {
    if (!hTree) return false;

    HTREEITEM root = (HTREEITEM)SendMessageW(hTree, TVM_GETNEXTITEM, TVGN_ROOT, 0);
    if (!root) return false;

    // First do a dry-run to check if anything would be removed.
    int wouldDelete = PruneItemsCount(hTree, root, false);
    if (wouldDelete <= 0) {
        // Nothing to do; avoid touching redraw or scroll = no flash
        return false;
    }

    // Freeze redraw to avoid flicker and unwanted auto-scroll during deletions
    SendMessageW(hTree, WM_SETREDRAW, FALSE, 0);
    int deleted = PruneItemsCount(hTree, root, true);
    SendMessageW(hTree, WM_SETREDRAW, TRUE, 0);

    if (deleted > 0) {
        // After modifying the tree, reposition to top
        ScrollNavToTop(hTree);
        InvalidateRect(hTree, nullptr, TRUE);
        UpdateWindow(hTree);
        Wh_Log(L"[ExplorerNavigationPaneHider] Pruned %d items and reset nav pane to top", deleted);
        return true;
    }

    return false;
}

// ---------------- Windhawk integration ----------------

static bool ParseHexColor(PCWSTR text, COLORREF* color) {
    if (!text || !color)
        return false;
    if (*text == L'#')
        ++text;
    if (wcslen(text) != 6)
        return false;
    wchar_t* end = nullptr;
    unsigned long value = wcstoul(text, &end, 16);
    if (!end || *end != L'\0')
        return false;
    *color = RGB((value >> 16) & 0xFF,
                 (value >> 8) & 0xFF,
                 value & 0xFF);
    return true;
}

static void LoadSettings() {
    // Items
    g_settings.hideHome     = !!Wh_GetIntSetting(L"hide.home");
    g_settings.hideGallery  = !!Wh_GetIntSetting(L"hide.gallery");
    g_settings.hideOneDrive = !!Wh_GetIntSetting(L"hide.onedrive");

    {
        PCWSTR s = Wh_GetStringSetting(L"hide.homeText");
        g_settings.homeText = s && *s ? s : L"Home";
        Wh_FreeStringSetting(s);
    }
    {
        PCWSTR s = Wh_GetStringSetting(L"hide.galleryText");
        g_settings.galleryText = s && *s ? s : L"Gallery";
        Wh_FreeStringSetting(s);
    }
    {
        PCWSTR s = Wh_GetStringSetting(L"hide.onedriveText");
        g_settings.onedriveText = s && *s ? s : L"OneDrive";
        Wh_FreeStringSetting(s);
    }

    // Custom options
    g_settings.customEnabled = !!Wh_GetIntSetting(L"hide.customEnabled");
    g_settings.customCaseSensitive = !!Wh_GetIntSetting(L"hide.caseSensitive");

    // matchMode: exact|contains|startsWith
    g_settings.customMatchMode = 0; // default exact
    if (PCWSTR s = Wh_GetStringSetting(L"hide.matchMode")) {
        if (s && *s) {
            if (wcscmp(s, L"contains") == 0) g_settings.customMatchMode = 1;
            else if (wcscmp(s, L"startsWith") == 0) g_settings.customMatchMode = 2;
        }
        Wh_FreeStringSetting(s);
    }

    g_settings.customTexts.clear();
    if (PCWSTR s1 = Wh_GetStringSetting(L"hide.customText")) {
        std::wstring t = trim(s1 ? s1 : L"");
        if (!t.empty()) g_settings.customTexts.push_back(t);
        Wh_FreeStringSetting(s1);
    }
    if (PCWSTR s2 = Wh_GetStringSetting(L"hide.customList")) {
        std::wstring lst = s2 ? s2 : L"";
        auto items = split_multi(lst);
        for (auto& it : items) g_settings.customTexts.push_back(it);
        Wh_FreeStringSetting(s2);
    }

    // Timing
    int interval = Wh_GetIntSetting(L"timing.scanIntervalMs");
    if (interval <= 0) {
        // Backward-compat: accept old key if present
        interval = Wh_GetIntSetting(L"hide.scanIntervalMs");
    }
    // Keep it responsive by default; clamp to sane bounds
    if (interval < 100) interval = 300;
    if (interval > 10000) interval = 10000;
    g_settings.scanIntervalMs = interval;

    int initDelay = Wh_GetIntSetting(L"timing.initialDelayMs");
    if (initDelay < 0) initDelay = 0;
    if (initDelay > 5000) initDelay = 5000;
    g_settings.initialDelayMs = initDelay;

    // Navigation highlight appearance. Transparency is expressed as percent
    // transparent (0 = opaque, 100 = invisible).
    g_highlightEnabled.store(!!Wh_GetIntSetting(L"highlight.enabled"));
    g_highlightUseAccent.store(!!Wh_GetIntSetting(L"highlight.useAccentColor"));
    int transparency = Wh_GetIntSetting(L"highlight.transparency");
    g_highlightTransparency.store(std::clamp(transparency, 0, 100));
    int radius = Wh_GetIntSetting(L"highlight.cornerRadius");
    g_highlightRadius.store(std::clamp(radius, 0, 18));
    int buttonHeight = Wh_GetIntSetting(L"highlight.buttonHeight");
    g_highlightHeight.store(std::clamp(buttonHeight, 18, 40));
    int horizontalInset = Wh_GetIntSetting(L"highlight.horizontalInset");
    g_highlightInset.store(std::clamp(horizontalInset, 0, 16));
    int rightInset = Wh_GetIntSetting(L"highlight.rightInset");
    g_highlightRightInset.store(std::clamp(rightInset, 0, 16));
    {
        COLORREF parsedColor = RGB(0x4C, 0xC2, 0xFF);
        PCWSTR colorText = Wh_GetStringSetting(L"highlight.customColor");
        ParseHexColor(colorText, &parsedColor);
        if (colorText)
            Wh_FreeStringSetting(colorText);
        g_highlightCustomColor.store(parsedColor);
    }

    Wh_Log(L"[ExplorerNavigationPaneHider] Settings: hideHome=%d hideGallery=%d hideOneDrive=%d customEnabled=%d customCount=%d matchMode=%d caseSensitive=%d scanInterval=%dms initialDelay=%dms highlight=%d accent=%d transparency=%d%% radius=%d height=%d leftInset=%d rightInset=%d",
        g_settings.hideHome, g_settings.hideGallery, g_settings.hideOneDrive,
        g_settings.customEnabled, (int)g_settings.customTexts.size(),
        g_settings.customMatchMode, g_settings.customCaseSensitive,
        g_settings.scanIntervalMs, g_settings.initialDelayMs,
        g_highlightEnabled.load(), g_highlightUseAccent.load(),
        g_highlightTransparency.load(), g_highlightRadius.load(),
        g_highlightHeight.load(), g_highlightInset.load(),
        g_highlightRightInset.load());
}

static void InvalidateExplorerNavigationTrees() {
    auto explorers = GetExplorerWindows();
    for (HWND explorer : explorers) {
        HWND tree = GetExplorerNavTree(explorer);
        if (tree && IsWindow(tree)) {
            InvalidateRect(tree, nullptr, TRUE);
            UpdateWindow(tree);
        }
    }
}

// Worker thread: handle first-time open cleanly, then periodic pruning
static DWORD WINAPI WorkerProc(LPVOID) {
    // Ensure comctl is initialized (for TreeView)
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_TREEVIEW_CLASSES };
    InitCommonControlsEx(&icc);

    while (!g_stopWorker) {
        auto explorers = GetExplorerWindows();

        // Clean up closed windows from the tracking sets
        {
            std::vector<HWND> toEraseOnce;
            for (HWND h : g_prunedOnce) {
                if (!IsWindow(h)) toEraseOnce.push_back(h);
            }
            for (HWND h : toEraseOnce) g_prunedOnce.erase(h);

            std::vector<HWND> toEraseSeen;
            for (auto& kv : g_firstSeenTick) {
                if (!IsWindow(kv.first)) toEraseSeen.push_back(kv.first);
            }
            for (HWND h : toEraseSeen) g_firstSeenTick.erase(h);
        }

        ULONGLONG now = GetTickCount64();

        for (HWND ex : explorers) {
            HWND tree = GetExplorerNavTree(ex);
            if (!tree || !IsWindow(tree)) continue;

            // First time we see this window: record the time
            if (g_firstSeenTick.find(ex) == g_firstSeenTick.end()) {
                g_firstSeenTick[ex] = now;
            }

            bool firstPassDone = (g_prunedOnce.find(ex) != g_prunedOnce.end());
            ULONGLONG elapsed = now - g_firstSeenTick[ex];

            if (!firstPassDone) {
                // Optional initial delay to let Explorer finish layout (configurable)
                if ((int)elapsed < g_settings.initialDelayMs) {
                    continue; // wait until delay elapses
                }

                // FIRST SIGHT: pin top, prune, pin top again — prevents scroll-to-bottom at open
                ScrollNavToTop(tree);

                SendMessageW(tree, WM_SETREDRAW, FALSE, 0);
                HTREEITEM root = (HTREEITEM)SendMessageW(tree, TVM_GETNEXTITEM, TVGN_ROOT, 0);
                if (root) (void)PruneItemsCount(tree, root, true);
                SendMessageW(tree, WM_SETREDRAW, TRUE, 0);

                LogNavigationTreeLayout(tree);
                ScrollNavToTop(tree);
                InvalidateRect(tree, nullptr, TRUE);
                UpdateWindow(tree);

                g_prunedOnce.insert(ex);
                Wh_Log(L"[ExplorerNavigationPaneHider] Initial prune done for window 0x%p", ex);
            } else {
                // Subsequent scans: prune only if items got re-added; avoid touching scroll when no change
                (void)RemoveHomeAndGallery(tree);
            }
        }

        // Sleep for the configured interval
        int delay = g_settings.scanIntervalMs;
        for (int ms = 0; ms < delay && !g_stopWorker; ms += 50) {
            Sleep(50);
        }
    }
    return 0;
}

BOOL Wh_ModInit() {
    LoadSettings();
    InstallNavigationHighlightHooks();
    InstallNavigationDividerHook();
    g_stopWorker = false;
    g_workerThread = CreateThread(nullptr, 0, WorkerProc, nullptr, 0, nullptr);
    return TRUE;
}

void Wh_ModUninit() {
    g_stopWorker = true;
    if (g_workerThread) {
        WaitForSingleObject(g_workerThread, 4000);
        CloseHandle(g_workerThread);
        g_workerThread = NULL;
    }
    g_prunedOnce.clear();
    g_firstSeenTick.clear();
    ClearHighlightCache();
}

void Wh_ModSettingsChanged() {
    LoadSettings();
    ClearHighlightCache();
    InvalidateExplorerNavigationTrees();
}
