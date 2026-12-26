// ============================================================================
//  ImageToASCII v3.2 CRT — конвертер изображений в ASCII-арт
//  CRT-terminal edition: dark matte UI, neon green, scanlines, presets,
//  live conversion (no Apply button), drag & drop, status line.
//  v3.1: app icon (resource 1) in taskbar, Alt-Tab and title bar.
//  v3.2: full matrix chrome — dark scrollbars, dark combo dropdown,
//        dark window background; no white elements left in the UI.
//  Means: C++ (Win32 API) + stb_image.h / stb_image_write.h (public domain)
// ============================================================================

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define NOMINMAX
#include "stb_image.h"
#include "stb_image_write.h"
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <string>
#include <vector>
#include <fstream>
#include <algorithm>
#include <cmath>

// ---------------------------- Control identifiers ---------------------------
#define IDC_OPEN    1001
#define IDC_SAVE    1002
#define IDC_COPY    1003
#define IDC_WIDTH   1004
#define IDC_INVERT  1005
#define IDC_OUT     1006
#define IDC_RAMP    1007
#define IDC_DITHER  1008
#define IDC_BRIGHT  1009
#define IDC_CONTR   1010
#define IDC_COLOR   1012
#define IDC_SAVEPNG 1013
#define IDC_STATUS  1014
#define IDC_PRE1    1015
#define IDC_PRE2    1016
#define IDC_PRE3    1017
#define IDC_PRE4    1018
#define IDT_CONVERT 1

// ---------------------------- CRT palette -----------------------------------
static const COLORREF C_BG       = RGB(2, 8, 10);     // matte black-green
static const COLORREF C_LINE     = RGB(15, 61, 46);   // frame / separator
static const COLORREF C_SCAN     = RGB(4, 20, 12);    // scanline tint
static const COLORREF C_NEON     = RGB(0, 232, 118);  // neon green
static const COLORREF C_DIM      = RGB(9, 168, 100);  // dim UI text
static const COLORREF C_FAINT    = RGB(8, 90, 56);    // labels
static const COLORREF C_AMBER    = RGB(255, 176, 32); // amber accent
static const COLORREF C_ARTBG    = RGB(1, 10, 6);     // art field background
static const COLORREF C_ARTTX    = RGB(0, 255, 136);  // art field text
static const COLORREF C_PAPERTX  = RGB(20, 20, 20);
static const COLORREF C_PAPERBG  = RGB(240, 240, 234);
static const COLORREF C_AMBERTX  = RGB(255, 176, 32);
static const COLORREF C_AMBERBG  = RGB(12, 7, 0);

// ---------------------------- Global state ----------------------------------
HWND g_hMain, g_hOut, g_hWidthEdit, g_hBright, g_hContr, g_hRamp;
HWND g_hOpen, g_hSave, g_hPng, g_hCopy, g_hStatus;
HWND g_hInv, g_hDit, g_hCol;
HWND g_hPre1, g_hPre2, g_hPre3, g_hPre4;
HICON  g_hIcon = NULL;                        // app icon (resource 1)
bool g_invert = false, g_dither = false, g_colored = false;
int  g_preset = 0;                            // 0 MATRIX, 1 AMBER, 2 PAPER, 3 BLOCKS
std::vector<unsigned char> g_pixels;          // image pixels (RGBA)
int  g_w = 0, g_h = 0;
std::wstring g_filePath;
std::vector<unsigned char> g_cellRGB;         // average cell colors (color PNG)
int  g_cols = 0;
std::wstring g_lastArt;
COLORREF g_artTx = C_ARTTX;
COLORREF g_artBg = C_ARTBG;
HBRUSH   g_artBrush = NULL;
HFONT  g_fontHead  = NULL;                    // Consolas -16 bold (title)
HFONT  g_fontUI    = NULL;                    // Consolas -13 (buttons, labels)
HFONT  g_fontField = NULL;                    // Consolas -12 (art field)
HFONT  g_fontSmall = NULL;                    // Consolas -11 (status)

// ---------------------------- Character palettes ----------------------------
struct Ramp { const wchar_t* name; const wchar_t* chars; };
static const Ramp RAMPS[] = {
    { L"STANDARD",  L" .':-+=*#%@" },
    { L"CLASSIC 70",L" .'`^\",:;Il!i><~+_-?][}{1)(|\\/tfjrxnuvczXYUJCLQ0OZmwqpdbkhao*#MW&8%B@$" },
    { L"MINIMAL",   L" .-@" },
    { L"BLOCKS",    L" ░▒▓█" },
    { L"BINARY",    L" .01" },
    { L"LETTER",    L" .:oa#@" },
};
static const int RAMP_COUNT = sizeof(RAMPS) / sizeof(RAMPS[0]);

// ---------------------------- Reading a whole file --------------------------
static std::vector<unsigned char> ReadFileBytes(const std::wstring& path) {
    std::vector<unsigned char> data;
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return data;
    f.seekg(0, std::ios::end);
    std::streamoff n = f.tellg();
    if (n > 0) {
        f.seekg(0, std::ios::beg);
        data.resize((size_t)n);
        f.read(reinterpret_cast<char*>(data.data()), n);
    }
    return data;
}

// ---------------------------- Image -> ASCII --------------------------------
static std::wstring ToAscii(const unsigned char* px, int w, int h, int targetW,
                            const std::wstring& ramp, bool invert, bool dither,
                            int brightness, int contrast,
                            std::vector<unsigned char>* cellColor) {
    std::wstring out;
    int n = (int)ramp.size();
    if (w <= 0 || h <= 0 || targetW <= 0 || n < 2) return out;

    int targetH = (int)((double)h * targetW / w * 0.5);   // aspect fix
    if (targetH < 1) targetH = 1;

    double factor = (100.0 + contrast) / 100.0;

    std::vector<double> grid((size_t)targetW * targetH);
    if (cellColor) cellColor->assign((size_t)targetW * targetH * 3, 255);

    for (int cy = 0; cy < targetH; cy++) {
        for (int cx = 0; cx < targetW; cx++) {
            int x0 = (int)((double)cx * w / targetW);
            int x1 = (int)((double)(cx + 1) * w / targetW);
            int y0 = (int)((double)cy * h / targetH);
            int y1 = (int)((double)(cy + 1) * h / targetH);
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;

            double sum = 0, r = 0, g = 0, b = 0;
            int cnt = 0;
            for (int y = y0; y < y1 && y < h; y++) {
                for (int x = x0; x < x1 && x < w; x++) {
                    const unsigned char* p = px + ((size_t)y * w + x) * 4;
                    double lum = 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2];
                    if (p[3] < 128) lum = 255;
                    sum += lum;
                    r += p[0]; g += p[1]; b += p[2];
                    cnt++;
                }
            }
            double lum = cnt ? sum / cnt : 255.0;
            lum = (lum - 128.0) * factor + 128.0 + brightness;
            if (lum < 0) lum = 0;
            if (lum > 255) lum = 255;
            grid[(size_t)cy * targetW + cx] = lum;

            if (cellColor && cnt) {
                (*cellColor)[((size_t)cy * targetW + cx) * 3 + 0] =
                    (unsigned char)std::min(255.0, std::max(0.0, r / cnt));
                (*cellColor)[((size_t)cy * targetW + cx) * 3 + 1] =
                    (unsigned char)std::min(255.0, std::max(0.0, g / cnt));
                (*cellColor)[((size_t)cy * targetW + cx) * 3 + 2] =
                    (unsigned char)std::min(255.0, std::max(0.0, b / cnt));
            }
        }
    }

    for (int cy = 0; cy < targetH; cy++) {
        for (int cx = 0; cx < targetW; cx++) {
            double old = grid[(size_t)cy * targetW + cx];
            int idx = (int)(old / 255.0 * (n - 1) + 0.5);
            if (idx < 0) idx = 0;
            if (idx > n - 1) idx = n - 1;

            if (dither) {
                double newv = (double)idx * 255.0 / (n - 1);
                double err = old - newv;
                if (cx + 1 < targetW)
                    grid[(size_t)cy * targetW + cx + 1] += err * 7.0 / 16.0;
                if (cy + 1 < targetH) {
                    if (cx > 0)
                        grid[(size_t)(cy + 1) * targetW + cx - 1] += err * 3.0 / 16.0;
                    grid[(size_t)(cy + 1) * targetW + cx] += err * 5.0 / 16.0;
                    if (cx + 1 < targetW)
                        grid[(size_t)(cy + 1) * targetW + cx + 1] += err * 1.0 / 16.0;
                }
            }

            if (invert) idx = (n - 1) - idx;
            out += ramp[idx];
        }
        out += L"\r\n";
    }
    return out;
}

// ---------------------------- UI helpers ------------------------------------
static std::wstring CurrentRamp() {
    int sel = (int)SendMessageW(g_hRamp, CB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= RAMP_COUNT) sel = 0;
    return RAMPS[sel].chars;
}
static int CurrentWidth() {
    wchar_t buf[32] = L"";
    GetWindowTextW(g_hWidthEdit, buf, 32);
    int v = _wtoi(buf);
    if (v < 10)  v = 10;
    if (v > 400) v = 400;
    return v;
}
static int EditInt(HWND h) {
    wchar_t b[32] = L"";
    GetWindowTextW(h, b, 32);
    int v = _wtoi(b);
    if (v < -100) v = -100;
    if (v > 100)  v = 100;
    return v;
}
static void SetStatus(const std::wstring& s) {
    if (g_hStatus) SetWindowTextW(g_hStatus, s.c_str());
}
static void SetArtColors(COLORREF tx, COLORREF bg) {
    g_artTx = tx; g_artBg = bg;
    if (g_artBrush) { DeleteObject(g_artBrush); g_artBrush = NULL; }
    g_artBrush = CreateSolidBrush(bg);
    if (g_hOut) InvalidateRect(g_hOut, NULL, TRUE);
}
static void ScheduleConvert(HWND hWnd) {
    SetTimer(hWnd, IDT_CONVERT, 150, NULL);   // debounce: last change wins
}
static void RunConversion(HWND hWnd) {
    if (g_pixels.empty()) {
        SetStatus(L"open an image first (drag & drop or [OPEN])");
        return;
    }
    g_cols = CurrentWidth();
    g_lastArt = ToAscii(g_pixels.data(), g_w, g_h, g_cols, CurrentRamp(),
                        g_invert, g_dither, EditInt(g_hBright), EditInt(g_hContr),
                        &g_cellRGB);
    SetWindowTextW(g_hOut, g_lastArt.c_str());
    int rows = g_cols > 0 ? (int)(g_lastArt.size() / (g_cols + 2)) : 0;
    wchar_t b[160];
    wsprintfW(b, L"file: %s   res: %d x %d   chars: %d",
              g_filePath.empty() ? L"sample" : g_filePath.c_str(),
              g_cols, rows, g_cols * rows);
    SetStatus(b);
}

// ---------------------------- Image loading ---------------------------------
static void LoadImageFromPath(HWND hWnd, const std::wstring& file) {
    std::vector<unsigned char> bytes = ReadFileBytes(file);
    if (bytes.empty()) { SetStatus(L"error: cannot read file"); return; }
    int w = 0, h = 0, comp = 0;
    unsigned char* px = stbi_load_from_memory(bytes.data(), (int)bytes.size(),
                                              &w, &h, &comp, 4);
    if (!px) { SetStatus(L"error: unsupported format or broken file"); return; }
    g_pixels.assign(px, px + (size_t)w * h * 4);
    g_w = w; g_h = h;
    g_filePath = file;
    stbi_image_free(px);
    RunConversion(hWnd);
}

static void LoadImageFile(HWND hWnd) {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hWnd;
    ofn.lpstrFilter = L"Images (*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tga)\0"
                      L"*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tga\0"
                      L"All files (*.*)\0*.*\0";
    ofn.lpstrFile   = file;
    ofn.nMaxFile    = MAX_PATH;
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;
    LoadImageFromPath(hWnd, file);
}

// ---------------------------- Export: TXT -----------------------------------
static void SaveTxt(HWND hWnd) {
    int len = GetWindowTextLengthW(g_hOut);
    if (len <= 0 || g_lastArt.empty()) { SetStatus(L"nothing to save"); return; }
    std::wstring text(len, L'\0');
    GetWindowTextW(g_hOut, &text[0], len + 1);

    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hWnd;
    ofn.lpstrFilter = L"Text file (*.txt)\0*.txt\0";
    ofn.lpstrFile   = file;
    ofn.nMaxFile    = MAX_PATH;
    ofn.lpstrDefExt = L"txt";
    ofn.Flags       = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&ofn)) return;

    int need = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(),
                                   NULL, 0, NULL, NULL);
    std::string utf8((size_t)need, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(),
                        &utf8[0], need, NULL, NULL);
    std::ofstream f(file, std::ios::binary);
    if (!f) { SetStatus(L"error: cannot create file"); return; }
    const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    f.write((const char*)bom, 3);
    f.write(utf8.data(), (std::streamsize)utf8.size());
    SetStatus(L"saved: TXT");
}

// ---------------------------- Export: PNG -----------------------------------
static void SavePng(HWND hWnd) {
    if (g_lastArt.empty()) { SetStatus(L"nothing to save"); return; }
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hWnd;
    ofn.lpstrFilter = L"PNG image (*.png)\0*.png\0";
    ofn.lpstrFile   = file;
    ofn.nMaxFile    = MAX_PATH;
    ofn.lpstrDefExt = L"png";
    ofn.Flags       = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&ofn)) return;

    std::vector<std::wstring> lines;
    std::wstring cur;
    for (wchar_t c : g_lastArt) {
        if (c == L'\n') { lines.push_back(cur); cur.clear(); }
        else cur += c;
    }
    if (!cur.empty()) lines.push_back(cur);

    int cols = g_cols > 0 ? g_cols : 1;
    const int cw = 8, chh = 16, margin = 16;
    size_t maxLen = 0;
    for (auto& l : lines) maxLen = std::max(maxLen, l.size());
    int W = (int)maxLen * cw + margin * 2;
    int H = (int)lines.size() * chh + margin * 2;

    HDC screen = GetDC(NULL);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = W;
    bi.bmiHeader.biHeight      = -H;
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = NULL;
    HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);

    DWORD bgR = GetRValue(g_artBg), bgG = GetGValue(g_artBg), bgB = GetBValue(g_artBg);
    for (int y = 0; y < H; y++) {
        unsigned char* row = (unsigned char*)bits + (size_t)y * W * 4;
        for (int x = 0; x < W; x++) {
            row[x * 4 + 0] = (unsigned char)bgB;
            row[x * 4 + 1] = (unsigned char)bgG;
            row[x * 4 + 2] = (unsigned char)bgR;
            row[x * 4 + 3] = 255;
        }
    }

    HFONT font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    HFONT oldFont = (HFONT)SelectObject(mem, font);
    SetBkMode(mem, TRANSPARENT);

    for (int y = 0; y < (int)lines.size(); y++) {
        if (g_colored && g_cellRGB.size() == (size_t)cols * lines.size() * 3) {
            for (int x = 0; x < (int)lines[y].size() && x < cols; x++) {
                const unsigned char* c = &g_cellRGB[((size_t)y * cols + x) * 3];
                SetTextColor(mem, RGB(c[0], c[1], c[2]));
                TextOutW(mem, margin + x * cw, margin + y * chh, &lines[y][x], 1);
            }
        } else {
            SetTextColor(mem, g_artTx);
            TextOutW(mem, margin, margin + y * chh, lines[y].c_str(),
                     (int)lines[y].size());
        }
    }
    GdiFlush();

    std::vector<unsigned char> rgb((size_t)W * H * 3);
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            const unsigned char* s = (unsigned char*)bits + ((size_t)y * W + x) * 4;
            rgb[((size_t)y * W + x) * 3 + 0] = s[2];
            rgb[((size_t)y * W + x) * 3 + 1] = s[1];
            rgb[((size_t)y * W + x) * 3 + 2] = s[0];
        }
    }

    SelectObject(mem, oldFont);
    SelectObject(mem, oldBmp);
    DeleteObject(font);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(NULL, screen);

    const char* tmpA = "C:\\Users\\Public\\ascii_art_tmp.png";
    const wchar_t* tmpW = L"C:\\Users\\Public\\ascii_art_tmp.png";
    if (!stbi_write_png(tmpA, W, H, 3, rgb.data(), W * 3)) {
        SetStatus(L"error: cannot write PNG");
        return;
    }
    DeleteFileW(file);
    if (!MoveFileW(tmpW, file)) {
        CopyFileW(tmpW, file, FALSE);
        DeleteFileW(tmpW);
    }
    SetStatus(L"saved: PNG");
}

// ---------------------------- Export: clipboard -----------------------------
static void CopyResult(HWND hWnd) {
    int len = GetWindowTextLengthW(g_hOut);
    if (len <= 0 || g_lastArt.empty()) { SetStatus(L"nothing to copy"); return; }
    std::wstring text(len, L'\0');
    GetWindowTextW(g_hOut, &text[0], len + 1);
    if (!OpenClipboard(hWnd)) return;
    EmptyClipboard();
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (size_t)(len + 1) * sizeof(wchar_t));
    if (h) {
        wchar_t* p = (wchar_t*)GlobalLock(h);
        if (p) {
            memcpy(p, text.c_str(), (size_t)(len + 1) * sizeof(wchar_t));
            GlobalUnlock(h);
            SetClipboardData(CF_UNICODETEXT, h);
        }
    }
    CloseClipboard();
    SetStatus(L"copied to clipboard");
}

// ---------------------------- Matrix chrome ---------------------------------
// Полностью тёмное оформление: скроллбары и выпадающие списки Windows прячет
// за недокументированными точками входа uxtheme. Разрешаем их динамически -
// на старых сборках просто останутся классические скроллбары.
typedef int  (WINAPI *SetPreferredAppModeFn)(int);
typedef int  (WINAPI *AllowDarkModeForWindowFn)(HWND, int);
typedef void (WINAPI *FlushMenuThemesFn)(void);

static void EnableDarkChrome(HWND h) {
    HMODULE ux = GetModuleHandleW(L"uxtheme.dll");
    if (!ux) return;
    AllowDarkModeForWindowFn allow = (AllowDarkModeForWindowFn)
        (void*)GetProcAddress(ux, MAKEINTRESOURCEA(133));   // Win10 1903+
    if (!allow) allow = (AllowDarkModeForWindowFn)
        (void*)GetProcAddress(ux, MAKEINTRESOURCEA(104));   // Win10 1809
    if (allow) allow(h, 1);
    SetWindowTheme(h, L"Explorer", NULL);                   // тёмные скроллбары
}

// ---------------------------- CRT drawing -----------------------------------
static void DrawCRTButton(HDC hdc, RECT rc, const wchar_t* text, bool active) {
    HBRUSH bg = CreateSolidBrush(C_BG);
    HPEN  pn = CreatePen(PS_SOLID, 1, active ? C_NEON : C_LINE);
    HPEN oPen = (HPEN)SelectObject(hdc, pn);
    HBRUSH oBr = (HBRUSH)SelectObject(hdc, bg);
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, oPen);
    SelectObject(hdc, oBr);
    DeleteObject(pn);
    DeleteObject(bg);

    SetBkMode(hdc, TRANSPARENT);
    HFONT of = (HFONT)SelectObject(hdc, g_fontUI);
    SetTextColor(hdc, active ? C_NEON : C_DIM);
    DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, of);
}

static void DrawCRTCheck(HDC hdc, RECT rc, bool checked, const wchar_t* text) {
    SetBkMode(hdc, TRANSPARENT);
    HFONT of = (HFONT)SelectObject(hdc, g_fontUI);
    wchar_t line[64];
    wsprintfW(line, L"[%c] %s", checked ? L'X' : L' ', text);
    SetTextColor(hdc, checked ? C_NEON : C_DIM);
    RECT tr = rc;
    DrawTextW(hdc, line, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, of);
}

static void PaintCRTWindow(HWND hWnd, HDC hdc) {
    RECT rc;
    GetClientRect(hWnd, &rc);
    int W = rc.right, H = rc.bottom;

    HBRUSH bg = CreateSolidBrush(C_BG);
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    // scanlines
    HPEN sl = CreatePen(PS_SOLID, 1, C_SCAN);
    HPEN oPen = (HPEN)SelectObject(hdc, sl);
    for (int y = 56; y < H - 60; y += 3) {
        MoveToEx(hdc, 10, y, NULL);
        LineTo(hdc, W - 10, y);
    }
    SelectObject(hdc, oPen);
    DeleteObject(sl);

    // neon frame
    HPEN fr = CreatePen(PS_SOLID, 1, C_LINE);
    oPen = (HPEN)SelectObject(hdc, fr);
    HBRUSH oBr = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, 0, 0, W, H);
    MoveToEx(hdc, 10, 52, NULL); LineTo(hdc, W - 10, 52);
    MoveToEx(hdc, 10, H - 58, NULL); LineTo(hdc, W - 10, H - 58);
    SelectObject(hdc, oPen);
    DeleteObject(fr);

    // title with fake chromatic split
    SetBkMode(hdc, TRANSPARENT);
    if (g_hIcon) DrawIconEx(hdc, 14, 14, g_hIcon, 24, 24, 0, NULL, DI_NORMAL);
    HFONT of = (HFONT)SelectObject(hdc, g_fontHead);
    RECT t1 = { 50, 8, W - 220, 46 };
    SetTextColor(hdc, RGB(255, 0, 124));
    DrawTextW(hdc, L"IMG >> ASCII v3.2 CRT", -1, &t1,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    RECT t2 = { 48, 6, W - 222, 44 };
    SetTextColor(hdc, C_NEON);
    DrawTextW(hdc, L"IMG >> ASCII v3.2 CRT", -1, &t2,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, g_fontSmall);
    SetTextColor(hdc, C_FAINT);
    RECT tag = { W - 210, 14, W - 60, 40 };
    DrawTextW(hdc, L"[TTY/1  LOCAL  x64]", -1, &tag,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // close button [ X ]
    RECT xb = { W - 46, 10, W - 14, 42 };
    HPEN xp = CreatePen(PS_SOLID, 1, C_LINE);
    oPen = (HPEN)SelectObject(hdc, xp);
    HBRUSH xb2 = CreateSolidBrush(C_BG);
    oBr = (HBRUSH)SelectObject(hdc, xb2);
    Rectangle(hdc, xb.left, xb.top, xb.right, xb.bottom);
    SelectObject(hdc, oPen);
    SelectObject(hdc, oBr);
    DeleteObject(xp);
    DeleteObject(xb2);
    HFONT xf = (HFONT)SelectObject(hdc, g_fontUI);
    SetTextColor(hdc, C_DIM);
    RECT xr = xb;
    DrawTextW(hdc, L"X", -1, &xr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, of);
}

// ---------------------------- Controls --------------------------------------
static void CreateControls(HWND hWnd) {
    g_hPre1 = CreateWindowW(L"BUTTON", L"MATRIX",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        14, 64, 110, 30, hWnd, (HMENU)IDC_PRE1, NULL, NULL);
    g_hPre2 = CreateWindowW(L"BUTTON", L"AMBER",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        130, 64, 110, 30, hWnd, (HMENU)IDC_PRE2, NULL, NULL);
    g_hPre3 = CreateWindowW(L"BUTTON", L"PAPER",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        246, 64, 110, 30, hWnd, (HMENU)IDC_PRE3, NULL, NULL);
    g_hPre4 = CreateWindowW(L"BUTTON", L"BLOCKS",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        362, 64, 110, 30, hWnd, (HMENU)IDC_PRE4, NULL, NULL);

    g_hOpen = CreateWindowW(L"BUTTON", L"[ OPEN ]",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        14, 106, 130, 30, hWnd, (HMENU)IDC_OPEN, NULL, NULL);

    CreateWindowW(L"STATIC", L"WIDTH 10-400:",
        WS_CHILD | WS_VISIBLE, 160, 112, 120, 20, hWnd, NULL, NULL, NULL);
    g_hWidthEdit = CreateWindowW(L"EDIT", L"120",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        288, 108, 64, 26, hWnd, (HMENU)IDC_WIDTH, NULL, NULL);

    CreateWindowW(L"STATIC", L"BRIGHT -100..100:",
        WS_CHILD | WS_VISIBLE, 364, 112, 150, 20, hWnd, NULL, NULL, NULL);
    g_hBright = CreateWindowW(L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        520, 108, 64, 26, hWnd, (HMENU)IDC_BRIGHT, NULL, NULL);

    CreateWindowW(L"STATIC", L"CONTR -100..100:",
        WS_CHILD | WS_VISIBLE, 596, 112, 150, 20, hWnd, NULL, NULL, NULL);
    g_hContr = CreateWindowW(L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        752, 108, 64, 26, hWnd, (HMENU)IDC_CONTR, NULL, NULL);

    CreateWindowW(L"STATIC", L"PALETTE:",
        WS_CHILD | WS_VISIBLE, 14, 156, 90, 20, hWnd, NULL, NULL, NULL);
    g_hRamp = CreateWindowW(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        104, 152, 250, 300, hWnd, (HMENU)IDC_RAMP, NULL, NULL);
    for (int i = 0; i < RAMP_COUNT; i++)
        SendMessageW(g_hRamp, CB_ADDSTRING, 0, (LPARAM)RAMPS[i].name);
    SendMessageW(g_hRamp, CB_SETCURSEL, 0, 0);

    g_hInv = CreateWindowW(L"BUTTON", L"INVERT",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        380, 148, 130, 28, hWnd, (HMENU)IDC_INVERT, NULL, NULL);
    g_hDit = CreateWindowW(L"BUTTON", L"DITHER",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        516, 148, 130, 28, hWnd, (HMENU)IDC_DITHER, NULL, NULL);
    g_hCol = CreateWindowW(L"BUTTON", L"COLOR PNG",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        652, 148, 150, 28, hWnd, (HMENU)IDC_COLOR, NULL, NULL);

    g_hOut = CreateWindowW(L"EDIT", L"NO SIGNAL",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
        ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
        14, 192, 962, 400, hWnd, (HMENU)IDC_OUT, NULL, NULL);

    g_hSave = CreateWindowW(L"BUTTON", L"[ SAVE TXT ]",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        14, 630, 150, 30, hWnd, (HMENU)IDC_SAVE, NULL, NULL);
    g_hPng = CreateWindowW(L"BUTTON", L"[ SAVE PNG ]",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        170, 630, 150, 30, hWnd, (HMENU)IDC_SAVEPNG, NULL, NULL);
    g_hCopy = CreateWindowW(L"BUTTON", L"[ COPY ]",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        326, 630, 130, 30, hWnd, (HMENU)IDC_COPY, NULL, NULL);

    g_hStatus = CreateWindowW(L"STATIC", L"ready. drag & drop an image here.",
        WS_CHILD | WS_VISIBLE,
        470, 636, 510, 20, hWnd, (HMENU)IDC_STATUS, NULL, NULL);

    g_fontHead  = CreateFontW(-16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    g_fontUI    = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    g_fontField = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    g_fontSmall = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

    SendMessageW(g_hOut,       WM_SETFONT, (WPARAM)g_fontField, TRUE);
    SendMessageW(g_hWidthEdit, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    SendMessageW(g_hBright,    WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    SendMessageW(g_hContr,     WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    SendMessageW(g_hRamp,      WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    SendMessageW(g_hStatus,    WM_SETFONT, (WPARAM)g_fontSmall, TRUE);

    // матричный хром: тёмные скроллбары поля вывода и выпадающего списка
    EnableDarkChrome(g_hOut);
    EnableDarkChrome(g_hRamp);

    DragAcceptFiles(hWnd, TRUE);
}

static void LayoutControls(HWND hWnd) {
    RECT rc; GetClientRect(hWnd, &rc);
    int W = rc.right, H = rc.bottom;
    MoveWindow(g_hOut, 14, 192, W - 28, H - 252, TRUE);
    MoveWindow(g_hSave, 14, H - 52, 150, 30, TRUE);
    MoveWindow(g_hPng, 170, H - 52, 150, 30, TRUE);
    MoveWindow(g_hCopy, 326, H - 52, 130, 30, TRUE);
    MoveWindow(g_hStatus, 470, H - 46, W - 490, 20, TRUE);
}

// ---------------------------- Message handling ------------------------------
static int rc_width(HWND hWnd);

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            CreateControls(hWnd);
            DragAcceptFiles(hWnd, TRUE);
            return 0;

        case WM_DROPFILES: {
            wchar_t file[MAX_PATH] = L"";
            HDROP drop = (HDROP)wp;
            if (DragQueryFileW(drop, 0, file, MAX_PATH)) {
                LoadImageFromPath(hWnd, file);
            }
            DragFinish(drop);
            return 0;
        }

        case WM_TIMER:
            if (wp == IDT_CONVERT) {
                KillTimer(hWnd, IDT_CONVERT);
                RunConversion(hWnd);
            }
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);
            PaintCRTWindow(hWnd, hdc);
            EndPaint(hWnd, &ps);
            return 0;
        }

        case WM_SIZE:
            LayoutControls(hWnd);
            InvalidateRect(hWnd, NULL, TRUE);
            return 0;

        case WM_NCHITTEST: {
            LRESULT base = DefWindowProcW(hWnd, msg, wp, lp);
            if (base == HTCLIENT) {
                POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
                ScreenToClient(hWnd, &pt);
                if (pt.y >= 6 && pt.y <= 48 &&
                    pt.x >= 6 && pt.x <= (int)rc_width(hWnd) - 60)
                    return HTCAPTION;
            }
            return base;
        }

        case WM_LBUTTONDOWN: {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            RECT rc; GetClientRect(hWnd, &rc);
            RECT xb = { rc.right - 46, 10, rc.right - 14, 42 };
            if (PtInRect(&xb, pt)) PostMessageW(hWnd, WM_CLOSE, 0, 0);
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wp);
            int notif = HIWORD(wp);
            HWND ctl = (HWND)lp;

            if (id == IDC_OPEN)  LoadImageFile(hWnd);
            if (id == IDC_SAVE)  SaveTxt(hWnd);
            if (id == IDC_SAVEPNG) SavePng(hWnd);
            if (id == IDC_COPY)  CopyResult(hWnd);

            if (id == IDC_INVERT)  { g_invert  = !g_invert;  InvalidateRect(g_hInv, NULL, TRUE); RunConversion(hWnd); }
            if (id == IDC_DITHER)  { g_dither  = !g_dither;  InvalidateRect(g_hDit, NULL, TRUE); RunConversion(hWnd); }
            if (id == IDC_COLOR)   { g_colored = !g_colored; InvalidateRect(g_hCol, NULL, TRUE); }

            if (id == IDC_PRE1) { g_preset = 0; SetArtColors(C_ARTTX, C_ARTBG);
                SendMessageW(g_hRamp, CB_SETCURSEL, 0, 0); g_invert = false;
                InvalidateRect(g_hInv, NULL, TRUE); RunConversion(hWnd); }
            if (id == IDC_PRE2) { g_preset = 1; SetArtColors(C_AMBERTX, C_AMBERBG);
                SendMessageW(g_hRamp, CB_SETCURSEL, 0, 0); g_invert = false;
                InvalidateRect(g_hInv, NULL, TRUE); RunConversion(hWnd); }
            if (id == IDC_PRE3) { g_preset = 2; SetArtColors(C_PAPERTX, C_PAPERBG);
                SendMessageW(g_hRamp, CB_SETCURSEL, 0, 0); g_invert = false;
                InvalidateRect(g_hInv, NULL, TRUE); RunConversion(hWnd); }
            if (id == IDC_PRE4) { g_preset = 3; SetArtColors(C_ARTTX, C_ARTBG);
                SendMessageW(g_hRamp, CB_SETCURSEL, 3, 0); g_invert = false;
                InvalidateRect(g_hInv, NULL, TRUE); RunConversion(hWnd); }
            for (int p = 0; p < 4; p++) {
                HWND h = (p == 0) ? g_hPre1 : (p == 1) ? g_hPre2 :
                         (p == 2) ? g_hPre3 : g_hPre4;
                InvalidateRect(h, NULL, TRUE);
            }

            bool live = (ctl == g_hWidthEdit && notif == EN_CHANGE) ||
                        (ctl == g_hBright   && notif == EN_CHANGE) ||
                        (ctl == g_hContr    && notif == EN_CHANGE) ||
                        (ctl == g_hRamp     && notif == CBN_SELCHANGE);
            if (live) ScheduleConvert(hWnd);
            return 0;
        }

        case WM_CTLCOLORLISTBOX: {
            // тёмный выпадающий список палитр
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, C_NEON);
            SetBkColor(hdc, RGB(4, 16, 10));
            static HBRUSH lb1 = CreateSolidBrush(RGB(4, 16, 10));
            return (LRESULT)lb1;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wp;
            HWND h = (HWND)lp;
            if (h == g_hStatus) {
                SetTextColor(hdc, C_FAINT);
                SetBkColor(hdc, C_BG);
                static HBRUSH s1 = CreateSolidBrush(C_BG);
                return (LRESULT)s1;
            }
            SetTextColor(hdc, C_FAINT);
            SetBkColor(hdc, C_BG);
            static HBRUSH s2 = CreateSolidBrush(C_BG);
            return (LRESULT)s2;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wp;
            HWND h = (HWND)lp;
            if (h == g_hOut) {
                SetTextColor(hdc, g_artTx);
                SetBkColor(hdc, g_artBg);
                if (!g_artBrush) g_artBrush = CreateSolidBrush(g_artBg);
                return (LRESULT)g_artBrush;
            }
            SetTextColor(hdc, C_NEON);
            SetBkColor(hdc, RGB(4, 16, 10));
            static HBRUSH f1 = CreateSolidBrush(RGB(4, 16, 10));
            return (LRESULT)f1;
        }

        case WM_DRAWITEM: {
            DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)lp;
            if (d->CtlType != ODT_BUTTON) return 0;
            const wchar_t* label = NULL;
            switch (d->CtlID) {
                case IDC_OPEN:  label = L"[ OPEN ]"; break;
                case IDC_SAVE:  label = L"[ SAVE TXT ]"; break;
                case IDC_SAVEPNG: label = L"[ SAVE PNG ]"; break;
                case IDC_COPY:  label = L"[ COPY ]"; break;
            }
            if (label) {
                bool on = (GetFocus() == d->hwndItem);
                DrawCRTButton(d->hDC, d->rcItem, label, on);
                return TRUE;
            }
            int preset = -1;
            if (d->CtlID == IDC_PRE1) preset = 0;
            if (d->CtlID == IDC_PRE2) preset = 1;
            if (d->CtlID == IDC_PRE3) preset = 2;
            if (d->CtlID == IDC_PRE4) preset = 3;
            if (preset >= 0) {
                static const wchar_t* names[4] =
                    { L"MATRIX", L"AMBER", L"PAPER", L"BLOCKS" };
                DrawCRTButton(d->hDC, d->rcItem, names[preset],
                              g_preset == preset);
                return TRUE;
            }
            if (d->CtlID == IDC_INVERT) { DrawCRTCheck(d->hDC, d->rcItem, g_invert, L"INVERT"); return TRUE; }
            if (d->CtlID == IDC_DITHER) { DrawCRTCheck(d->hDC, d->rcItem, g_dither, L"DITHER"); return TRUE; }
            if (d->CtlID == IDC_COLOR)  { DrawCRTCheck(d->hDC, d->rcItem, g_colored, L"COLOR PNG"); return TRUE; }
            return 0;
        }

        case WM_DESTROY:
            if (g_fontHead)  DeleteObject(g_fontHead);
            if (g_fontUI)    DeleteObject(g_fontUI);
            if (g_fontField) DeleteObject(g_fontField);
            if (g_fontSmall) DeleteObject(g_fontSmall);
            if (g_artBrush)  DeleteObject(g_artBrush);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hWnd, msg, wp, lp);
}

// helper used by WM_NCHITTEST (window width)
static int rc_width(HWND hWnd) {
    RECT rc; GetClientRect(hWnd, &rc);
    return rc.right;
}

// ---------------------------- Console mode ----------------------------------
static int RunConsoleMode(int argc, wchar_t** argv) {
    std::vector<unsigned char> bytes = ReadFileBytes(argv[1]);
    if (bytes.empty()) return 1;
    int w = 0, h = 0, comp = 0;
    unsigned char* px = stbi_load_from_memory(bytes.data(), (int)bytes.size(),
                                              &w, &h, &comp, 4);
    if (!px) return 2;
    std::vector<unsigned char> colors;
    std::wstring art = ToAscii(px, w, h, 120, RAMPS[0].chars, false, false, 0, 0,
                               &colors);
    stbi_image_free(px);

    int need = WideCharToMultiByte(CP_UTF8, 0, art.c_str(), (int)art.size(),
                                   NULL, 0, NULL, NULL);
    std::string utf8((size_t)need, '\0');
    WideCharToMultiByte(CP_UTF8, 0, art.c_str(), (int)art.size(),
                        &utf8[0], need, NULL, NULL);
    std::ofstream f(argv[2], std::ios::binary);
    if (!f) return 3;
    const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    f.write((const char*)bom, 3);
    f.write(utf8.data(), (std::streamsize)utf8.size());
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR lpCmdLine, int nCmdShow) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc >= 3) {
        int rc = RunConsoleMode(argc, argv);
        if (argv) LocalFree(argv);
        return rc;
    }
    if (argv) LocalFree(argv);

    // принудительно включаем тёмный режим для скроллбаров и списков
    // (Win10 1809+, недокументированные точки входа uxtheme)
    {
        HMODULE ux = GetModuleHandleW(L"uxtheme.dll");
        if (ux) {
            SetPreferredAppModeFn setPref = (SetPreferredAppModeFn)
                (void*)GetProcAddress(ux, MAKEINTRESOURCEA(135));
            FlushMenuThemesFn flush = (FlushMenuThemesFn)
                (void*)GetProcAddress(ux, MAKEINTRESOURCEA(138));
            if (setPref) setPref(2 /* ForceDark */);
            if (flush) flush();
        }
    }

    g_hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));   // src\app_icon.ico

    WNDCLASSEXW wc = { 0 };
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon         = g_hIcon;
    wc.hIconSm       = g_hIcon;
    wc.hbrBackground = CreateSolidBrush(C_BG);          // никакой белой подложки
    wc.lpszClassName = L"ImageToASCIIClass";
    RegisterClassExW(&wc);

    g_hMain = CreateWindowExW(0, L"ImageToASCIIClass",
        L"IMG >> ASCII v3.2 CRT",
        WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 1010, 680,
        NULL, NULL, hInst, NULL);
    if (!g_hMain) return 1;

    ShowWindow(g_hMain, nCmdShow);
    UpdateWindow(g_hMain);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
