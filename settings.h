// Настройки Replay: хранение в реестре и окно настроек.
// Окно работает в отдельном процессе (Replay.exe --settings), поэтому после
// закрытия вся занятая им память освобождается.
#pragma once

constexpr wchar_t kRegKey[] = L"Software\\ReplayBuffer";
constexpr wchar_t kSettingsClass[] = L"ReplaySettings";
constexpr int EXIT_SAVED = 10;

static std::atomic<int> g_lang{0};  // 0: русский, 1: английский
static const wchar_t* Tr(const wchar_t* ru, const wchar_t* en) { return g_lang ? en : ru; }

static int SystemLanguage() { return (GetUserDefaultUILanguage() & 0x3FF) == LANG_RUSSIAN ? 0 : 1; }

struct Palette { COLORREF back, field, line, ink, muted, accent, pressed; };
static Palette Colors(int theme) {
    if (theme == 1)  // светлая
        return {RGB(246, 246, 249), RGB(255, 255, 255), RGB(208, 208, 218), RGB(28, 28, 34),
                RGB(105, 105, 120), RGB(79, 82, 221), RGB(228, 228, 236)};
    return {RGB(24, 24, 29), RGB(38, 38, 46), RGB(62, 62, 74), RGB(236, 236, 242),
            RGB(148, 148, 164), RGB(99, 102, 241), RGB(62, 62, 74)};
}

// Горячая клавиша: биты 0-7 код клавиши, 8-15 MOD_*, 16 признак "расширенной" клавиши.
struct Config {
    int minutes = 5, fps = 30, kbps = 8000, width = 0, height = 0, monitor = 0, mic = 0;
    int lang = 0, theme = 0;
    DWORD keySave = 'R' | (MOD_CONTROL | MOD_ALT) << 8;
    DWORD keyExit = 'Q' | (MOD_CONTROL | MOD_ALT) << 8;
    std::wstring outDir, tmpDir;
};

static std::wstring TrimSlash(std::wstring s) {
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return s;
}
static std::wstring AddSlash(const std::wstring& s) {
    return !s.empty() && s.back() != L'\\' && s.back() != L'/' ? s + L"\\" : s;
}

static std::wstring DefaultOutDir() {
    std::wstring result = L"C:\\Replays";
    PWSTR videos = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &videos)))
        result = std::wstring(videos) + L"\\Replays";
    CoTaskMemFree(videos);
    return result;
}
static std::wstring DefaultTmpDir() {
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    return TrimSlash(tmp);
}

// ---------------------------------------------------------------- реестр

static int ReadInt(const wchar_t* name, int def, int lo, int hi) {
    DWORD value = 0, size = sizeof value;
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_DWORD, nullptr, &value, &size)) return def;
    return (int)value < lo || (int)value > hi ? def : (int)value;
}
static std::wstring ReadText(const wchar_t* name, const std::wstring& def) {
    wchar_t text[1024];
    DWORD size = sizeof text;
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_SZ, nullptr, text, &size) || !text[0]) return def;
    return text;
}
static void WriteInt(const wchar_t* name, DWORD value) {
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, name, REG_DWORD, &value, sizeof value);
}
static void WriteText(const wchar_t* name, const std::wstring& value) {
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, name, REG_SZ, value.c_str(),
                    (DWORD)((value.size() + 1) * sizeof(wchar_t)));
}
static bool HasSettings() {
    DWORD value, size = sizeof value;
    return !RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"mic", RRF_RT_REG_DWORD, nullptr, &value, &size);
}

static Config ReadConfig() {
    Config c;
    c.minutes = ReadInt(L"minutes", c.minutes, 1, 60);
    c.fps = ReadInt(L"fps", c.fps, 10, 240);
    c.kbps = ReadInt(L"bitrate", c.kbps, 1000, 150000);
    c.width = ReadInt(L"width", 0, 0, 8192);
    c.height = ReadInt(L"height", 0, 0, 4320);
    c.monitor = ReadInt(L"monitor", 0, 0, 16);
    c.mic = ReadInt(L"mic", 0, 0, 1);
    c.lang = ReadInt(L"lang", SystemLanguage(), 0, 1);
    c.theme = ReadInt(L"theme", 0, 0, 1);
    c.keySave = ReadInt(L"keySave", c.keySave, 0, 0x1FFFF);
    c.keyExit = ReadInt(L"keyExit", c.keyExit, 0, 0x1FFFF);
    c.outDir = ReadText(L"outDir", DefaultOutDir());
    c.tmpDir = ReadText(L"tmpDir", DefaultTmpDir());
    return c;
}

static void WriteConfig(const Config& c) {
    WriteInt(L"minutes", c.minutes);
    WriteInt(L"fps", c.fps);
    WriteInt(L"bitrate", c.kbps);
    WriteInt(L"width", c.width);
    WriteInt(L"height", c.height);
    WriteInt(L"monitor", c.monitor);
    WriteInt(L"mic", c.mic);
    WriteInt(L"lang", c.lang);
    WriteInt(L"theme", c.theme);
    WriteInt(L"keySave", c.keySave);
    WriteInt(L"keyExit", c.keyExit);
    WriteText(L"outDir", c.outDir);
    WriteText(L"tmpDir", c.tmpDir);
}

// ---------------------------------------------------------------- названия клавиш

static std::wstring KeyName(DWORD key) {
    UINT vk = key & 0xFF, mods = (key >> 8) & 0xFF;
    if (!vk) return Tr(L"не задано", L"not set");
    std::wstring s;
    if (mods & MOD_CONTROL) s += L"Ctrl+";
    if (mods & MOD_ALT) s += L"Alt+";
    if (mods & MOD_SHIFT) s += L"Shift+";
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return s + (wchar_t)vk;
    if (vk >= VK_F1 && vk <= VK_F24) return s + L"F" + std::to_wstring(vk - VK_F1 + 1);
    LONG code = (LONG)(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16);
    if (key & 0x10000) code |= 1 << 24;
    wchar_t name[64];
    if (GetKeyNameTextW(code, name, 64)) return s + name;
    return s + Tr(L"клавиша ", L"key ") + std::to_wstring(vk);
}

// ---------------------------------------------------------------- рисование

static HFONT MakeFont(int pixels, int weight) {
    return CreateFontW(-pixels, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

static void Fill(HDC dc, const RECT& r, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &r, brush);
    DeleteObject(brush);
}

static void Text(HDC dc, const wchar_t* text, RECT r, HFONT font, COLORREF color, UINT format) {
    SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, text, -1, &r, format | DT_SINGLELINE | DT_NOPREFIX);
}

static void DwmSet(HWND wnd, DWORD attribute, DWORD value, DWORD fallback = 0) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    using SetAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto set = (SetAttribute)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    if (set && FAILED(set(wnd, attribute, &value, sizeof value)) && fallback) set(wnd, fallback, &value, sizeof value);
}

// ---------------------------------------------------------------- меню в трее

// Своё всплывающее меню: стандартное меню Windows нельзя надёжно перекрасить.
namespace tray {

struct Item { int id; std::wstring text, hint; bool checked; };  // id 0: разделитель

static HWND s_menu, s_owner;
static UINT s_message;
static std::vector<Item> s_items;
static Palette s_colors;
static HFONT s_font;
static double s_scale = 1.0;
static int s_hot = -1;

static int Px(int v) { return (int)(v * s_scale + 0.5); }
static int ItemHeight(const Item& item) { return Px(item.id ? 32 : 9); }

static int HitTest(int y) {
    int top = Px(6);
    for (int i = 0; i < (int)s_items.size(); ++i) {
        int h = ItemHeight(s_items[i]);
        if (y >= top && y < top + h) return s_items[i].id ? i : -1;
        top += h;
    }
    return -1;
}

static void Close() {
    HWND wnd = s_menu;
    if (!wnd) return;
    s_menu = nullptr;  // DestroyWindow снова вызовет WM_ACTIVATE
    DestroyWindow(wnd);
    DeleteObject(s_font);
}

static void Choose(int index) {
    if (index < 0) return;
    int id = s_items[index].id;
    Close();
    PostMessageW(s_owner, s_message, id, 0);
}

static void Paint(HWND wnd, HDC dc) {
    RECT all;
    GetClientRect(wnd, &all);
    HBRUSH back = CreateSolidBrush(s_colors.field), edge = CreateSolidBrush(s_colors.line);
    FillRect(dc, &all, back);
    FrameRect(dc, &all, edge);
    DeleteObject(back);
    DeleteObject(edge);
    int top = Px(6);
    for (int i = 0; i < (int)s_items.size(); ++i) {
        const Item& item = s_items[i];
        int h = ItemHeight(item);
        if (!item.id) {
            Fill(dc, RECT{Px(10), top + h / 2, all.right - Px(10), top + h / 2 + 1}, s_colors.line);
        } else {
            bool hot = i == s_hot;
            COLORREF ink = hot ? RGB(255, 255, 255) : s_colors.ink;
            if (hot) Fill(dc, RECT{Px(5), top, all.right - Px(5), top + h}, s_colors.accent);
            if (item.checked)
                Text(dc, L"✓", RECT{Px(14), top, Px(34), top + h}, s_font, ink, DT_LEFT | DT_VCENTER);
            RECT r{Px(36), top, all.right - Px(16), top + h};
            Text(dc, item.text.c_str(), r, s_font, ink, DT_LEFT | DT_VCENTER);
            Text(dc, item.hint.c_str(), r, s_font, hot ? ink : s_colors.muted, DT_RIGHT | DT_VCENTER);
        }
        top += h;
    }
}

static LRESULT CALLBACK MenuProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(wnd, &ps);
        Paint(wnd, dc);
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, wnd, 0};
        TrackMouseEvent(&track);
        int hot = HitTest((short)HIWORD(lp));
        if (hot != s_hot) {
            s_hot = hot;
            InvalidateRect(wnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        s_hot = -1;
        InvalidateRect(wnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        Choose(HitTest((short)HIWORD(lp)));
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) Close();
        else if (wp == VK_RETURN) Choose(s_hot);
        else if (wp == VK_UP || wp == VK_DOWN) {
            int n = (int)s_items.size(), step = wp == VK_DOWN ? 1 : n - 1;
            if (s_hot < 0) s_hot = wp == VK_DOWN ? n - 1 : 0;
            do s_hot = (s_hot + step) % n;
            while (!s_items[s_hot].id);
            InvalidateRect(wnd, nullptr, FALSE);
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && wnd == s_menu) Close();  // щелчок мимо меню
        return 0;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

static void Show(HWND owner, UINT message, int theme, std::vector<Item> items) {
    Close();
    s_owner = owner;
    s_message = message;
    s_items = std::move(items);
    s_colors = Colors(theme);
    s_hot = -1;

    static bool registered = false;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (!registered) {
        WNDCLASSW wc{};
        wc.style = CS_DROPSHADOW;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpfnWndProc = MenuProc;
        wc.lpszClassName = L"ReplayMenu";
        RegisterClassW(&wc);
        registered = true;
    }
    POINT p;
    GetCursorPos(&p);
    s_menu = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"ReplayMenu", L"", WS_POPUP, p.x, p.y, 1, 1,
                             owner, nullptr, instance, nullptr);
    if (!s_menu) return;

    // масштаб того монитора, на котором открывается меню
    using GetDpi = UINT(WINAPI*)(HWND);
    auto getDpi = (GetDpi)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    HDC dc = GetDC(s_menu);
    UINT dpi = getDpi ? getDpi(s_menu) : GetDeviceCaps(dc, LOGPIXELSY);
    s_scale = dpi / 96.0;
    s_font = MakeFont(Px(14), FW_NORMAL);

    int width = Px(240), height = Px(12);
    SelectObject(dc, s_font);
    for (const Item& item : s_items) {
        SIZE a{}, b{};
        GetTextExtentPoint32W(dc, item.text.c_str(), (int)item.text.size(), &a);
        GetTextExtentPoint32W(dc, item.hint.c_str(), (int)item.hint.size(), &b);
        width = std::max(width, (int)(a.cx + b.cx) + Px(36 + 32 + 16));
        height += ItemHeight(item);
    }
    ReleaseDC(s_menu, dc);

    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &monitor);
    int x = p.x + width > monitor.rcWork.right ? p.x - width : p.x;
    int y = p.y + height > monitor.rcWork.bottom ? p.y - height : p.y;
    DwmSet(s_menu, 33, 3);  // Windows 11: слегка скруглённые углы
    SetWindowPos(s_menu, HWND_TOPMOST, x, y, width, height, SWP_SHOWWINDOW);
    SetForegroundWindow(s_menu);
    SetFocus(s_menu);
}

}  // namespace tray

// ---------------------------------------------------------------- окно настроек

namespace ui {

enum {
    ID_OUT = 100, ID_TMP, ID_KEYSAVE, ID_KEYEXIT, ID_WIDTH, ID_HEIGHT, ID_FPS,
    ID_BITRATE, ID_MINUTES, ID_MONITOR, ID_BROWSE_OUT, ID_BROWSE_TMP, ID_MIC,
    ID_LANG_RU, ID_LANG_EN, ID_DARK, ID_LIGHT
};

constexpr int W = 560, H = 694;

struct Field { int id, x, y, w; const wchar_t *ru, *en; };
static const Field kEdits[] = {
    {ID_OUT, 28, 128, 394, L"Готовые записи", L"Saved replays"},
    {ID_TMP, 28, 190, 394, L"Временные файлы (внутри будет папка ReplayBuffer)",
     L"Temporary files (a ReplayBuffer folder is created inside)"},
    {ID_WIDTH, 28, 374, 160, L"Ширина, пикс.", L"Width, px"},
    {ID_HEIGHT, 200, 374, 160, L"Высота, пикс.", L"Height, px"},
    {ID_FPS, 372, 374, 160, L"Кадров в секунду", L"Frames per second"},
    {ID_BITRATE, 28, 436, 160, L"Битрейт, кбит/с", L"Bitrate, kbit/s"},
    {ID_MINUTES, 200, 436, 160, L"Длительность, мин", L"Duration, min"},
    {ID_MONITOR, 372, 436, 160, L"Номер монитора", L"Monitor number"},
};
static const Field kKeys[] = {
    {ID_KEYSAVE, 28, 282, 246, L"Сохранить запись", L"Save replay"},
    {ID_KEYEXIT, 286, 282, 246, L"Выйти без сохранения", L"Exit without saving"},
};

static Config s_cfg;
static HWND s_wnd;
static HFONT s_font, s_bold, s_title;
static HBRUSH s_fieldBrush;
static double s_scale = 1.0;
static int s_result = 0;
static Palette s_c;
static std::wstring s_error;

static int Px(int v) { return (int)(v * s_scale + 0.5); }
static RECT Box(int x, int y, int w, int h) { return RECT{Px(x), Px(y), Px(x + w), Px(y + h)}; }

static void Round(HDC dc, const RECT& r, COLORREF fill, COLORREF border, int radius) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBrush = SelectObject(dc, brush), oldPen = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, Px(radius), Px(radius));
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

// Применяет язык и тему к открытому окну сразу, ещё до сохранения.
static void Restyle() {
    g_lang = s_cfg.lang;
    s_c = Colors(s_cfg.theme);
    s_error.clear();
    if (s_fieldBrush) DeleteObject(s_fieldBrush);
    s_fieldBrush = CreateSolidBrush(s_c.field);
    DwmSet(s_wnd, 20, s_cfg.theme == 0, 19);  // тёмный или светлый заголовок
    SendMessageW(s_wnd, WM_NCACTIVATE, FALSE, 0);
    SendMessageW(s_wnd, WM_NCACTIVATE, TRUE, 0);
    SetWindowTextW(s_wnd, Tr(L"Replay: настройки", L"Replay: settings"));
    RedrawWindow(s_wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static std::wstring GetText(int id) {
    wchar_t text[1024] = {};
    GetWindowTextW(GetDlgItem(s_wnd, id), text, 1024);
    std::wstring s = text;
    size_t a = s.find_first_not_of(L" \""), b = s.find_last_not_of(L" \"");  // пути из Проводника идут в кавычках
    return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
}

// Поле ввода горячей клавиши: щёлкнуть и нажать нужное сочетание.
static DWORD* KeyValue(int id) { return id == ID_KEYSAVE ? &s_cfg.keySave : &s_cfg.keyExit; }

static LRESULT CALLBACK KeyProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    int id = GetDlgCtrlID(wnd);
    switch (msg) {
    case WM_GETDLGCODE: {
        MSG* m = (MSG*)lp;
        if (m && m->message == WM_KEYDOWN && m->wParam == VK_TAB) return 0;
        return DLGC_WANTALLKEYS;
    }
    case WM_LBUTTONDOWN:
        SetFocus(wnd);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(wnd, nullptr, TRUE);
        return 0;
    case WM_CHAR:
    case WM_SYSCHAR:
    case WM_KEYUP:
    case WM_SYSKEYUP:
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        UINT vk = (UINT)wp, mods = 0;
        if (GetKeyState(VK_CONTROL) < 0) mods |= MOD_CONTROL;
        if (GetKeyState(VK_MENU) < 0) mods |= MOD_ALT;
        if (GetKeyState(VK_SHIFT) < 0) mods |= MOD_SHIFT;
        if (vk == VK_CONTROL || vk == VK_MENU || vk == VK_SHIFT || vk == VK_LWIN || vk == VK_RWIN) return 0;
        if (vk == VK_F4 && mods == MOD_ALT) break;  // Alt+F4 закрывает окно
        if (!mods && (vk == VK_ESCAPE || vk == VK_RETURN)) {
            PostMessageW(s_wnd, WM_COMMAND, vk == VK_ESCAPE ? IDCANCEL : IDOK, 0);
            return 0;
        }
        if (!mods && (vk == VK_BACK || vk == VK_DELETE)) *KeyValue(id) = 0;
        else if (mods || (vk >= VK_F1 && vk <= VK_F24))  // одиночная буква мешала бы печатать
            *KeyValue(id) = vk | mods << 8 | ((lp >> 24) & 1) << 16;
        InvalidateRect(wnd, nullptr, TRUE);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(wnd, &ps);
        RECT r;
        GetClientRect(wnd, &r);
        Fill(dc, r, s_c.back);
        bool focus = GetFocus() == wnd;
        Round(dc, r, s_c.field, focus ? s_c.accent : s_c.line, 8);
        std::wstring name = KeyName(*KeyValue(id));
        Text(dc, name.c_str(), r, s_font, *KeyValue(id) ? s_c.ink : s_c.muted, DT_CENTER | DT_VCENTER);
        EndPaint(wnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

static void DrawButton(const DRAWITEMSTRUCT* d) {
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    int id = d->CtlID;
    Fill(dc, r, s_c.back);
    bool focus = (d->itemState & ODS_FOCUS) != 0, down = (d->itemState & ODS_SELECTED) != 0;
    if (id == ID_MIC) {  // переключатель
        int h = Px(22), top = (r.bottom - h) / 2;
        RECT pill{r.left, top, r.left + Px(42), top + h};
        Round(dc, pill, s_cfg.mic ? s_c.accent : s_c.field,
              focus ? s_c.ink : (s_cfg.mic ? s_c.accent : s_c.line), 22);
        int x = s_cfg.mic ? pill.right - h + Px(3) : pill.left + Px(3);
        HBRUSH knob = CreateSolidBrush(s_cfg.mic ? RGB(255, 255, 255) : s_c.muted);
        HGDIOBJ oldBrush = SelectObject(dc, knob), oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, x, top + Px(3), x + h - Px(6) + 1, top + h - Px(3) + 1);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(knob);
        RECT label{pill.right + Px(12), r.top, r.right, r.bottom};
        Text(dc, Tr(L"Записывать микрофон", L"Record microphone"), label, s_font, s_c.ink, DT_LEFT | DT_VCENTER);
        return;
    }
    const wchar_t* caption = L"";
    bool primary = id == IDOK;
    if (id == IDOK) caption = Tr(L"Сохранить", L"Save");
    if (id == IDCANCEL) caption = Tr(L"Отмена", L"Cancel");
    if (id == ID_BROWSE_OUT || id == ID_BROWSE_TMP) caption = Tr(L"Обзор…", L"Browse…");
    if (id == ID_LANG_RU) { caption = L"Русский"; primary = s_cfg.lang == 0; }
    if (id == ID_LANG_EN) { caption = L"English"; primary = s_cfg.lang == 1; }
    if (id == ID_DARK) { caption = Tr(L"Тёмная", L"Dark"); primary = s_cfg.theme == 0; }
    if (id == ID_LIGHT) { caption = Tr(L"Светлая", L"Light"); primary = s_cfg.theme == 1; }
    COLORREF fill = primary ? s_c.accent : (down ? s_c.pressed : s_c.field);
    Round(dc, r, fill, focus ? s_c.ink : (primary ? fill : s_c.line), 8);
    Text(dc, caption, r, primary ? s_bold : s_font, primary ? RGB(255, 255, 255) : s_c.ink, DT_CENTER | DT_VCENTER);
}

static void Paint(HDC dc) {
    RECT all;
    GetClientRect(s_wnd, &all);
    Fill(dc, all, s_c.back);
    auto text = [&](const wchar_t* value, RECT r, HFONT font, COLORREF color) {
        Text(dc, value, r, font, color, DT_LEFT | DT_VCENTER);
    };
    text(Tr(L"Настройки Replay", L"Replay settings"), Box(28, 16, 504, 34), s_title, s_c.ink);
    text(Tr(L"Запись последних минут экрана и звука", L"Records the last minutes of screen and sound"),
         Box(28, 52, 504, 20), s_font, s_c.muted);
    text(Tr(L"ПАПКИ", L"FOLDERS"), Box(28, 84, 504, 20), s_bold, s_c.accent);
    text(Tr(L"ГОРЯЧИЕ КЛАВИШИ", L"HOTKEYS"), Box(28, 238, 504, 20), s_bold, s_c.accent);
    text(Tr(L"ВИДЕО", L"VIDEO"), Box(28, 330, 504, 20), s_bold, s_c.accent);
    text(Tr(L"Ширина и высота 0: как у экрана. Монитор 0: основной.",
            L"Width and height 0: same as screen. Monitor 0: primary."),
         Box(28, 471, 504, 18), s_font, s_c.muted);
    text(Tr(L"Выше 4096×2304 или 4K@60 видео пишется в H.265.", L"Above 4096×2304 or 4K@60 the video is H.265."),
         Box(28, 488, 504, 18), s_font, s_c.muted);
    text(Tr(L"Язык", L"Language"), Box(28, 545, 246, 18), s_font, s_c.muted);
    text(Tr(L"Тема", L"Theme"), Box(286, 545, 246, 18), s_font, s_c.muted);
    text(s_error.c_str(), Box(28, 610, 504, 20), s_font, RGB(220, 64, 76));
    for (const Field& f : kEdits) {
        text(Tr(f.ru, f.en), Box(f.x, f.y - 21, f.id == ID_TMP ? 504 : f.w, 18), s_font, s_c.muted);
        bool focus = GetFocus() == GetDlgItem(s_wnd, f.id);
        Round(dc, Box(f.x, f.y, f.w, 32), s_c.field, focus ? s_c.accent : s_c.line, 8);
    }
    for (const Field& f : kKeys)
        text(Tr(f.ru, f.en), Box(f.x, f.y - 21, f.w, 18), s_font, s_c.muted);
}

static void Browse(int id) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER,
                                __uuidof(IFileOpenDialog), (void**)&dialog)))
        return;
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    IShellItem* item = nullptr;
    if (SUCCEEDED(dialog->Show(s_wnd)) && SUCCEEDED(dialog->GetResult(&item))) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) SetWindowTextW(GetDlgItem(s_wnd, id), path);
        CoTaskMemFree(path);
        item->Release();
    }
    dialog->Release();
}

static bool Fail(int id, const std::wstring& message) {
    s_error = message;  // строка ошибки в самом окне, в цветах темы
    InvalidateRect(s_wnd, nullptr, FALSE);
    MessageBeep(MB_ICONWARNING);
    SetFocus(GetDlgItem(s_wnd, id));
    return false;
}

static bool Number(int id, const wchar_t* name, int lo, int hi, bool zero, int& out) {
    std::wstring s = GetText(id);
    int v = 0;
    bool ok = !s.empty() && s.size() < 7 && s.find_first_not_of(L"0123456789") == std::wstring::npos;
    if (ok) v = (int)wcstol(s.c_str(), nullptr, 10);
    if (!ok || !((zero && v == 0) || (v >= lo && v <= hi))) {
        std::wstring range = std::to_wstring(lo) + L" – " + std::to_wstring(hi);
        return Fail(id, std::wstring(name) + Tr(L": введите число ", L": enter a number ") + range +
                        (zero ? Tr(L" или 0.", L" or 0.") : L"."));
    }
    out = v;
    return true;
}

static bool Folder(int id, std::wstring& out) {
    std::wstring path = TrimSlash(GetText(id));
    bool full = path.size() > 2 && (path[1] == L':' || (path[0] == L'\\' && path[1] == L'\\'));
    if (!full) return Fail(id, Tr(L"Укажите полный путь, например D:\\Replays", L"Enter a full path, for example D:\\Replays"));
    SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);  // создаёт всю цепочку папок
    std::wstring probe = AddSlash(path) + L"replay_write_test.tmp";
    HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
        return Fail(id, Tr(L"Не удаётся записать в папку: ", L"Cannot write to folder: ") + path);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    out = path;
    return true;
}

static bool Apply() {
    Config c = s_cfg;
    if (!Folder(ID_OUT, c.outDir) || !Folder(ID_TMP, c.tmpDir)) return false;
    if (!Number(ID_WIDTH, Tr(L"Ширина", L"Width"), 320, 8192, true, c.width) ||
        !Number(ID_HEIGHT, Tr(L"Высота", L"Height"), 240, 4320, true, c.height) ||
        !Number(ID_FPS, Tr(L"Кадров в секунду", L"Frames per second"), 10, 240, false, c.fps) ||
        !Number(ID_BITRATE, Tr(L"Битрейт", L"Bitrate"), 1000, 150000, false, c.kbps) ||
        !Number(ID_MINUTES, Tr(L"Длительность", L"Duration"), 1, 60, false, c.minutes) ||
        !Number(ID_MONITOR, Tr(L"Монитор", L"Monitor"), 1, 16, true, c.monitor))
        return false;
    c.width &= ~1;  // кодировщику нужны чётные размеры
    c.height &= ~1;
    if (c.keySave && (c.keySave & 0xFFFF) == (c.keyExit & 0xFFFF))
        return Fail(ID_KEYEXIT, Tr(L"Для сохранения и выхода нужны разные сочетания клавиш.",
                                 L"Save and exit need different hotkeys."));
    WriteConfig(c);
    return true;
}

static void Create(HINSTANCE instance) {
    auto child = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w, int h) {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style,
                                 Px(x), Px(y), Px(w), Px(h), s_wnd, (HMENU)(INT_PTR)id, instance, nullptr);
        SendMessageW(c, WM_SETFONT, (WPARAM)s_font, FALSE);
        return c;
    };
    // порядок создания задаёт порядок обхода по Tab
    auto edit = [&](int i, const std::wstring& value) {
        const Field& f = kEdits[i];
        DWORD style = ES_AUTOHSCROLL | (i >= 2 ? ES_NUMBER : 0);
        child(L"EDIT", value.c_str(), style, f.id, f.x + 10, f.y + 6, f.w - 20, 20);
    };
    edit(0, s_cfg.outDir);
    child(L"BUTTON", L"", BS_OWNERDRAW, ID_BROWSE_OUT, 434, 128, 98, 32);
    edit(1, s_cfg.tmpDir);
    child(L"BUTTON", L"", BS_OWNERDRAW, ID_BROWSE_TMP, 434, 190, 98, 32);
    for (const Field& f : kKeys) child(L"ReplayHotkey", L"", 0, f.id, f.x, f.y, f.w, 32);
    const int values[] = {s_cfg.width, s_cfg.height, s_cfg.fps, s_cfg.kbps, s_cfg.minutes, s_cfg.monitor};
    for (int i = 0; i < 6; ++i) edit(i + 2, std::to_wstring(values[i]));
    child(L"BUTTON", L"", BS_OWNERDRAW, ID_MIC, 28, 506, 260, 28);
    child(L"BUTTON", L"", BS_OWNERDRAW, ID_LANG_RU, 28, 566, 119, 32);
    child(L"BUTTON", L"", BS_OWNERDRAW, ID_LANG_EN, 155, 566, 119, 32);
    child(L"BUTTON", L"", BS_OWNERDRAW, ID_DARK, 286, 566, 119, 32);
    child(L"BUTTON", L"", BS_OWNERDRAW, ID_LIGHT, 413, 566, 119, 32);
    child(L"BUTTON", L"", BS_OWNERDRAW, IDCANCEL, 272, 640, 120, 36);
    child(L"BUTTON", L"", BS_OWNERDRAW, IDOK, 404, 640, 128, 36);
}

static LRESULT CALLBACK Proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(wnd, &ps);
        Paint(dc);
        EndPaint(wnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, s_c.ink);
        SetBkColor((HDC)wp, s_c.field);
        return (LRESULT)s_fieldBrush;
    case WM_DRAWITEM:
        DrawButton((const DRAWITEMSTRUCT*)lp);
        return TRUE;
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (code == EN_SETFOCUS || code == EN_KILLFOCUS) {
            if (id >= ID_OUT && id <= ID_MONITOR) InvalidateRect(wnd, nullptr, FALSE);
        }
        if (code != BN_CLICKED) return 0;
        if (id == ID_BROWSE_OUT) Browse(ID_OUT);
        if (id == ID_BROWSE_TMP) Browse(ID_TMP);
        if (id == ID_MIC) {
            s_cfg.mic = !s_cfg.mic;
            InvalidateRect(GetDlgItem(wnd, ID_MIC), nullptr, FALSE);
        }
        if (id == ID_LANG_RU || id == ID_LANG_EN) {
            s_cfg.lang = id == ID_LANG_EN;
            Restyle();
        }
        if (id == ID_DARK || id == ID_LIGHT) {
            s_cfg.theme = id == ID_LIGHT;
            Restyle();
        }
        if (id == IDOK && Apply()) {
            s_result = EXIT_SAVED;
            DestroyWindow(wnd);
        }
        if (id == IDCANCEL) DestroyWindow(wnd);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

static int Run(HINSTANCE instance) {
    SetProcessDPIAware();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    s_cfg = ReadConfig();

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HDC screen = GetDC(nullptr);
    s_scale = GetDeviceCaps(screen, LOGPIXELSY) / 96.0;
    ReleaseDC(nullptr, screen);
    s_scale = std::min(s_scale, (work.bottom - work.top) / (H + 48.0));  // должно влезть в экран

    s_font = MakeFont(Px(14), FW_NORMAL);
    s_bold = MakeFont(Px(13), FW_SEMIBOLD);
    s_title = MakeFont(Px(26), FW_SEMIBOLD);
    g_lang = s_cfg.lang;
    s_c = Colors(s_cfg.theme);
    s_fieldBrush = CreateSolidBrush(s_c.field);

    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.lpfnWndProc = Proc;
    wc.lpszClassName = kSettingsClass;
    RegisterClassW(&wc);
    wc.lpfnWndProc = KeyProc;
    wc.lpszClassName = L"ReplayHotkey";
    RegisterClassW(&wc);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT r{0, 0, Px(W), Px(H)};
    AdjustWindowRect(&r, style, FALSE);
    int width = r.right - r.left, height = r.bottom - r.top;
    s_wnd = CreateWindowExW(0, kSettingsClass, L"Replay", style,
                            work.left + (work.right - work.left - width) / 2,
                            work.top + std::max(0, (int)(work.bottom - work.top - height) / 2),
                            width, height, nullptr, nullptr, instance, nullptr);

    Create(instance);
    Restyle();
    ShowWindow(s_wnd, SW_SHOW);
    SetForegroundWindow(s_wnd);
    SetFocus(GetDlgItem(s_wnd, ID_OUT));

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        // Enter на кнопке нажимает её, а не "Сохранить"
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            int id = GetDlgCtrlID(msg.hwnd);
            if (id == IDCANCEL || (id >= ID_BROWSE_OUT && id <= ID_LIGHT)) {
                SendMessageW(msg.hwnd, BM_CLICK, 0, 0);
                continue;
            }
        }
        if (IsDialogMessageW(s_wnd, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    DeleteObject(s_font);
    DeleteObject(s_bold);
    DeleteObject(s_title);
    DeleteObject(s_fieldBrush);
    CoUninitialize();
    return s_result;
}

}  // namespace ui
