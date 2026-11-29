// ============================================================================
//  ImageToASCII v2.0 — конвертер изображений в ASCII-арт
//  Проект для колледжа
//  Средства: C++ (Win32 API) + stb_image.h / stb_image_write.h (public domain)
//
//  Возможности:
//   - JPG, PNG, BMP, GIF, TGA на входе
//   - 6 палитр символов (включая классическую 70-символьную)
//   - Дизеринг Флойда–Стейнберга (устранение «полос» на градиентах)
//   - Яркость и контраст, инверсия (для тёмного фона)
//   - Экспорт: TXT (UTF-8), PNG (чёрно-белый или ЦВЕТНОЙ), буфер обмена
//   - Скрытый консольный режим: ImageToASCII.exe input.png output.txt
// ============================================================================

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define NOMINMAX              // windows.h определяет макросы min/max — отключаем
#include <windows.h>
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

// ---------------------------- Глобальное состояние --------------------------
HWND g_hMain, g_hOut, g_hWidthEdit, g_hInvert, g_hFileLabel;
HWND g_hRamp, g_hDither, g_hBright, g_hContr, g_hColor;
std::vector<unsigned char> g_pixels;   // пиксели последнего изображения (RGBA)
int g_w = 0, g_h = 0;                  // его размеры
std::wstring g_filePath;               // путь к файлу
std::vector<unsigned char> g_cellRGB;  // средний цвет каждой ячейки (для PNG)
int g_cols = 0;                        // ширина последнего ASCII (в символах)
std::wstring g_lastArt;                // последний ASCII-арт
HFONT g_hFont = NULL;

// ---------------------------- Палитры символов ------------------------------
// Порядок: от «пустых» (изображают светлое) к «плотным» (изображают тёмное)
struct Ramp { const wchar_t* name; const wchar_t* chars; };
static const Ramp RAMPS[] = {
    { L"Стандартный",            L" .':-+=*#%@" },
    { L"Классический 70",        L" .'`^\",:;Il!i><~+_-?][}{1)(|\\/tfjrxnuvczXYUJCLQ0OZmwqpdbkhao*#MW&8%B@$" },
    { L"Минималистичный",        L" .-@" },
    { L"Блочный",                L" ░▒▓█" },
    { L"Двоичный",               L" .01" },
    { L"Буквенный",              L" .:oa#@" },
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

// ---------------------------- Ядро: изображение -> ASCII --------------------
static std::wstring ToAscii(const unsigned char* px, int w, int h, int targetW,
                            const std::wstring& ramp, bool invert, bool dither,
                            int brightness, int contrast,
                            std::vector<unsigned char>* cellColor) {
    std::wstring out;
    int n = (int)ramp.size();
    if (w <= 0 || h <= 0 || targetW <= 0 || n < 2) return out;

    int targetH = (int)((double)h * targetW / w * 0.5);   // пропорции символа 1:2
    if (targetH < 1) targetH = 1;

    double factor = (100.0 + contrast) / 100.0;           // коэффициент контраста

    // Шаг 1. Дискретизация: каждому символу соответствует блок пикселей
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
                    if (p[3] < 128) lum = 255;      // прозрачное = белое
                    sum += lum;
                    r += p[0]; g += p[1]; b += p[2];
                    cnt++;
                }
            }
            double lum = cnt ? sum / cnt : 255.0;
            // Яркость/контраст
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

    // Шаг 2. Квантование: яркость -> индекс палитры (+ дизеринг Флойда–Стейнберга)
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

            if (invert) idx = (n - 1) - idx;   // инверсия = зеркало палитры
            out += ramp[idx];
        }
        out += L"\r\n";
    }
    return out;
}

// ---------------------------- Общие настройки из интерфейса -----------------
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
static bool IsChecked(HWND h) {
    return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
}
static int EditInt(HWND h, int def) {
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
                        IsChecked(g_hInvert), IsChecked(g_hDither),
                        EditInt(g_hBright, 0), EditInt(g_hContr, 0), &g_cellRGB);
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
    SetWindowTextW(g_hFileLabel, label);

    RunConversion(hWnd);   // сразу показываем результат
}

// ---------------------------- Сохранение TXT --------------------------------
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

// ---------------------------- Сохранение PNG --------------------------------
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
    bool colored = IsChecked(g_hColor);
    bool invert = IsChecked(g_hInvert);

    const int cw = 8, chh = 16, margin = 16;   // размер «клетки» символа
    size_t maxLen = 0;
    for (auto& l : lines) maxLen = std::max(maxLen, l.size());
    int W = (int)maxLen * cw + margin * 2;
    int H = (int)lines.size() * chh + margin * 2;

    HDC screen = GetDC(NULL);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = W;
    bi.bmiHeader.biHeight      = -H;          // top-down
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = NULL;
    HBITMAP bmp = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HBITMAP oldBmp = (HBITMAP)SelectObject(mem, bmp);

    // Фон: белый (или чёрный при инверсии)
    DWORD bgR = invert ? 0 : 255, bgG = invert ? 0 : 255, bgB = invert ? 0 : 255;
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
    SetTextColor(mem, invert ? RGB(255, 255, 255) : RGB(0, 0, 0));

    for (int y = 0; y < (int)lines.size(); y++) {
        if (colored && g_cellRGB.size() == (size_t)cols * lines.size() * 3) {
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

    // DIB (BGRA, top-down) -> RGB для PNG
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

    // stbi_write_png использует ANSI-пути, поэтому пишем во временный файл
    // с ASCII-именем, а затем переименовываем в выбранный (даже кириллицей)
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

// ---------------------------- Копирование в буфер ---------------------------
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

// ---------------------------- Элементы интерфейса ---------------------------
static void CreateControls(HWND hWnd) {
    CreateWindowW(L"BUTTON",  L"Открыть изображение...",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        10, 10, 190, 30, hWnd, (HMENU)IDC_OPEN, NULL, NULL);

    g_hFileLabel = CreateWindowW(L"STATIC", L"Файл не выбран",
        WS_CHILD | WS_VISIBLE, 210, 16, 820, 22, hWnd, (HMENU)IDC_LABEL, NULL, NULL);

    CreateWindowW(L"STATIC", L"Символов (10-400):",
        WS_CHILD | WS_VISIBLE, 10, 52, 150, 22, hWnd, NULL, NULL, NULL);
    g_hWidthEdit = CreateWindowW(L"EDIT", L"120",
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER,
        162, 50, 60, 24, hWnd, (HMENU)IDC_WIDTH, NULL, NULL);

    CreateWindowW(L"STATIC", L"Палитра:",
        WS_CHILD | WS_VISIBLE, 232, 52, 70, 22, hWnd, NULL, NULL, NULL);
    g_hRamp = CreateWindowW(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        302, 48, 220, 300, hWnd, (HMENU)IDC_RAMP, NULL, NULL);
    for (int i = 0; i < RAMP_COUNT; i++)
        SendMessageW(g_hRamp, CB_ADDSTRING, 0, (LPARAM)RAMPS[i].name);
    SendMessageW(g_hRamp, CB_SETCURSEL, 0, 0);

    g_hInvert = CreateWindowW(L"BUTTON", L"Инверсия",
        WS_CHILD | WS_VISIBLE | BS_CHECKBOX,
        532, 50, 110, 24, hWnd, (HMENU)IDC_INVERT, NULL, NULL);
    g_hDither = CreateWindowW(L"BUTTON", L"Дизеринг",
        WS_CHILD | WS_VISIBLE | BS_CHECKBOX,
        648, 50, 120, 24, hWnd, (HMENU)IDC_DITHER, NULL, NULL);
    g_hColor = CreateWindowW(L"BUTTON", L"Цветной PNG",
        WS_CHILD | WS_VISIBLE | BS_CHECKBOX,
        774, 50, 150, 24, hWnd, (HMENU)IDC_COLOR, NULL, NULL);

    CreateWindowW(L"STATIC", L"Яркость (-100..100):",
        WS_CHILD | WS_VISIBLE, 10, 92, 150, 22, hWnd, NULL, NULL, NULL);
    g_hBright = CreateWindowW(L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER,
        162, 90, 60, 24, hWnd, (HMENU)IDC_BRIGHT, NULL, NULL);
    CreateWindowW(L"STATIC", L"Контраст (-100..100):",
        WS_CHILD | WS_VISIBLE, 232, 92, 160, 22, hWnd, NULL, NULL, NULL);
    g_hContr = CreateWindowW(L"EDIT", L"0",
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER,
        394, 90, 60, 24, hWnd, (HMENU)IDC_CONTR, NULL, NULL);

    CreateWindowW(L"BUTTON", L"Преобразовать",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        470, 88, 140, 28, hWnd, (HMENU)IDC_APPLY, NULL, NULL);
    CreateWindowW(L"BUTTON", L"Сохранить TXT…",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        620, 88, 150, 28, hWnd, (HMENU)IDC_SAVE, NULL, NULL);
    CreateWindowW(L"BUTTON", L"Сохранить PNG…",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        780, 88, 150, 28, hWnd, (HMENU)IDC_SAVEPNG, NULL, NULL);
    CreateWindowW(L"BUTTON", L"Копировать",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        940, 88, 120, 28, hWnd, (HMENU)IDC_COPY, NULL, NULL);

    g_hOut = CreateWindowW(L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | WS_HSCROLL |
        ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
        10, 126, 1050, 600, hWnd, (HMENU)IDC_OUT, NULL, NULL);

    g_hFont = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    SendMessageW(g_hOut, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    SendMessageW(g_hWidthEdit, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    SendMessageW(g_hBright, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    SendMessageW(g_hContr, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    SendMessageW(g_hRamp, WM_SETFONT, (WPARAM)g_hFont, TRUE);
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            CreateControls(hWnd);
            return 0;
        case WM_SIZE:
            if (g_hOut)
                MoveWindow(g_hOut, 10, 126, LOWORD(lp) - 20, HIWORD(lp) - 136, TRUE);
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == IDC_OPEN)     LoadImageFile(hWnd);
            if (id == IDC_APPLY ||
                id == IDC_WIDTH ||
                id == IDC_RAMP)     RunConversion(hWnd);
            if (id == IDC_SAVE)     SaveTxt(hWnd);
            if (id == IDC_SAVEPNG)  SavePng(hWnd);
            if (id == IDC_COPY)     CopyResult(hWnd);
            if (id == IDC_INVERT || id == IDC_DITHER || id == IDC_COLOR)
                SendMessageW((HWND)lp, BM_SETCHECK,
                    (SendMessageW((HWND)lp, BM_GETCHECK, 0, 0) == BST_CHECKED)
                        ? BST_UNCHECKED : BST_CHECKED, 0);
            return 0;
        }
        case WM_DESTROY:
            if (g_hFont) DeleteObject(g_hFont);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hWnd, msg, wp, lp);
}

// ---------------------------- Консольный режим ------------------------------
// ImageToASCII.exe input.png output.txt  -> конвертация без окна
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
    // Консольный режим: ImageToASCII.exe input.png output.txt
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc >= 3) {
        int rc = RunConsoleMode(argc, argv);
        LocalFree(argv);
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
        L"ImageToASCII v2.0 — конвертер изображений в ASCII-арт",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 1090, 760,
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
