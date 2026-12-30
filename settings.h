#pragma once

constexpr wchar_t kRegKey[] = L"Software\\ReplayBuffer";
constexpr wchar_t kSettingsClass[] = L"ReplaySettings";
constexpr int EXIT_SAVED = 10;

// Горячая клавиша: биты 0-7 код клавиши, 8-15 MOD_*, 16 признак "расширенной" клавиши.
struct Config {
    int minutes = 5, fps = 30, kbps = 8000, width = 0, height = 0, monitor = 0, mic = 0;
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
    c.fps = ReadInt(L"fps", c.fps, 10, 60);
    c.kbps = ReadInt(L"bitrate", c.kbps, 1000, 50000);
    c.width = ReadInt(L"width", 0, 0, 4096);
    c.height = ReadInt(L"height", 0, 0, 2304);
    c.monitor = ReadInt(L"monitor", 0, 0, 16);
    c.mic = ReadInt(L"mic", 0, 0, 1);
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
    WriteInt(L"keySave", c.keySave);
    WriteInt(L"keyExit", c.keyExit);
    WriteText(L"outDir", c.outDir);
    WriteText(L"tmpDir", c.tmpDir);
}



static std::wstring KeyName(DWORD key) {
    UINT vk = key & 0xFF, mods = (key >> 8) & 0xFF;
    if (!vk) return L"не задано";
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
    return s + L"клавиша " + std::to_wstring(vk);
}



namespace ui {

enum {
    ID_OUT = 100, ID_TMP, ID_KEYSAVE, ID_KEYEXIT, ID_WIDTH, ID_HEIGHT, ID_FPS,
    ID_BITRATE, ID_MINUTES, ID_MONITOR, ID_BROWSE_OUT, ID_BROWSE_TMP, ID_MIC
};

constexpr int W = 560, H = 608;
constexpr COLORREF BACK = RGB(24, 24, 29), FIELD = RGB(38, 38, 46), LINE = RGB(62, 62, 74),
                   INK = RGB(236, 236, 242), MUTED = RGB(148, 148, 164), ACCENT = RGB(99, 102, 241);

struct Field { int id, x, y, w; const wchar_t* label; };
static const Field kEdits[] = {
    {ID_OUT, 28, 128, 394, L"Готовые записи"},
    {ID_TMP, 28, 190, 394, L"Временные файлы (внутри будет папка ReplayBuffer)"},
    {ID_WIDTH, 28, 374, 160, L"Ширина, пикс."},
    {ID_HEIGHT, 200, 374, 160, L"Высота, пикс."},
    {ID_FPS, 372, 374, 160, L"Кадров в секунду"},
    {ID_BITRATE, 28, 436, 160, L"Битрейт, кбит/с"},
    {ID_MINUTES, 200, 436, 160, L"Длительность, мин"},
    {ID_MONITOR, 372, 436, 160, L"Номер монитора"},
};
static const Field kKeys[] = {
    {ID_KEYSAVE, 28, 282, 246, L"Сохранить запись"},
    {ID_KEYEXIT, 286, 282, 246, L"Выйти без сохранения"},
};

static Config s_cfg;
static HWND s_wnd;
static HFONT s_font, s_bold, s_title;
static HBRUSH s_fieldBrush;
static double s_scale = 1.0;
static int s_result = 0;

static int Px(int v) { return (int)(v * s_scale + 0.5); }
static RECT Box(int x, int y, int w, int h) { return RECT{Px(x), Px(y), Px(x + w), Px(y + h)}; }

static HFONT Font(int size, int weight) {
    return CreateFontW(-Px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}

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

static void Text(HDC dc, const wchar_t* text, RECT r, HFONT font, COLORREF color, UINT format) {
    SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, text, -1, &r, format | DT_SINGLELINE | DT_NOPREFIX);
}

static std::wstring GetText(int id) {
    wchar_t text[1024] = {};
    GetWindowTextW(GetDlgItem(s_wnd, id), text, 1024);
    std::wstring s = text;
    size_t a = s.find_first_not_of(L" \""), b = s.find_last_not_of(L" \"");  // пути из Проводника идут в кавычках
    return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
}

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
        HBRUSH back = CreateSolidBrush(BACK);
        FillRect(dc, &r, back);
        DeleteObject(back);
        bool focus = GetFocus() == wnd;
        Round(dc, r, FIELD, focus ? ACCENT : LINE, 8);
        std::wstring name = KeyName(*KeyValue(id));
        Text(dc, name.c_str(), r, s_font, *KeyValue(id) ? INK : MUTED, DT_CENTER | DT_VCENTER);
        EndPaint(wnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

static void DrawButton(const DRAWITEMSTRUCT* d) {
    HDC dc = d->hDC;
    RECT r = d->rcItem;
    HBRUSH back = CreateSolidBrush(BACK);
    FillRect(dc, &r, back);
    DeleteObject(back);
    bool focus = (d->itemState & ODS_FOCUS) != 0, down = (d->itemState & ODS_SELECTED) != 0;
    if (d->CtlID == ID_MIC) {  // переключатель
        int h = Px(22), top = (r.bottom - h) / 2;
        RECT pill{r.left, top, r.left + Px(42), top + h};
        Round(dc, pill, s_cfg.mic ? ACCENT : FIELD, focus ? INK : (s_cfg.mic ? ACCENT : LINE), 22);
        int x = s_cfg.mic ? pill.right - h + Px(3) : pill.left + Px(3);
        RECT knob{x, top + Px(3), x + h - Px(6), top + h - Px(3)};
        HBRUSH white = CreateSolidBrush(INK);
        HGDIOBJ oldBrush = SelectObject(dc, white), oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, knob.left, knob.top, knob.right + 1, knob.bottom + 1);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(white);
        RECT label{pill.right + Px(12), r.top, r.right, r.bottom};
        Text(dc, L"Записывать микрофон", label, s_font, INK, DT_LEFT | DT_VCENTER);
        return;
    }
    bool primary = d->CtlID == IDOK;
    COLORREF fill = primary ? (down ? RGB(79, 82, 200) : ACCENT) : (down ? LINE : FIELD);
    Round(dc, r, fill, focus ? INK : (primary ? fill : LINE), 8);
    wchar_t caption[64] = {};
    GetWindowTextW(d->hwndItem, caption, 64);
    Text(dc, caption, r, primary ? s_bold : s_font, primary ? RGB(255, 255, 255) : INK, DT_CENTER | DT_VCENTER);
}

static void Paint(HDC dc) {
    RECT all;
    GetClientRect(s_wnd, &all);
    HBRUSH back = CreateSolidBrush(BACK);
    FillRect(dc, &all, back);
    DeleteObject(back);
    Text(dc, L"Настройки Replay", Box(28, 16, 504, 34), s_title, INK, DT_LEFT | DT_VCENTER);
    Text(dc, L"Запись последних минут экрана и звука", Box(28, 52, 504, 20), s_font, MUTED, DT_LEFT | DT_VCENTER);
    Text(dc, L"ПАПКИ", Box(28, 84, 504, 20), s_bold, ACCENT, DT_LEFT | DT_VCENTER);
    Text(dc, L"ГОРЯЧИЕ КЛАВИШИ", Box(28, 238, 504, 20), s_bold, ACCENT, DT_LEFT | DT_VCENTER);
    Text(dc, L"ВИДЕО", Box(28, 330, 504, 20), s_bold, ACCENT, DT_LEFT | DT_VCENTER);
    Text(dc, L"Ширина и высота 0: как у экрана. Монитор 0: основной.", Box(28, 474, 504, 20), s_font, MUTED,
         DT_LEFT | DT_VCENTER);
    for (const Field& f : kEdits) {
        Text(dc, f.label, Box(f.x, f.y - 21, f.id == ID_TMP ? 504 : f.w, 18), s_font, MUTED, DT_LEFT | DT_VCENTER);
        bool focus = GetFocus() == GetDlgItem(s_wnd, f.id);
        Round(dc, Box(f.x, f.y, f.w, 32), FIELD, focus ? ACCENT : LINE, 8);
    }
    for (const Field& f : kKeys)
        Text(dc, f.label, Box(f.x, f.y - 21, f.w, 18), s_font, MUTED, DT_LEFT | DT_VCENTER);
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
    MessageBoxW(s_wnd, message.c_str(), L"Replay", MB_ICONWARNING);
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
        return Fail(id, std::wstring(name) + L": введите число " + range + (zero ? L" или 0." : L"."));
    }
    out = v;
    return true;
}

static bool Folder(int id, std::wstring& out) {
    std::wstring path = TrimSlash(GetText(id));
    bool full = path.size() > 2 && (path[1] == L':' || (path[0] == L'\\' && path[1] == L'\\'));
    if (!full) return Fail(id, L"Укажите полный путь, например D:\\Replays");
    SHCreateDirectoryExW(nullptr, path.c_str(), nullptr); 
    std::wstring probe = AddSlash(path) + L"replay_write_test.tmp";
    HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS)
        return Fail(id, L"Не удаётся записать в папку:\n" + path);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    out = path;
    return true;
}

static bool Apply() {
    Config c = s_cfg;
    if (!Folder(ID_OUT, c.outDir) || !Folder(ID_TMP, c.tmpDir)) return false;
    if (!Number(ID_WIDTH, L"Ширина", 320, 4096, true, c.width) ||
        !Number(ID_HEIGHT, L"Высота", 240, 2304, true, c.height) ||
        !Number(ID_FPS, L"Кадров в секунду", 10, 60, false, c.fps) ||
        !Number(ID_BITRATE, L"Битрейт", 1000, 50000, false, c.kbps) ||
        !Number(ID_MINUTES, L"Длительность", 1, 60, false, c.minutes) ||
        !Number(ID_MONITOR, L"Монитор", 1, 16, true, c.monitor))
        return false;
    c.width &= ~1;
    c.height &= ~1;
    if (c.keySave && (c.keySave & 0xFFFF) == (c.keyExit & 0xFFFF))
        return Fail(ID_KEYEXIT, L"Для сохранения и выхода нужны разные сочетания клавиш.");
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
   
    auto edit = [&](int i, const std::wstring& value) {
        const Field& f = kEdits[i];
        DWORD style = ES_AUTOHSCROLL | (i >= 2 ? ES_NUMBER : 0);
        child(L"EDIT", value.c_str(), style, f.id, f.x + 10, f.y + 6, f.w - 20, 20);
    };
    edit(0, s_cfg.outDir);
    child(L"BUTTON", L"Обзор…", BS_OWNERDRAW, ID_BROWSE_OUT, 434, 128, 98, 32);
    edit(1, s_cfg.tmpDir);
    child(L"BUTTON", L"Обзор…", BS_OWNERDRAW, ID_BROWSE_TMP, 434, 190, 98, 32);
    for (const Field& f : kKeys) child(L"ReplayHotkey", L"", 0, f.id, f.x, f.y, f.w, 32);
    const int values[] = {s_cfg.width, s_cfg.height, s_cfg.fps, s_cfg.kbps, s_cfg.minutes, s_cfg.monitor};
    for (int i = 0; i < 6; ++i) edit(i + 2, std::to_wstring(values[i]));
    child(L"BUTTON", L"", BS_OWNERDRAW, ID_MIC, 28, 506, 260, 28);
    child(L"BUTTON", L"Отмена", BS_OWNERDRAW, IDCANCEL, 272, 552, 120, 36);
    child(L"BUTTON", L"Сохранить", BS_OWNERDRAW, IDOK, 404, 552, 128, 36);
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
        SetTextColor((HDC)wp, INK);
        SetBkColor((HDC)wp, FIELD);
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
    s_scale = std::min(s_scale, (work.bottom - work.top) / (H + 48.0));

    s_font = Font(14, FW_NORMAL);
    s_bold = Font(13, FW_SEMIBOLD);
    s_title = Font(26, FW_SEMIBOLD);
    s_fieldBrush = CreateSolidBrush(FIELD);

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

    if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll")) {  // тёмный заголовок окна
        using SetAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        auto set = (SetAttribute)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
        BOOL dark = TRUE;
        if (set && FAILED(set(s_wnd, 20, &dark, sizeof dark))) set(s_wnd, 19, &dark, sizeof dark);
    }

    Create(instance);
    ShowWindow(s_wnd, SW_SHOW);
    SetForegroundWindow(s_wnd);
    SetFocus(GetDlgItem(s_wnd, ID_OUT));

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            int id = GetDlgCtrlID(msg.hwnd);
            if (id == IDCANCEL || id == ID_MIC || id == ID_BROWSE_OUT || id == ID_BROWSE_TMP) {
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

}  
