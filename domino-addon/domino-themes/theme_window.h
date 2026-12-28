// The theme window: Preferences > Domino+ > Theme...
#pragma once
#include <commdlg.h>
#include "preview.h"

static bool DominoFolder(char (&dir)[MAX_PATH]) {
    if (!GetModuleFileNameA(nullptr, dir, MAX_PATH)) return false;
    char* slash = strrchr(dir, '\\');
    if (slash) *slash = 0;
    return slash != nullptr;
}

static bool ThemeFile(const char* name, char (&file)[MAX_PATH]) {
    char dir[MAX_PATH];
    if (strpbrk(name, "\\/:") || !DominoFolder(dir)) return false;
    return _snprintf_s(file, _TRUNCATE, "%s\\themes\\%s.ini", dir, name) > 0;
}

namespace themewindow {
static const char kNormal[] = "Normal", kDark[] = "Dark", kOwn[] = "My theme";   // the first two stay as they are: changes go to a new theme
enum { ID_THEME = 100, ID_USE, ID_SAVE_AS, ID_NAME, ID_STANDARD, ID_PREVIEW, ID_COLOR = 200, ID_LABEL = 250 };
static const int kLongestName = 40;

struct State {
    const char* ini;                                   // Domino Link's settings
    std::string name, nameBefore;                      // "": Normal
    Theme theme, before;
    bool changed, normalBefore;
    bool use;                                          // "Use themes"
    int hover;                                         // the colour under the mouse, or -1: it blinks in the preview
    bool blink;
};
static State g;
static HFONT g_font;

static HWND Add(HWND to, const char* cls, const char* text, DWORD style, int x, int y, int w, int h, int id) {
    RECT r = {x, y, x + w, y + h};
    MapDialogRect(to, &r);
    HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, r.left, r.top, r.right - r.left, r.bottom - r.top, to,
                             (HMENU)(INT_PTR)id, GetModuleHandleA(nullptr), nullptr);
    SendMessageA(c, WM_SETFONT, (WPARAM)g_font, FALSE);
    return c;
}

static void ShowChoice(HWND w) {                       // the chosen theme, in the window and in Domino
    CheckDlgButton(w, ID_USE, g.use ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemTextA(w, ID_USE, g.use == g_running ? "&Use themes" : "&Use themes (after a restart)");
    EnableWindow(GetDlgItem(w, ID_THEME), g.use);
    EnableWindow(GetDlgItem(w, ID_SAVE_AS), g.use);
    for (int i = 0; i < _countof(kParts); i++) {
        EnableWindow(GetDlgItem(w, ID_COLOR + i), g.use);
        InvalidateRect(GetDlgItem(w, ID_COLOR + i), nullptr, FALSE);
    }
    InvalidateRect(GetDlgItem(w, ID_PREVIEW), nullptr, FALSE);
    if (g_running) UseTheme(g.theme, !g.use || g.name.empty());
}

static void Hover(HWND w, int part) {
    if (part == g.hover) return;
    g.hover = part;
    g.blink = part >= 0;
    if (part >= 0) SetTimer(w, ID_PREVIEW, 350, nullptr);
    else KillTimer(w, ID_PREVIEW);
    InvalidateRect(GetDlgItem(w, ID_PREVIEW), nullptr, FALSE);
}

static void FillThemes(HWND w) {
    HWND list = GetDlgItem(w, ID_THEME);
    SendMessageA(list, CB_RESETCONTENT, 0, 0);
    SendMessageA(list, CB_ADDSTRING, 0, (LPARAM)kNormal);
    char all[MAX_PATH];
    WIN32_FIND_DATAA f;
    HANDLE h = ThemeFile("*", all) ? FindFirstFileA(all, &f) : INVALID_HANDLE_VALUE;
    bool listed = false;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (char* dot = strrchr(f.cFileName, '.')) *dot = 0;
            listed = listed || g.name == f.cFileName;
            SendMessageA(list, CB_ADDSTRING, 0, (LPARAM)f.cFileName);
        } while (FindNextFileA(h, &f));
        FindClose(h);
    }
    if (!listed && !g.name.empty()) SendMessageA(list, CB_ADDSTRING, 0, (LPARAM)g.name.c_str());
    LRESULT i = SendMessageA(list, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)(g.name.empty() ? kNormal : g.name.c_str()));
    SendMessageA(list, CB_SETCURSEL, i < 0 ? 0 : i, 0);
}

static bool Exists(const char* name) {
    char file[MAX_PATH];
    return ThemeFile(name, file) && GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES;
}

static std::string FreeName() {                        // My theme, My theme 2, ...
    std::string name = kOwn;
    for (int i = 2; Exists(name.c_str()); i++) name = std::string(kOwn) + " " + std::to_string(i);
    return name;
}

static void Changed(HWND w) {
    g.changed = true;
    if (g.name.empty() || g.name == kDark) {
        g.name = FreeName();
        FillThemes(w);
    }
    ShowChoice(w);
}

static void Readable(Theme& t) {                       // the menus just got a colour: keep their letters readable
    auto away = [&](Pixel p) { return abs(Brightness(p) - Brightness(t.menu)); };
    for (Pixel p : {t.text, NormalTheme().text, (Pixel)0xFFFFFF})
        if (away(p) >= 110) {
            t.menuText = p;
            return;
        }
}

static Theme With(Theme t, Pixel Theme::*what, Pixel color) {   // the theme after this change
    if (t.*what == color) return t;
    t.*what = color;
    if (what == &Theme::menu) {
        if (color == NormalTheme().menu) t.menuText = NormalTheme().menuText;
        else if (!t.colorMenus) Readable(t);
    }
    CheckMenus(t);
    t.dark = Brightness(t.background) < Brightness(t.text);
    Greys(t, t.background);
    return t;
}

// While the colour window is open, Domino and the preview already show its colour.
struct Picking { HWND window; Pixel Theme::*what; Theme start; Pixel shown; };
static Picking g_pick;

static void ShowPicked(Pixel color) {
    if (color == g_pick.shown) return;
    g_pick.shown = color;
    g.theme = With(g_pick.start, g_pick.what, color);
    Theme t = g.theme;
    t.dark = g_pick.start.dark;                        // title bars and menus wait for OK
    t.colorMenus = g_pick.start.colorMenus;
    if (g_running) UseTheme(t, g.name.empty() && color == g_pick.start.*g_pick.what);
    for (int i = 0; i < _countof(kParts); i++) InvalidateRect(GetDlgItem(g_pick.window, ID_COLOR + i), nullptr, FALSE);
    InvalidateRect(GetDlgItem(g_pick.window, ID_PREVIEW), nullptr, FALSE);
}

static void PlaceBeside(HWND w) {                      // the colour window must not hide the preview
    RECT r, theme, preview;
    GetWindowRect(w, &r);
    GetWindowRect(g_pick.window, &theme);
    GetWindowRect(GetDlgItem(g_pick.window, ID_PREVIEW), &preview);
    MONITORINFO m = {sizeof m};
    GetMonitorInfoA(MonitorFromWindow(g_pick.window, MONITOR_DEFAULTTONEAREST), &m);
    int width = r.right - r.left, height = r.bottom - r.top, gap = 8;
    int x = preview.left - gap - width;
    if (x < m.rcWork.left) x = min(theme.right + gap, m.rcWork.right - width);
    int y = max(m.rcWork.top, min(theme.top + GetSystemMetrics(SM_CYCAPTION) + gap, m.rcWork.bottom - height));
    SetWindowPos(w, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// Windows' colour window with a button "Standard": it selects the colour that Domino has without a theme.
static UINT_PTR CALLBACK ColorProc(HWND w, UINT msg, WPARAM wp, LPARAM) {
    static const UINT select = RegisterWindowMessageA(SETRGBSTRINGA);
    if (msg == WM_INITDIALOG) {
        HWND more = GetDlgItem(w, 719);                // "Define Custom Colors >>", never needed: they are always shown
        RECT r;
        GetWindowRect(more, &r);
        MapWindowPoints(nullptr, w, (POINT*)&r, 2);
        ShowWindow(more, SW_HIDE);
        HWND b = CreateWindowExA(0, "BUTTON", "&Standard", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, r.left, r.top, r.right - r.left,
                                 r.bottom - r.top, w, (HMENU)(INT_PTR)ID_STANDARD, (HINSTANCE)GetWindowLongPtrA(w, GWLP_HINSTANCE), nullptr);
        SendMessageA(b, WM_SETFONT, SendMessageA(w, WM_GETFONT, 0, 0), FALSE);
        SetWindowPos(b, more, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        PlaceBeside(w);
        SetTimer(w, ID_PREVIEW, 40, nullptr);
    }
    if (msg == WM_TIMER && wp == ID_PREVIEW) {
        Pixel color = 0;
        for (int id = 706; id <= 708; id++) {          // its fields for red, green and blue
            BOOL ok;
            UINT v = GetDlgItemInt(w, id, &ok, FALSE);
            if (!ok || v > 255) return 1;              // still typing
            color = color << 8 | v;
        }
        ShowPicked(color);
        return 1;
    }
    if (msg != WM_COMMAND || LOWORD(wp) != ID_STANDARD) return 0;
    SendMessageA(w, select, 0, ToColor(NormalTheme().*g_pick.what));
    return 1;
}

static void PickColor(HWND w, int part) {
    static COLORREF own[16];
    Hover(w, -1);
    g_pick = {w, kParts[part].color, g.theme, g.theme.*kParts[part].color};
    CHOOSECOLORA c = {sizeof c};
    c.hwndOwner = w;
    c.rgbResult = ToColor(g_pick.shown);
    c.lpCustColors = own;
    c.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ENABLEHOOK;
    c.lpfnHook = ColorProc;
    bool ok = ChooseColorA(&c) != 0;
    Pixel color = ToColor(c.rgbResult);
    g.theme = g_pick.start;
    if (ok && color != g_pick.start.*g_pick.what) {
        g.theme = With(g_pick.start, g_pick.what, color);
        Changed(w);
    } else {
        ShowChoice(w);
    }
}

static bool WriteTheme(HWND w, const char* name) {
    char file[MAX_PATH], dir[MAX_PATH], value[8];
    bool ok = ThemeFile(name, file);
    if (ok) {
        strcpy_s(dir, file);
        *strrchr(dir, '\\') = 0;
        CreateDirectoryA(dir, nullptr);
    }
    for (auto& p : kParts) {
        sprintf_s(value, "%06lX", g.theme.*p.color & 0xFFFFFF);
        ok = ok && WritePrivateProfileStringA("Theme", p.key, value, file);
    }
    if (!ok) MessageBoxA(w, "The theme can't be saved in Domino's folder.", "Domino+", MB_ICONWARNING);
    return ok;
}

static bool Save(HWND w) {
    if (g.changed && !g.name.empty() && !WriteTheme(w, g.name.c_str())) return false;
    WritePrivateProfileStringA("Look", "Theme", g.name.empty() ? nullptr : g.name.c_str(), g.ini);
    WritePrivateProfileStringA("Look", "Themes", g.use ? nullptr : "0", g.ini);
    return true;
}

static bool GoodName(HWND w, std::string* name) {      // false: the user was told or said no
    size_t from = name->find_first_not_of(" "), to = name->find_last_not_of(" .");
    *name = from == std::string::npos || to == std::string::npos || to < from ? "" : name->substr(from, to - from + 1);
    if (name->empty() || name->find_first_of("\\/:*?\"<>|") != std::string::npos) {
        MessageBoxA(w, "Type a name without \\ / : * ? \" < > |", "Domino+", MB_ICONWARNING);
        return false;
    }
    if (!_stricmp(name->c_str(), kNormal) || !_stricmp(name->c_str(), kDark)) {
        MessageBoxA(w, "Domino+ has a theme with this name. Choose another one.", "Domino+", MB_ICONWARNING);
        return false;
    }
    return !Exists(name->c_str()) || MessageBoxA(w, "There is a theme with this name. Replace it?", "Domino+", MB_YESNO | MB_ICONQUESTION) == IDYES;
}

static INT_PTR CALLBACK NameProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrA(w, DWLP_USER, lp);
        Add(w, "STATIC", "&Name:", SS_CENTERIMAGE, 8, 8, 28, 12, -1);
        HWND edit = Add(w, "EDIT", ((std::string*)lp)->c_str(), WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 38, 8, 114, 12, ID_NAME);
        Add(w, "BUTTON", "Save", BS_DEFPUSHBUTTON | WS_TABSTOP, 48, 28, 50, 14, IDOK);
        Add(w, "BUTTON", "Cancel", BS_PUSHBUTTON | WS_TABSTOP, 102, 28, 50, 14, IDCANCEL);
        SendMessageA(edit, EM_LIMITTEXT, kLongestName, 0);
        SendMessageA(edit, EM_SETSEL, 0, -1);
        SetFocus(edit);
        return FALSE;
    }
    if (msg != WM_COMMAND) return FALSE;
    if (LOWORD(wp) == IDCANCEL) EndDialog(w, IDCANCEL);
    if (LOWORD(wp) == IDOK) {
        char text[kLongestName + 1];
        GetDlgItemTextA(w, ID_NAME, text, sizeof text);
        std::string name = text;
        if (GoodName(w, &name)) {
            *(std::string*)GetWindowLongPtrA(w, DWLP_USER) = name;
            EndDialog(w, IDOK);
        }
    }
    return TRUE;
}

static INT_PTR Open(HWND owner, const wchar_t* title, short width, short height, DLGPROC proc, LPARAM param) {
    struct { DLGTEMPLATE d; WORD menu, cls, title, size; wchar_t font[13]; } box = {
        {WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT, 0, 0, 0, 0, width, height}, 0, 0, 0, 8, L"MS Shell Dlg"};
    struct Start { const wchar_t* title; DLGPROC proc; LPARAM param; } start = {title, proc, param};
    return DialogBoxIndirectParamA(GetModuleHandleA(nullptr), &box.d, owner, [](HWND w, UINT msg, WPARAM wp, LPARAM lp) -> INT_PTR {
        if (msg != WM_INITDIALOG) return FALSE;
        auto s = (Start*)lp;
        SetWindowTextW(w, s->title);
        SetWindowLongPtrA(w, DWLP_DLGPROC, (LONG_PTR)s->proc);
        return s->proc(w, msg, wp, s->param);
    }, (LPARAM)&start);
}

static void SaveAs(HWND w) {                           // right away: the new theme stays, also after Cancel
    std::string name = g.changed ? g.name : FreeName();
    if (Open(w, L"Save theme as", 160, 50, NameProc, (LPARAM)&name) != IDOK || !WriteTheme(w, name.c_str())) return;
    g.name = name;
    g.changed = false;
    FillThemes(w);
    ShowChoice(w);
}

static void DrawColor(const DRAWITEMSTRUCT& d) {
    int part = (int)d.CtlID - ID_COLOR, w = d.rcItem.right - d.rcItem.left, h = d.rcItem.bottom - d.rcItem.top;
    Pixel c = d.itemState & ODS_DISABLED ? GetSysColor(COLOR_BTNFACE) & 0xFFFFFF : g.theme.*kParts[part].color | kDone;   // not recoloured
    if (GetObjectType(d.hDC) != OBJ_MEMDC) c &= 0xFFFFFF;
    BITMAPINFO bi = {};
    bi.bmiHeader = {sizeof bi.bmiHeader, 1, 1, 1, 32};
    FrameRect(d.hDC, &d.rcItem, GetSysColorBrush(d.itemState & ODS_FOCUS ? COLOR_WINDOWTEXT : COLOR_3DSHADOW));
    std::vector<Pixel> all((size_t)w * h, c);
    bi.bmiHeader.biWidth = w - 2;
    bi.bmiHeader.biHeight = h - 2;
    SetDIBitsToDevice(d.hDC, d.rcItem.left + 1, d.rcItem.top + 1, w - 2, h - 2, 0, 0, 0, h - 2, all.data(), &bi, DIB_RGB_COLORS);
}

static void DrawPreview(const DRAWITEMSTRUCT& d) {
    int w = d.rcItem.right - d.rcItem.left, h = d.rcItem.bottom - d.rcItem.top;
    Theme t = g.use ? g.theme : NormalTheme();
    if (g.use && g.hover >= 0 && g.blink) {
        Pixel& c = t.*kParts[g.hover].color;
        c = abs(Brightness(c) - Brightness(0xFF3DA5)) < 40 && Colorfulness(c) > 80 ? 0x00E0FF : 0xFF3DA5;
    }
    std::vector<Pixel> all = Preview(w, h, g_font).Colors(t);
    for (Pixel& p : all) p |= GetObjectType(d.hDC) == OBJ_MEMDC ? kDone : 0;   // not recoloured
    BITMAPINFO bi = {};
    bi.bmiHeader = {sizeof bi.bmiHeader, w, -h, 1, 32};
    SetDIBitsToDevice(d.hDC, d.rcItem.left, d.rcItem.top, w, h, 0, 0, 0, h, all.data(), &bi, DIB_RGB_COLORS);
}

static INT_PTR CALLBACK Proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) {
        g_font = (HFONT)SendMessageA(GetWindow(w, GW_OWNER), WM_GETFONT, 0, 0);   // Domino's
        Add(w, "STATIC", "&Theme:", SS_CENTERIMAGE, 8, 8, 30, 12, -1);
        Add(w, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 40, 8, 90, 120, ID_THEME);
        Add(w, "BUTTON", "", BS_AUTOCHECKBOX | WS_TABSTOP, 138, 9, 108, 10, ID_USE);
        const int rows = (_countof(kParts) + 1) / 2;
        for (int i = 0; i < _countof(kParts); i++) {
            int x = 8 + 122 * (i / rows), y = 30 + 15 * (i % rows);
            Add(w, "BUTTON", kParts[i].label, BS_OWNERDRAW | WS_TABSTOP, x, y, 22, 11, ID_COLOR + i);
            Add(w, "STATIC", kParts[i].label, SS_CENTERIMAGE | SS_NOTIFY, x + 27, y, 92, 11, ID_LABEL + i);
        }
        Add(w, "STATIC", "Preview:", SS_CENTERIMAGE, 252, 8, 100, 12, -1);
        Add(w, "BUTTON", "Preview", BS_OWNERDRAW, 252, 30, 160, 146, ID_PREVIEW);
        Add(w, "BUTTON", "&Save as...", BS_PUSHBUTTON | WS_TABSTOP, 8, 187, 58, 14, ID_SAVE_AS);
        Add(w, "BUTTON", "OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 308, 187, 50, 14, IDOK);
        Add(w, "BUTTON", "Cancel", BS_PUSHBUTTON | WS_TABSTOP, 362, 187, 50, 14, IDCANCEL);
        FillThemes(w);
        ShowChoice(w);
        return TRUE;
    }
    if (msg == WM_SETCURSOR) {                         // wp: what is under the mouse
        int id = GetDlgCtrlID((HWND)wp), part = id >= ID_LABEL ? id - ID_LABEL : id - ID_COLOR;
        Hover(w, g.use && (HWND)wp != w && IsWindowEnabled(w) && part >= 0 && part < (int)_countof(kParts) ? part : -1);
        return FALSE;
    }
    if (msg == WM_TIMER && wp == ID_PREVIEW) {
        POINT p;
        if (GetCursorPos(&p) && GetAncestor(WindowFromPoint(p), GA_ROOT) != w) Hover(w, -1);
        g.blink = !g.blink;
        InvalidateRect(GetDlgItem(w, ID_PREVIEW), nullptr, FALSE);
        return TRUE;
    }
    if (msg == WM_DRAWITEM && wp == ID_PREVIEW) {
        DrawPreview(*(DRAWITEMSTRUCT*)lp);
        return TRUE;
    }
    if (msg == WM_DRAWITEM && wp >= ID_COLOR) {
        DrawColor(*(DRAWITEMSTRUCT*)lp);
        return TRUE;
    }
    if (msg != WM_COMMAND) return FALSE;
    int id = LOWORD(wp);
    if (id == ID_THEME && HIWORD(wp) == CBN_SELCHANGE) {
        char name[MAX_PATH] = "", file[MAX_PATH];
        LRESULT i = SendMessageA((HWND)lp, CB_GETCURSEL, 0, 0);
        if (SendMessageA((HWND)lp, CB_GETLBTEXTLEN, i, 0) < MAX_PATH) SendMessageA((HWND)lp, CB_GETLBTEXT, i, (LPARAM)name);
        Theme t;
        if (!strcmp(name, kNormal)) g.name.clear(), g.theme = NormalTheme();
        else if (ThemeFile(name, file) && ReadTheme(file, &t)) g.name = name, g.theme = t;
        else if (g.name != name) MessageBoxA(w, "This theme can't be read.", "Domino+", MB_ICONWARNING), FillThemes(w);
        g.changed = false;
        ShowChoice(w);
    } else if (id >= ID_COLOR && id < ID_COLOR + (int)_countof(kParts) && HIWORD(wp) == BN_CLICKED) {
        PickColor(w, id - ID_COLOR);
    } else if (id == ID_USE) {
        g.use = IsDlgButtonChecked(w, ID_USE) == BST_CHECKED;
        ShowChoice(w);
    } else if (id == ID_SAVE_AS) {
        SaveAs(w);
    } else if (id == IDOK) {
        if (Save(w)) EndDialog(w, IDOK);
    } else if (id == IDCANCEL) {
        if (g_running) UseTheme(g.before, g.normalBefore);
        EndDialog(w, IDCANCEL);
    }
    return TRUE;
}
}  // namespace themewindow

extern "C" __declspec(dllexport) void DominoThemesWindow(HWND owner, const char* ini) {
    using namespace themewindow;
    char name[100], file[MAX_PATH];
    GetPrivateProfileStringA("Look", "Theme", "", name, sizeof name, ini);
    g = {};
    g.ini = ini;
    g.hover = -1;
    g.before = g_theme;
    g.normalBefore = g_normal;
    g.use = GetPrivateProfileIntA("Look", "Themes", 1, ini) != 0;
    g.theme = NormalTheme();
    if (name[0] && ThemeFile(name, file) && ReadTheme(file, &g.theme)) g.name = name;
    Open(owner, L"Theme", 420, 209, Proc, 0);
}

// 0, or what a restart is needed for: 1 = to turn themes on, 2 = off.
extern "C" __declspec(dllexport) int DominoThemesRestart(const char* ini) {
    bool use = GetPrivateProfileIntA("Look", "Themes", 1, ini) != 0;
    return use == g_running ? 0 : use ? 1 : 2;
}
