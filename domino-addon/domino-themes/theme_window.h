// The theme window: Preferences > Domino+ > Theme...
#pragma once
#include <commdlg.h>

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
static const char kNormal[] = "Normal", kDark[] = "Dark", kOwn[] = "My theme";   // Dark stays as it is: changes go to My theme
enum { ID_THEME = 100, ID_NOTE, ID_COLOR = 200 };

struct State {
    const char* ini;                                   // Domino Link's settings
    std::string name, nameBefore;                      // "": Normal
    Theme theme, before;
    bool changed;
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
    bool restart = g.name.empty() ? g_on : !g_on;
    SetDlgItemTextA(w, ID_NOTE, restart ? "Restart Domino to see it." : "");
    for (int i = 0; i < _countof(kParts); i++) {
        EnableWindow(GetDlgItem(w, ID_COLOR + i), !g.name.empty());
        InvalidateRect(GetDlgItem(w, ID_COLOR + i), nullptr, FALSE);
    }
    if (g_on && !g.name.empty()) UseTheme(g.theme);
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

static void PickColor(HWND w, int part) {
    static COLORREF own[16];
    Pixel& color = g.theme.*kParts[part].color;
    CHOOSECOLORA c = {sizeof c};
    c.hwndOwner = w;
    c.rgbResult = ToColor(color);
    c.lpCustColors = own;
    c.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (!ChooseColorA(&c)) return;
    color = ToColor(c.rgbResult);
    g.theme.dark = Brightness(g.theme.background) < Brightness(g.theme.text);
    Greys(g.theme, g.theme.background);
    g.changed = true;
    if (g.name == kDark) {
        g.name = kOwn;
        FillThemes(w);
    }
    ShowChoice(w);
}

static bool Save(HWND w) {
    if (g.changed && !g.name.empty()) {
        char file[MAX_PATH], dir[MAX_PATH], value[8];
        if (!ThemeFile(g.name.c_str(), file)) return false;
        strcpy_s(dir, file);
        *strrchr(dir, '\\') = 0;
        CreateDirectoryA(dir, nullptr);
        for (auto& p : kParts) {
            sprintf_s(value, "%06lX", g.theme.*p.color & 0xFFFFFF);
            if (WritePrivateProfileStringA("Theme", p.key, value, file)) continue;
            MessageBoxA(w, "The theme can't be saved in Domino's folder.", "Domino+", MB_ICONWARNING);
            return false;
        }
    }
    WritePrivateProfileStringA("Look", "Theme", g.name.empty() ? nullptr : g.name.c_str(), g.ini);
    return true;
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

static INT_PTR CALLBACK Proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) {
        g_font = (HFONT)SendMessageA(GetWindow(w, GW_OWNER), WM_GETFONT, 0, 0);   // Domino's
        Add(w, "STATIC", "&Theme:", SS_CENTERIMAGE, 8, 8, 30, 12, -1);
        Add(w, "COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 40, 8, 90, 120, ID_THEME);
        Add(w, "STATIC", "", SS_CENTERIMAGE, 138, 8, 104, 12, ID_NOTE);
        const int rows = (_countof(kParts) + 1) / 2;
        for (int i = 0; i < _countof(kParts); i++) {
            int x = 8 + 122 * (i / rows), y = 30 + 15 * (i % rows);
            Add(w, "BUTTON", kParts[i].label, BS_OWNERDRAW | WS_TABSTOP, x, y, 22, 11, ID_COLOR + i);
            Add(w, "STATIC", kParts[i].label, SS_CENTERIMAGE, x + 27, y, 92, 11, -1);
        }
        Add(w, "BUTTON", "OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 138, 172, 50, 14, IDOK);
        Add(w, "BUTTON", "Cancel", BS_PUSHBUTTON | WS_TABSTOP, 192, 172, 50, 14, IDCANCEL);
        FillThemes(w);
        ShowChoice(w);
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
        if (!strcmp(name, kNormal)) g.name.clear();
        else if (ThemeFile(name, file) && ReadTheme(file, &t)) g.name = name, g.theme = t;
        else if (g.name != name) MessageBoxA(w, "This theme can't be read.", "Domino+", MB_ICONWARNING), FillThemes(w);
        g.changed = false;
        ShowChoice(w);
    } else if (id >= ID_COLOR && id < ID_COLOR + (int)_countof(kParts) && HIWORD(wp) == BN_CLICKED) {
        PickColor(w, id - ID_COLOR);
    } else if (id == IDOK) {
        if (Save(w)) EndDialog(w, IDOK);
    } else if (id == IDCANCEL) {
        if (g_on) UseTheme(g.before);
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
    g.before = g_theme;
    if (name[0] && ThemeFile(name, file) && ReadTheme(file, &g.theme)) g.name = name;
    struct { DLGTEMPLATE d; WORD menu, cls; wchar_t title[6]; WORD size; wchar_t font[13]; } box = {
        {WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT, 0, 0, 0, 0, 250, 194}, 0, 0, L"Theme", 8, L"MS Shell Dlg"};
    DialogBoxIndirectParamA(GetModuleHandleA(nullptr), &box.d, owner, Proc, 0);
}
