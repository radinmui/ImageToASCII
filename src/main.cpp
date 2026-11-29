// ============================================================================
//  ImageToASCII v2.1 — конвертер изображений в ASCII-арт
//  Проект для колледжа | Интерфейс: «фломастеры» (фиолетовый пришелец)
//  Средства: C++ (Win32 API) + stb_image.h / stb_image_write.h (public domain)
// ============================================================================

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define NOMINMAX
#include "stb_image.h"
#include "stb_image_write.h"
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <fstream>
#include <algorithm>
#include <cmath>

// ---------------------------- Идентификаторы элементов ----------------------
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
#define IDC_APPLY   1011
#define IDC_COLOR   1012
#define IDC_SAVEPNG 1013
#define IDC_LABEL   1014

// ---------------------------- Цвета «фломастерной» темы ---------------------
static const COLORREF C_PURPLE   = RGB(123, 44, 245);  // #7b2cf5 — рамки, титульник
static const COLORREF C_LAVENDER = RGB(243, 236, 255); // #f3ecff — фон окна
static const COLORREF C_BTN_PURP = RGB(164, 91, 255);  // фиолетовый фломастер
static const COLORREF C_BTN_ORNG = RGB(255, 176, 32);  // оранжевый фломастер
static const COLORREF C_BTN_BLUE = RGB(77, 150, 255);  // синий фломастер
static const COLORREF C_BTN_GRN  = RGB(107, 203, 119); // зелёный фломастер
static const COLORREF C_DARKTXT  = RGB(90, 50, 0);     // текст на оранжевом
static const COLORREF C_ARTBG    = RGB(34, 34, 34);    // фон поля ASCII
static const COLORREF C_ARTTX    = RGB(124, 252, 0);   // зелёный текст ASCII
static const COLORREF C_EDTXT    = RGB(106, 36, 201);  // текст в полях ввода
static const COLORREF C_STAR     = RGB(255, 176, 32);  // звезда на полях

// ---------------------------- Глобальное состояние --------------------------
HWND g_hMain, g_hOut, g_hWidthEdit, g_hBright, g_hContr, g_hRamp;
HWND g_hOpen, g_hApply, g_hSave, g_hPng, g_hCopy, g_hFileLabel;
HWND g_hInv, g_hDit, g_hCol;                  // кнопки-флажки (owner-draw)
bool g_invert = false, g_dither = false, g_colored = false;
std::vector<unsigned char> g_pixels;          // пиксели изображения (RGBA)
int g_w = 0, g_h = 0;
std::wstring g_filePath;
std::vector<unsigned char> g_cellRGB;         // средний цвет ячеек (PNG)
int g_cols = 0;
std::wstring g_lastArt;
HFONT g_fontComic  = NULL;                    // Comic Sans — подписи и кнопки
HFONT g_fontCons   = NULL;                    // Consolas — поле ASCII

// структуры для кнопок-флажков (рисуем сами, состояния храним тут)
struct KidCheck { HWND h; wchar_t label[32]; bool* state; };
static KidCheck g_checks[3];

// ---------------------------- Палитры символов ------------------------------
struct Ramp { const wchar_t* name; const wchar_t* chars; };
static const Ramp RAMPS[] = {
    { L"Стандартный",     L" .':-+=*#%@" },
    { L"Классический 70", L" .'`^\",:;Il!i><~+_-?][}{1)(|\\/tfjrxnuvczXYUJCLQ0OZmwqpdbkhao*#MW&8%B@$" },
    { L"Минималистичный", L" .-@" },
    { L"Блочный",         L" ░▒▓█" },
    { L"Двоичный",        L" .01" },
    { L"Буквенный",       L" .:oa#@" },
};
static const int RAMP_COUNT = sizeof(RAMPS) / sizeof(RAMPS[0]);

// ---------------------------- Чтение файла целиком --------------------------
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

// ---------------------------- ЯДРО: изображение -> ASCII --------------------
static std::wstring ToAscii(const unsigned char* px, int w, int h, int targetW,
                            const std::wstring& ramp, bool invert, bool dither,
                            int brightness, int contrast,
                            std::vector<unsigned char>* cellColor) {
    std::wstring out;
    int n = (int)ramp.size();
    if (w <= 0 || h <= 0 || targetW <= 0 || n < 2) return out;

    int targetH = (int)((double)h * targetW / w * 0.5);   // пропорции знакоместа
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

// ---------------------------- Настройки из интерфейса -----------------------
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

static void RunConversion(HWND hWnd) {
    if (g_pixels.empty()) {
        MessageBoxW(hWnd, L"Сначала открой изображение.", L"Инфо", MB_ICONINFORMATION);
        return;
    }
    g_cols = CurrentWidth();
    g_lastArt = ToAscii(g_pixels.data(), g_w, g_h, g_cols, CurrentRamp(),
                        g_invert, g_dither, EditInt(g_hBright), EditInt(g_hContr),
                        &g_cellRGB);
    SetWindowTextW(g_hOut, g_lastArt.c_str());
}

// ---------------------------- Открыть изображение ---------------------------
static void LoadImageFile(HWND hWnd) {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hWnd;
    ofn.lpstrFilter = L"Изображения (*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tga)\0"
                      L"*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tga\0"
                      L"Все файлы (*.*)\0*.*\0";
    ofn.lpstrFile   = file;
    ofn.nMaxFile    = MAX_PATH;
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;

    std::vector<unsigned char> bytes = ReadFileBytes(file);
    if (bytes.empty()) {
        MessageBoxW(hWnd, L"Не удалось прочитать файл.", L"Ошибка", MB_ICONERROR);
        return;
    }
    int w = 0, h = 0, comp = 0;
    unsigned char* px = stbi_load_from_memory(bytes.data(), (int)bytes.size(),
                                              &w, &h, &comp, 4);
    if (!px) {
        MessageBoxW(hWnd, L"Не удалось открыть изображение (формат не поддерживается "
                          L"или файл повреждён).", L"Ошибка", MB_ICONERROR);
        return;
    }
    g_pixels.assign(px, px + (size_t)w * h * 4);
    g_w = w; g_h = h;
    g_filePath = file;
    stbi_image_free(px);

    wchar_t label[MAX_PATH + 64];
    wsprintfW(label, L"Файл: %s   (%d x %d px)", file, w, h);
    SetWindowTextW(g_hFileLabel = GetDlgItem(hWnd, IDC_LABEL), label);

    RunConversion(hWnd);
}

// ---------------------------- Сохранить TXT ---------------------------------
static void SaveTxt(HWND hWnd) {
    int len = GetWindowTextLengthW(g_hOut);
    if (len <= 0) {
        MessageBoxW(hWnd, L"Пока нечего сохранять.", L"Инфо", MB_ICONINFORMATION);
        return;
    }
    std::wstring text(len, L'\0');
    GetWindowTextW(g_hOut, &text[0], len + 1);

    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hWnd;
    ofn.lpstrFilter = L"Текстовый файл (*.txt)\0*.txt\0";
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
    if (!f) { MessageBoxW(hWnd, L"Не удалось создать файл.", L"Ошибка", MB_ICONERROR); return; }
    const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    f.write((const char*)bom, 3);
    f.write(utf8.data(), (std::streamsize)utf8.size());
    MessageBoxW(hWnd, L"Файл сохранён.", L"Готово", MB_ICONINFORMATION);
}

// ---------------------------- Сохранить PNG ---------------------------------
static void SavePng(HWND hWnd) {
    if (g_lastArt.empty()) {
        MessageBoxW(hWnd, L"Пока нечего сохранять.", L"Инфо", MB_ICONINFORMATION);
        return;
    }
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hWnd;
    ofn.lpstrFilter = L"Изображение PNG (*.png)\0*.png\0";
    ofn.lpstrFile   = file;
    ofn.nMaxFile    = MAX_PATH;
    ofn.lpstrDefExt = L"png";
    ofn.Flags       = OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&ofn)) return;

    // Разбираем текст на строки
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

    DWORD bgR = g_invert ? 0 : 255, bgG = g_invert ? 0 : 255, bgB = g_invert ? 0 : 255;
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
    SetTextColor(mem, g_invert ? RGB(255, 255, 255) : RGB(0, 0, 0));

    for (int y = 0; y < (int)lines.size(); y++) {
        if (g_colored && g_cellRGB.size() == (size_t)cols * lines.size() * 3) {
            for (int x = 0; x < (int)lines[y].size() && x < cols; x++) {
                const unsigned char* c = &g_cellRGB[((size_t)y * cols + x) * 3];
                SetTextColor(mem, RGB(c[0], c[1], c[2]));
                TextOutW(mem, margin + x * cw, margin + y * chh, &lines[y][x], 1);
            }
        } else {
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

    const wchar_t* tmp = L"C:\\Users\\Public\\ascii_art_tmp.png";
    if (!stbi_write_png("C:\\Users\\Public\\ascii_art_tmp.png", W, H, 3,
                        rgb.data(), W * 3)) {
        MessageBoxW(hWnd, L"Не удалось сформировать PNG.", L"Ошибка", MB_ICONERROR);
        return;
    }
    DeleteFileW(file);
    if (!MoveFileW(tmp, file)) {
        CopyFileW(tmp, file, FALSE);
        DeleteFileW(tmp);
    }
    MessageBoxW(hWnd, L"PNG сохранён.", L"Готово", MB_ICONINFORMATION);
}

// ---------------------------- Копировать ------------------------------------
static void CopyResult(HWND hWnd) {
    int len = GetWindowTextLengthW(g_hOut);
    if (len <= 0) {
        MessageBoxW(hWnd, L"Пока нечего копировать.", L"Инфо", MB_ICONINFORMATION);
        return;
    }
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
    MessageBoxW(hWnd, L"Скопировано в буфер обмена.", L"Готово", MB_ICONINFORMATION);
}

// ============================================================================
//  ДЕТСКАЯ ОТРИСОВКА: кнопки-фломастеры, пришелец, звезда
// ============================================================================

// Кнопка-фломастер: кривоватый скруглённый прямоугольник + поворот + тень
static void DrawKidButton(HDC hdc, RECT rc, COLORREF fill, COLORREF txcol,
                          const wchar_t* text, double deg, HFONT font) {
    // жёсткая тень со смещением
    HBRUSH shBr = CreateSolidBrush(RGB(70, 70, 70));
    HPEN  oldPen = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, shBr);
    RoundRect(hdc, rc.left + 3, rc.top + 3, rc.right + 3, rc.bottom + 3, 28, 28);
    // сам «фломастер»
    HPEN pen = CreatePen(PS_SOLID, 3, RGB(25, 25, 25));
    SelectObject(hdc, pen);
    SelectObject(hdc, CreateSolidBrush(fill));
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, 30, 30);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBr);
    DeleteObject(pen);
    DeleteObject(shBr);

    // повёрнутый текст по центру
    SetGraphicsMode(hdc, GM_ADVANCED);
    double a = deg * 3.14159265358979 / 180.0;
    double cosv = cos(a), sinv = sin(a);
    double cx = (rc.left + rc.right) / 2.0, cy = (rc.top + rc.bottom) / 2.0;
    XFORM xf;
    xf.eM11 = (float)cosv;  xf.eM12 = (float)sinv;
    xf.eM21 = (float)-sinv; xf.eM22 = (float)cosv;
    xf.eDx  = (float)(cx - cx * cosv + cy * sinv);
    xf.eDy  = (float)(cy - cx * sinv - cy * cosv);
    SetWorldTransform(hdc, &xf);
    SetBkMode(hdc, TRANSPARENT);
    HFONT of = (HFONT)SelectObject(hdc, font);
    SetTextColor(hdc, txcol);
    DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, of);
    ModifyWorldTransform(hdc, NULL, MWT_IDENTITY);
    SetGraphicsMode(hdc, GM_COMPATIBLE);
}

// Кнопка-флажок: белая коробочка с фиолетовой рамкой и зелёной галочкой
static void DrawKidCheck(HDC hdc, RECT rc, bool checked, const wchar_t* text) {
    RECT box = { rc.left + 2, rc.top + 3, rc.left + 28, rc.bottom - 3 };
    HBRUSH wBr = CreateSolidBrush(RGB(255, 255, 255));
    HPEN  pPen = CreatePen(PS_SOLID, 3, C_PURPLE);
    HPEN  oPen = (HPEN)SelectObject(hdc, pPen);
    HBRUSH oBr = (HBRUSH)SelectObject(hdc, wBr);
    RoundRect(hdc, box.left, box.top, box.right, box.bottom, 10, 10);
    SelectObject(hdc, oPen);
    SelectObject(hdc, oBr);
    DeleteObject(pPen);
    DeleteObject(wBr);
    if (checked) {   // зелёная толстая галочка
        HPEN chk = CreatePen(PS_SOLID, 5, RGB(46, 158, 91));
        oPen = (HPEN)SelectObject(hdc, chk);
        MoveToEx(hdc, box.left + 5,  box.top + (box.bottom - box.top) / 2, NULL);
        LineTo(hdc, box.left + (box.right - box.left) / 2 - 2, box.bottom - 6);
        LineTo(hdc, box.right - 4, box.top + 5);
        SelectObject(hdc, oPen);
        DeleteObject(chk);
    }
    SetBkMode(hdc, TRANSPARENT);
    HFONT of = (HFONT)SelectObject(hdc, g_fontComic);
    SetTextColor(hdc, C_EDTXT);
    RECT tr = { box.right + 8, rc.top, rc.right, rc.bottom };
    DrawTextW(hdc, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, of);
}

// Пришелец 👽: фиолетовая голова, большие глаза, антенна
static void DrawAlien(HDC hdc, int x, int y, int s) {
    HPEN pen = CreatePen(PS_SOLID, 3, RGB(25, 25, 25));
    HPEN oPen = (HPEN)SelectObject(hdc, pen);
    HBRUSH head = CreateSolidBrush(RGB(164, 91, 255));
    HBRUSH oBr = (HBRUSH)SelectObject(hdc, head);
    // антенна
    MoveToEx(hdc, x + s / 2, y + s / 5, NULL);
    LineTo(hdc, x + s / 2 - s / 6, y);
    HBRUSH ball = CreateSolidBrush(RGB(255, 176, 32));
    SelectObject(hdc, ball);
    Ellipse(hdc, x + s / 2 - s / 6 - 4, y - 8, x + s / 2 - s / 6 + 4, y);
    SelectObject(hdc, head);
    // голова
    Ellipse(hdc, x, y + s / 5, x + s, y + s);
    // глаза
    HBRUSH eye = CreateSolidBrush(RGB(25, 25, 25));
    SelectObject(hdc, eye);
    Ellipse(hdc, x + s / 5,     y + s / 2 - s / 5, x + s / 5 + s / 6, y + s / 2 + s / 5);
    Ellipse(hdc, x + s - s / 5 - s / 6, y + s / 2 - s / 5, x + s - s / 5, y + s / 2 + s / 5);
    SelectObject(hdc, oBr);
    SelectObject(hdc, oPen);
    DeleteObject(eye);
    DeleteObject(head);
    DeleteObject(ball);
    DeleteObject(pen);
}

// Звезда ⭐: жёлтая с оранжевым контуром
static void DrawStar(HDC hdc, int cx, int cy, int r) {
    POINT pts[10];
    for (int i = 0; i < 10; i++) {
        double a = -1.5707963 + i * 0.3141592;   // от -90°, шаг 36°
        double rad = (i % 2 == 0) ? (double)r : (double)r * 0.45;
        pts[i].x = (LONG)(cx + cos(a) * rad);
        pts[i].y = (LONG)(cy + sin(a) * rad);
    }
    HPEN pen = CreatePen(PS_SOLID, 3, RGB(230, 126, 34));
    HPEN oPen = (HPEN)SelectObject(hdc, pen);
    HBRUSH br = CreateSolidBrush(RGB(255, 221, 87));
    HBRUSH oBr = (HBRUSH)SelectObject(hdc, br);
    Polygon(hdc, pts, 10);
    SelectObject(hdc, oPen);
    SelectObject(hdc, oBr);
    DeleteObject(pen);
    DeleteObject(br);
}

// ---------------------------- Создание элементов ----------------------------
static void CreateControls(HWND hWnd) {
    // кнопка «Открыть» — owner-draw (рисуем сами)
    g_hOpen = CreateWindowW(L"BUTTON", L"📂 Открыть картинку",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        14, 52, 200, 34, hWnd, (HMENU)IDC_OPEN, NULL, NULL);

    CreateWindowW(L"STATIC", L"Символов (10-400):",
        WS_CHILD | WS_VISIBLE, 230, 58, 160, 22, hWnd, NULL, NULL, NULL);
    g_hWidthEdit = CreateWindowW(L"EDIT", L"120",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        404, 54, 70, 28, hWnd, (HMENU)IDC_WIDTH, NULL, NULL);

    g_hInv = CreateWindowW(L"BUTTON", L"Инверсия",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        492, 52, 128, 30, hWnd, (HMENU)IDC_INVERT, NULL, NULL);
    g_hDit = CreateWindowW(L"BUTTON", L"Дизеринг",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        628, 52, 122, 30, hWnd, (HMENU)IDC_DITHER, NULL, NULL);
    g_hCol = CreateWindowW(L"BUTTON", L"Цветной PNG",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        758, 52, 160, 30, hWnd, (HMENU)IDC_COLOR, NULL, NULL);

    CreateWindowW(L"STATIC", L"Палитра:",
        WS_CHILD | WS_VISIBLE, 14, 102, 90, 22, hWnd, NULL, NULL, NULL);
    g_hRamp = CreateWindowW(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        104, 98, 250, 300, hWnd, (HMENU)IDC_RAMP, NULL, NULL);
    for (int i = 0; i < RAMP_COUNT; i++)
        SendMessageW(g_hRamp, CB_ADDSTRING, 0, (LPARAM)RAMPS[i].name);
    SendMessageW(g_hRamp, CB_SETCURSEL, 0, 0);

    CreateWindowW(L"STATIC", L"Яркость (-100..100):",
        WS_CHILD | WS_VISIBLE, 372, 102, 160, 22, hWnd, NULL, NULL, NULL);
    g_hBright = CreateWindowW(L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        536, 98, 70, 28, hWnd, (HMENU)IDC_BRIGHT, NULL, NULL);
    CreateWindowW(L"STATIC", L"Контраст (-100..100):",
        WS_CHILD | WS_VISIBLE, 620, 102, 170, 22, hWnd, NULL, NULL, NULL);
    g_hContr = CreateWindowW(L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | ES_NUMBER,
        790, 98, 70, 28, hWnd, (HMENU)IDC_CONTR, NULL, NULL);

    g_hApply = CreateWindowW(L"BUTTON", L"🖍 Преобразовать",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        876, 94, 118, 36, hWnd, (HMENU)IDC_APPLY, NULL, NULL);

    // поле ASCII: чёрный фон, зелёный текст (рамку рисует родитель)
    g_hOut = CreateWindowW(L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
        ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
        26, 154, 948, 408, hWnd, (HMENU)IDC_OUT, NULL, NULL);

    g_hSave = CreateWindowW(L"BUTTON", L"💾 Сохранить TXT",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        14, 596, 200, 38, hWnd, (HMENU)IDC_SAVE, NULL, NULL);
    g_hPng = CreateWindowW(L"BUTTON", L"🖼 Сохранить PNG",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        226, 596, 200, 38, hWnd, (HMENU)IDC_SAVEPNG, NULL, NULL);
    g_hCopy = CreateWindowW(L"BUTTON", L"📋 Копировать",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        438, 596, 180, 38, hWnd, (HMENU)IDC_COPY, NULL, NULL);

    // шрифты
    g_fontComic = CreateFontW(-16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Comic Sans MS");
    g_fontCons = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

    SendMessageW(g_hOut, WM_SETFONT, (WPARAM)g_fontCons, TRUE);
    SendMessageW(g_hWidthEdit, WM_SETFONT, (WPARAM)g_fontComic, TRUE);
    SendMessageW(g_hBright, WM_SETFONT, (WPARAM)g_fontComic, TRUE);
    SendMessageW(g_hContr, WM_SETFONT, (WPARAM)g_fontComic, TRUE);
    SendMessageW(g_hRamp, WM_SETFONT, (WPARAM)g_fontComic, TRUE);
}

// ---------------------------- Отрисовка окна --------------------------------
static void PaintKidWindow(HWND hWnd, HDC hdc) {
    RECT rc;
    GetClientRect(hWnd, &rc);
    int W = rc.right, H = rc.bottom;

    // фон — лавандовый
    HBRUSH lav = CreateSolidBrush(C_LAVENDER);
    FillRect(hdc, &rc, lav);
    DeleteObject(lav);

    // толстая фиолетовая «нарисованная» рамка окна
    HPEN pPen = CreatePen(PS_SOLID, 6, C_PURPLE);
    HPEN oPen = (HPEN)SelectObject(hdc, pPen);
    HBRUSH oBr = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
    RoundRect(hdc, 4, 4, W - 4, H - 4, 34, 34);
    SelectObject(hdc, oPen);
    SelectObject(hdc, oBr);
    DeleteObject(pPen);

    // титульная полоса — фиолетовая
    HBRUSH tit = CreateSolidBrush(C_PURPLE);
    RECT tr = { 8, 8, W - 8, 46 };
    FillRect(hdc, &tr, tit);
    DeleteObject(tit);

    DrawAlien(hdc, 14, 2, 40);
    SetBkMode(hdc, TRANSPARENT);
    HFONT of = (HFONT)SelectObject(hdc, g_fontComic);
    SetTextColor(hdc, RGB(255, 255, 255));
    RECT tt = { 60, 8, W - 80, 46 };
    DrawTextW(hdc, L"🛸 ImageToASCII — фломастерная версия", -1, &tt,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, of);

    // кнопка «✖» (закрыть)
    RECT xb = { W - 54, 12, W - 16, 42 };
    HBRUSH wBr = CreateSolidBrush(RGB(255, 255, 255));
    HPEN kPen = CreatePen(PS_SOLID, 3, RGB(25, 25, 25));
    oPen = (HPEN)SelectObject(hdc, kPen);
    oBr = (HBRUSH)SelectObject(hdc, wBr);
    RoundRect(hdc, xb.left, xb.top, xb.right, xb.bottom, 12, 12);
    SelectObject(hdc, oPen);
    SelectObject(hdc, oBr);
    DeleteObject(kPen);
    DeleteObject(wBr);
    HPEN xPen = CreatePen(PS_SOLID, 4, C_PURPLE);
    oPen = (HPEN)SelectObject(hdc, xPen);
    MoveToEx(hdc, xb.left + 8,  xb.top + 6, NULL);
    LineTo(hdc,   xb.right - 8, xb.bottom - 6);
    MoveToEx(hdc, xb.right - 8, xb.top + 6, NULL);
    LineTo(hdc,   xb.left + 8,  xb.bottom - 6);
    SelectObject(hdc, oPen);
    DeleteObject(xPen);

    // подписи к полям (Comic Sans, фиолетовый)
    of = (HFONT)SelectObject(hdc, g_fontComic);
    SetTextColor(hdc, C_EDTXT);
    struct { int x, y; const wchar_t* t; } labels[] = {
        { 230, 58,  L"Символов (10-400):" },
        { 14,  102, L"Палитра:" },
        { 372, 102, L"Яркость (-100..100):" },
        { 620, 102, L"Контраст (-100..100):" },
    };
    for (auto& l : labels) {
        RECT lr = { l.x, l.y, l.x + 240, l.y + 24 };
        DrawTextW(hdc, l.t, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    // «нарисованные» рамки вокруг полей ввода
    HPEN frPen = CreatePen(PS_SOLID, 3, C_PURPLE);
    SelectObject(hdc, frPen);
    struct { RECT r; } frames[] = {
        { 402, 52, 476, 84 },     // ширина
        { 534, 96, 608, 128 },    // яркость
        { 788, 96, 862, 128 },    // контраст
    };
    for (auto& f : frames) {
        HBRUSH wBr = CreateSolidBrush(RGB(255, 255, 255));
        HBRUSH oo = (HBRUSH)SelectObject(hdc, wBr);
        Rectangle(hdc, f.r.left, f.r.top, f.r.right, f.r.bottom);
        SelectObject(hdc, oo);
        DeleteObject(wBr);
    }
    // рамка вокруг палитры
    HBRUSH frBr = CreateSolidBrush(C_PURPLE);
    FrameRect(hdc, &RECT{ 102, 96, 356, 128 }, frBr);
    DeleteObject(frBr);
    SelectObject(hdc, oPen);
    DeleteObject(frPen);

    // поле ASCII: оранжевая тень + фиолетовая рамка
    HBRUSH shadow = CreateSolidBrush(C_STAR);
    oBr = (HBRUSH)SelectObject(hdc, shadow);
    oPen = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
    Rectangle(hdc, 34, 162, 994, 574);           // тень со смещением
    SelectObject(hdc, oPen);
    SelectObject(hdc, oBr);
    DeleteObject(shadow);
    HPEN aPen = CreatePen(PS_SOLID, 5, C_PURPLE);
    oPen = (HPEN)SelectObject(hdc, aPen);
    HBRUSH black = CreateSolidBrush(C_ARTBG);
    oBr = (HBRUSH)SelectObject(hdc, black);
    Rectangle(hdc, 22, 150, 982, 564);           // само поле (внутри — EDIT)
    SelectObject(hdc, oPen);
    SelectObject(hdc, oBr);
    DeleteObject(aPen);
    DeleteObject(black);

    // звезда в правом нижнем углу
    DrawStar(hdc, 938, 622, 26);

    SelectObject(hdc, of);
}

// ---------------------------- Обработка сообщений ---------------------------
LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            CreateControls(hWnd);
            return 0;

        case WM_ERASEBKGND:
            return 1;   // фон рисуем сами в WM_PAINT

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);
            PaintKidWindow(hWnd, hdc);
            EndPaint(hWnd, &ps);
            return 0;
        }

        // таскаем окно за фиолетовый титульник
        case WM_NCHITTEST: {
            LRESULT base = DefWindowProcW(hWnd, msg, wp, lp);
            if (base == HTCLIENT) {
                POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
                ScreenToClient(hWnd, &pt);
                RECT rc; GetClientRect(hWnd, &rc);
                if (pt.y >= 6 && pt.y <= 46 && pt.x >= 6 && pt.x <= rc.right - 60)
                    return HTCAPTION;
            }
            return base;
        }

        case WM_LBUTTONDOWN: {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            RECT rc; GetClientRect(hWnd, &rc);
            RECT xb = { rc.right - 54, 12, rc.right - 16, 42 };
            if (PtInRect(&xb, pt)) {          // нажали «✖» — закрываемся
                PostMessageW(hWnd, WM_CLOSE, 0, 0);
            }
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == IDC_OPEN)     LoadImageFile(hWnd);
            if (id == IDC_APPLY ||
                id == IDC_WIDTH ||
                id == IDC_RAMP)     RunConversion(hWnd);
            if (id == IDC_SAVE)     SaveTxt(hWnd);
            if (id == IDC_SAVEPNG)  SavePng(hWnd);
            if (id == IDC_COPY)     CopyResult(hWnd);
            if (id == IDC_INVERT)  { g_invert  = !g_invert;  InvalidateRect(g_hInv, NULL, TRUE); }
            if (id == IDC_DITHER)  { g_dither  = !g_dither;  InvalidateRect(g_hDit, NULL, TRUE); }
            if (id == IDC_COLOR)   { g_colored = !g_colored; InvalidateRect(g_hCol, NULL, TRUE); }
            return 0;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wp;
            HWND h = (HWND)lp;
            if (h == g_hOut) {                      // поле ASCII: чёрный/зелёный
                SetTextColor(hdc, C_ARTTX);
                SetBkColor(hdc, C_ARTBG);
                static HBRUSH dark = CreateSolidBrush(C_ARTBG);
                return (LRESULT)dark;
            }
            SetTextColor(hdc, C_EDTXT);             // поля ввода: белый/фиолетовый
            SetBkColor(hdc, RGB(255, 255, 255));
            static HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
            return (LRESULT)white;
        }

        // ---- рисуем наши кнопки-фломастеры ----
        case WM_DRAWITEM: {
            DRAWITEMSTRUCT* d = (DRAWITEMSTRUCT*)lp;
            if (d->CtlType != ODT_BUTTON) return 0;
            switch (d->CtlID) {
                case IDC_OPEN:
                    DrawKidButton(d->hDC, d->rcItem, C_BTN_PURP, RGB(255,255,255),
                                  L"📂 Открыть картинку", 2.0, g_fontComic);
                    break;
                case IDC_APPLY:
                    DrawKidButton(d->hDC, d->rcItem, C_BTN_ORNG, C_DARKTXT,
                                  L"🖍 Преобразовать", -2.0, g_fontComic);
                    break;
                case IDC_SAVE:
                    DrawKidButton(d->hDC, d->rcItem, C_BTN_ORNG, C_DARKTXT,
                                  L"💾 Сохранить TXT", -1.0, g_fontComic);
                    break;
                case IDC_SAVEPNG:
                    DrawKidButton(d->hDC, d->rcItem, C_BTN_BLUE, RGB(255,255,255),
                                  L"🖼 Сохранить PNG", 1.0, g_fontComic);
                    break;
                case IDC_COPY:
                    DrawKidButton(d->hDC, d->rcItem, C_BTN_GRN, RGB(20,20,20),
                                  L"📋 Копировать", -1.0, g_fontComic);
                    break;
                case IDC_INVERT:
                    DrawKidCheck(d->hDC, d->rcItem, g_invert, L"Инверсия");
                    break;
                case IDC_DITHER:
                    DrawKidCheck(d->hDC, d->rcItem, g_dither, L"Дизеринг");
                    break;
                case IDC_COLOR:
                    DrawKidCheck(d->hDC, d->rcItem, g_colored, L"Цветной PNG");
                    break;
            }
            return TRUE;
        }

        case WM_DESTROY:
            if (g_fontComic) DeleteObject(g_fontComic);
            if (g_fontCons)  DeleteObject(g_fontCons);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hWnd, msg, wp, lp);
}

// ---------------------------- Консольный режим ------------------------------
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

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon         = LoadIcon(NULL, IDI_APPLICATION);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"ImageToASCIIClass";
    RegisterClassW(&wc);

    g_hMain = CreateWindowExW(0, L"ImageToASCIIClass",
        L"ImageToASCII — фломастерная версия",
        WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 1010, 680,
        NULL, NULL, hInst, NULL);
    if (!g_hMain) return 1;

    // скруглённые углы окна — как нарисованная табличка
    HRGN rgn = CreateRoundRectRgn(0, 0, 1011, 681, 30, 30);
    SetWindowRgn(g_hMain, rgn, TRUE);

    ShowWindow(g_hMain, nCmdShow);
    UpdateWindow(g_hMain);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
