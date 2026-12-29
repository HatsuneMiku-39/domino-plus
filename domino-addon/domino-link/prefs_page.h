// The page "Domino+" at the end of the list in Domino's Preferences. Part of addon.cpp.
//
// The Preferences are a dialog with a list of pages (a tree, 1007), a title bar and the place for the page (the
// hidden static 1009). Domino makes a page when it is chosen first and shows it in that place. The add-on puts one
// more entry into the list. Domino never hears about it: when it is chosen, the add-on hides Domino's page and
// title and shows its own; when another one is chosen, it puts them back first and lets Domino go on.
#pragma once

enum { ID_AMOUNT = 0x7D42, ID_SPIN, ID_UNIT, ID_TEMPO, ID_PLUGIN = 0x7D47, ID_OFFSET = 0x7D49, ID_OFFSET_SPIN, ID_LOOP_GET, ID_LOOP_SETUP, ID_LOOP_CHECK, ID_LOOP_UNDO, ID_LOOP_TITLE, ID_KEYBOARD, ID_THEME, ID_SIZE, ID_VERSION, ID_FL_PATH, ID_FL_PICK, ID_FL_SETUP, ID_FL_FILES };
enum { ID_PAGES = 1007, ID_PAGE_PLACE = 1009 };
static const UINT kShowOurPage = WM_APP + 0x3D2;
static const char* const kRootProc = "DominoLinkPrefsProc";
static HWND g_prefRoot = nullptr;   // the open Preferences window
static HWND g_page = nullptr, g_pageTitle = nullptr;
static HTREEITEM g_pageItem = nullptr;
static std::vector<HWND> g_hidden;  // Domino's page and title while ours is shown
static bool g_ourPageNext = false;  // open the Preferences on our page: asked for in the menu, or shown last time

// In controller.h: "None" and the connected keyboards, and which of them Domino has. Empty: not with this Domino.
static std::vector<std::string> KeyboardChoices(int* now);
static void UseKeyboard(const std::string& name);
static std::vector<std::string> g_keyboards;
static int g_keyboard = 0, g_newKeyboard = 0;
static bool g_moveKeyboard = false;   // OK was pressed: once the Preferences are closed

// "Domino Themes.dll" has its own window. It is an add-on that may be missing.
typedef void (*ThemesWindowFn)(HWND owner, const char* ini);
static ThemesWindowFn ThemesWindow() {
    HMODULE m = GetModuleHandleA("Domino Themes.dll");
    return m ? (ThemesWindowFn)GetProcAddress(m, "DominoThemesWindow") : nullptr;
}

static int ThemesRestart() {                            // 0, or what Domino has to start again for: 1 = themes on, 2 = off
    HMODULE m = GetModuleHandleA("Domino Themes.dll");
    auto restart = m ? (int (*)(const char*))GetProcAddress(m, "DominoThemesRestart") : nullptr;
    return restart ? restart(g_ini) : 0;
}

static bool ThemePanel(COLORREF* c) {                  // the background's colour, when Domino has a theme
    HMODULE m = GetModuleHandleA("Domino Themes.dll");
    auto panel = m ? (bool (*)(COLORREF*))GetProcAddress(m, "DominoThemesPanel") : nullptr;
    return panel && panel(c);
}

// "Domino Size.dll" makes Domino larger. It reads its setting when Domino starts.
static const int kSizes[] = {100, 125, 150, 175, 200};
static bool HasSize() { return GetModuleHandleA("Domino Size.dll") != nullptr; }

static void ShowVersion() {
    SetDlgItemTextA(g_page, ID_VERSION, g_pending.size != g_startSize || ThemesRestart() ? "Restart Domino to see it." : "Domino+ " DOMINO_PLUS_VERSION);
}

namespace startfl {                                    // start_fl.h
static std::wstring Program();
static void SetProgram(const std::wstring& exe);
static const wchar_t* FilesText();
static void SetupFromPage(HWND owner, const std::wstring& exe);
}
namespace loopstatus {                                 // loop_status.h
static void AddLine(int y);
static void RefreshLine(HWND page);
static bool DrawLineDot(DRAWITEMSTRUCT* d);
}
static void RefreshPage() {                            // what can change while the page is open
    wchar_t now[100] = L"";
    const wchar_t* files = startfl::FilesText();
    GetDlgItemTextW(g_page, ID_FL_FILES, now, _countof(now));
    if (wcscmp(now, files)) SetDlgItemTextW(g_page, ID_FL_FILES, files);
    loopstatus::RefreshLine(g_page);
}
static void AskForRestart();                           // restart.h
static INT_PTR CALLBACK PageProc(HWND page, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITDIALOG) return FALSE;
    if (msg == WM_TIMER) return RefreshPage(), TRUE;
    if (msg == WM_DRAWITEM && loopstatus::DrawLineDot((DRAWITEMSTRUCT*)lp)) return TRUE;
    if (msg == WM_DRAWITEM) {       // the title: fades like Domino's (a quarter circle in 256 steps), but from pink
        auto d = (DRAWITEMSTRUCT*)lp;
        int w = d->rcItem.right, h = d->rcItem.bottom;
        COLORREF from = RGB(214, 0, 110), to = GetSysColor(COLOR_BTNFACE);
        bool themed = ThemePanel(&to);
        std::vector<DWORD> dots((size_t)w * h);
        for (int x = 0; x < w; x++) {
            int left = 255 - min(255, x * 255 / max(1, w - 1)), part = (int)sqrt((double)(255 * 255 - left * left));
            auto mix = [&](int a, int b) { return (DWORD)((a * (255 - part) + b * part) / 255); };
            DWORD c = mix(GetRValue(from), GetRValue(to)) << 16 | mix(GetGValue(from), GetGValue(to)) << 8 | mix(GetBValue(from), GetBValue(to));
            for (int y = 0; y < h; y++) dots[(size_t)y * w + x] = c | (themed ? 0xFE000000 : 0);   // kDone: not recoloured
        }
        BITMAPINFO bi = {};
        bi.bmiHeader = {sizeof bi.bmiHeader, w, -h, 1, 32};
        SetDIBitsToDevice(d->hDC, 0, 0, w, h, 0, 0, 0, h, dots.data(), &bi, DIB_RGB_COLORS);
        RECT r = d->rcItem;
        r.left += 8;
        SetBkMode(d->hDC, TRANSPARENT);
        SetTextColor(d->hDC, RGB(255, 255, 255));
        DrawTextA(d->hDC, "Domino+", -1, &r, DT_SINGLELINE | DT_VCENTER);
        return TRUE;
    }
    if (msg != WM_COMMAND) return FALSE;
    int id = LOWORD(wp), code = HIWORD(wp);
    if ((id == ID_AMOUNT || id == ID_OFFSET) && code == EN_CHANGE) {
        char t[16];
        GetWindowTextA((HWND)lp, t, sizeof t);
        int v = atoi(t), most = id == ID_AMOUNT ? 64 : kMaxOffset;
        (id == ID_AMOUNT ? g_pending.amount : g_pending.offset) = v < 0 ? 0 : v > most ? most : v;
    } else if (id == ID_UNIT && code == CBN_SELCHANGE) {
        g_pending.unit = SendMessageA((HWND)lp, CB_GETCURSEL, 0, 0) == 0 ? 0 : 1;
    } else if (id == ID_KEYBOARD && code == CBN_SELCHANGE) {
        g_newKeyboard = (int)SendMessageA((HWND)lp, CB_GETCURSEL, 0, 0);
    } else if (id == ID_TEMPO && code == BN_CLICKED) {
        g_pending.sendTempo = SendMessageA((HWND)lp, BM_GETCHECK, 0, 0) == BST_CHECKED;
    } else if (id == ID_PLUGIN && code == BN_CLICKED) {
        g_pending.plugin = SendMessageA((HWND)lp, BM_GETCHECK, 0, 0) == BST_CHECKED;
    } else if (id >= ID_LOOP_GET && id <= ID_LOOP_UNDO && code == BN_CLICKED) {   // these work right away, not with OK
        (id == ID_LOOP_GET ? loop::Download : id == ID_LOOP_SETUP ? loop::SetUp : id == ID_LOOP_CHECK ? loop::Check : loop::Undo)(g_prefRoot, GetDlgItem(page, ID_LOOP_TITLE));
    } else if (id == ID_FL_PATH && code == EN_CHANGE) {
        wchar_t t[MAX_PATH] = L"";
        GetWindowTextW((HWND)lp, t, MAX_PATH);
        g_pending.fl = t;
    } else if (id == ID_FL_PICK && code == BN_CLICKED) {
        std::wstring exe = g_pending.fl;
        if (Pick(g_prefRoot, &exe, L"FL64.exe")) SetDlgItemTextW(page, ID_FL_PATH, exe.c_str());
    } else if (id == ID_FL_SETUP && code == BN_CLICKED) {   // right away, not with OK
        startfl::SetupFromPage(g_prefRoot, g_pending.fl);
    } else if (id == ID_SIZE && code == CBN_SELCHANGE) {
        int i = (int)SendMessageA((HWND)lp, CB_GETCURSEL, 0, 0);
        if (i >= 0) g_pending.size = (int)SendMessageA((HWND)lp, CB_GETITEMDATA, i, 0);
        ShowVersion();
    } else if (id == ID_THEME && code == BN_CLICKED) {
        int before = ThemesRestart();
        ThemesWindow()(g_prefRoot, g_ini);
        ShowVersion();
        if (ThemesRestart() && !before) AskForRestart();   // once the Preferences are closed
    }
    return FALSE;
}

static HWND AddControl(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id = -1, DWORD ex = 0) {
    RECT r = {x, y, x + w, y + h};
    MapDialogRect(g_prefRoot, &r);
    HWND c = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, r.left, r.top, r.right - r.left, r.bottom - r.top,
                             g_page, (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(c, WM_SETFONT, SendMessageW(g_prefRoot, WM_GETFONT, 0, 0), FALSE);
    return c;
}

static void AddNumber(int id, int spinId, int x, int y, int value, int most, int step) {
    HWND edit = AddControl(L"EDIT", L"", ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP, x, y, 32, 13, id, WS_EX_CLIENTEDGE);
    HWND spin = AddControl(UPDOWN_CLASSW, L"", UDS_SETBUDDYINT | UDS_ALIGNRIGHT | UDS_ARROWKEYS | UDS_NOTHOUSANDS, x + 32, y, 10, 13, spinId);
    UDACCEL steps[] = {{0, (UINT)step}, {2, (UINT)step * 4}};
    SendMessageW(spin, UDM_SETBUDDY, (WPARAM)edit, 0);
    SendMessageW(spin, UDM_SETRANGE32, 0, most);
    if (step > 1) SendMessageW(spin, UDM_SETACCEL, 2, (LPARAM)steps);
    SendMessageW(spin, UDM_SETPOS32, 0, value);
}

static void FillPage() {
    const DWORD label = SS_CENTERIMAGE, list = CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP;
    AddControl(L"BUTTON", L"Playing", BS_GROUPBOX, 0, 0, 257, 27);
    AddControl(L"STATIC", L"&Pre-roll:", label, 8, 11, 66, 12);
    AddNumber(ID_AMOUNT, ID_SPIN, 76, 10, g_pending.amount, 64, 1);
    HWND unit = AddControl(L"COMBOBOX", L"", list, 122, 10, 62, 60, ID_UNIT);
    AddControl(L"BUTTON", L"FL Studio", BS_GROUPBOX, 0, 30, 257, 57);
    HWND tempo = AddControl(L"BUTTON", L"&Send tempo", BS_AUTOCHECKBOX | WS_TABSTOP, 8, 42, 66, 10, ID_TEMPO);
    AddControl(L"STATIC", L"Recording o&ffset:", label, 118, 41, 62, 12);
    AddNumber(ID_OFFSET, ID_OFFSET_SPIN, 182, 40, g_pending.offset, kMaxOffset, 5);
    AddControl(L"STATIC", L"ms", label, 228, 41, 20, 12);
    AddControl(L"STATIC", L"Pro&gram:", label, 8, 56, 34, 12);
    AddControl(L"EDIT", g_pending.fl.c_str(), ES_AUTOHSCROLL | WS_TABSTOP, 44, 55, 178, 13, ID_FL_PATH, WS_EX_CLIENTEDGE);
    AddControl(L"BUTTON", L"...", BS_PUSHBUTTON | WS_TABSTOP, 225, 55, 24, 13, ID_FL_PICK);
    AddControl(L"STATIC", L"", label, 8, 71, 176, 12, ID_FL_FILES);
    AddControl(L"BUTTON", L"&Run setup", BS_PUSHBUTTON | WS_TABSTOP, 191, 70, 58, 14, ID_FL_SETUP);
    AddControl(L"BUTTON", L"MIDI keyboard", BS_GROUPBOX, 0, 90, 257, 27);
    HWND keys = AddControl(L"COMBOBOX", L"", list, 8, 100, 176, 100, ID_KEYBOARD);
    AddControl(L"BUTTON", L"Domino Window plugin", BS_GROUPBOX, 0, 120, 257, 23);
    HWND plugin = AddControl(L"BUTTON", L"&Opens this Domino", BS_AUTOCHECKBOX | WS_TABSTOP, 8, 130, 244, 10, ID_PLUGIN);
    SetWindowTextA(AddControl(L"BUTTON", L"", BS_GROUPBOX, 0, 146, 257, 27, ID_LOOP_TITLE), loop::kTitle);
    const wchar_t* loopButtons[] = {L"Down&load", L"Set &up", L"Chec&k", L"U&ndo setup"};
    for (int i = 0; i < 4; i++) AddControl(L"BUTTON", loopButtons[i], BS_PUSHBUTTON | WS_TABSTOP, 8 + 61 * i, 155, 58, 14, ID_LOOP_GET + i);
    loopstatus::AddLine(175);
    AddControl(L"STATIC", L"", 0, 2, 188, 96, 10, ID_VERSION);
    ShowVersion();
    if (HasSize()) {
        AddControl(L"STATIC", L"Si&ze:", SS_CENTERIMAGE, 102, 187, 20, 12);
        HWND size = AddControl(L"COMBOBOX", L"", list, 124, 186, 58, 90, ID_SIZE);
        for (int s : kSizes) {
            char t[16];
            sprintf_s(t, "%d %%", s);
            int i = (int)SendMessageA(size, CB_ADDSTRING, 0, (LPARAM)t);
            SendMessageA(size, CB_SETITEMDATA, i, s);
            if (s <= g_pending.size) SendMessageA(size, CB_SETCURSEL, i, 0);
        }
    }
    if (ThemesWindow()) AddControl(L"BUTTON", L"&Theme...", BS_PUSHBUTTON | WS_TABSTOP, 191, 186, 58, 14, ID_THEME);
    RefreshPage();
    SetTimer(g_page, 1, 1000, nullptr);
    g_keyboards = KeyboardChoices(&g_keyboard);
    g_newKeyboard = g_keyboard;
    g_moveKeyboard = false;
    for (auto& k : g_keyboards) SendMessageA(keys, CB_ADDSTRING, 0, (LPARAM)k.c_str());
    SendMessageW(keys, CB_SETCURSEL, g_keyboard, 0);
    if (g_keyboards.empty()) EnableWindow(keys, FALSE);
    SendMessageW(unit, CB_ADDSTRING, 0, (LPARAM)L"16th notes");
    SendMessageW(unit, CB_ADDSTRING, 0, (LPARAM)L"beats");
    SendMessageW(unit, CB_SETCURSEL, g_pending.unit, 0);
    SendMessageW(tempo, BM_SETCHECK, g_pending.sendTempo ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(plugin, BM_SETCHECK, g_pending.plugin ? BST_CHECKED : BST_UNCHECKED, 0);
    if (!g_dom.ok)
        for (int id : {ID_AMOUNT, ID_SPIN, ID_UNIT}) EnableWindow(GetDlgItem(g_page, id), FALSE);
}

// Also right while the whole Preferences window is still or already hidden
static bool Shown(HWND w) { return (GetWindowLongPtrA(w, GWL_STYLE) & WS_VISIBLE) != 0; }
static bool OurPageShown() { return g_page && Shown(g_pageTitle); }

static void ShowOurPage() {
    if (OurPageShown()) return;
    RECT place, r, both;
    GetWindowRect(GetDlgItem(g_prefRoot, ID_PAGE_PLACE), &place);
    GetWindowRect(g_pageTitle, &r);
    g_hidden.clear();
    for (HWND c = GetWindow(g_prefRoot, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {   // what is in both places
        RECT at;
        GetWindowRect(c, &at);
        if (c != g_page && c != g_pageTitle && Shown(c) && (IntersectRect(&both, &at, &r) || IntersectRect(&both, &at, &place)))
            g_hidden.push_back(c);
    }
    for (HWND c : g_hidden) ShowWindow(c, SW_HIDE);
    ShowWindow(g_pageTitle, SW_SHOW);
    ShowWindow(g_page, SW_SHOW);
}

static void HideOurPage() {
    if (!OurPageShown()) return;
    ShowWindow(g_page, SW_HIDE);
    ShowWindow(g_pageTitle, SW_HIDE);
    for (HWND c : g_hidden) ShowWindow(c, SW_SHOW);
    g_hidden.clear();
}

static LRESULT CALLBACK PrefsProc(HWND root, UINT msg, WPARAM wp, LPARAM lp) {
    WNDPROC orig = (WNDPROC)GetPropA(root, kRootProc);
    if (msg == WM_NOTIFY && ((NMHDR*)lp)->idFrom == ID_PAGES) {
        auto n = (NMTREEVIEWA*)lp;
        bool changing = n->hdr.code == TVN_SELCHANGINGA || n->hdr.code == TVN_SELCHANGINGW;
        bool changed = n->hdr.code == TVN_SELCHANGEDA || n->hdr.code == TVN_SELCHANGEDW;
        if ((changing || changed) && n->itemNew.hItem == g_pageItem) {
            if (changed) ShowOurPage();
            return 0;
        }
        if (changed) HideOurPage();
    } else if (msg == WM_DRAWITEM && ((DRAWITEMSTRUCT*)lp)->hwndItem == g_pageTitle) {
        return PageProc(g_page, msg, wp, lp);
    } else if (msg == kShowOurPage) {
        SendMessageA(GetDlgItem(root, ID_PAGES), TVM_SELECTITEM, TVGN_CARET, (LPARAM)g_pageItem);
        return 0;
    } else if (msg == WM_DESTROY) {
        g_ourPageNext = OurPageShown();
        if (g_moveKeyboard && g_newKeyboard != g_keyboard && g_newKeyboard >= 0 && g_newKeyboard < (int)g_keyboards.size())
            UseKeyboard(g_newKeyboard ? g_keyboards[g_newKeyboard] : "");
        g_moveKeyboard = false;
    } else if (msg == WM_NCDESTROY) {
        SetWindowLongPtrA(root, GWLP_WNDPROC, (LONG_PTR)orig);
        RemovePropA(root, kRootProc);
        g_page = g_pageTitle = nullptr;
        g_hidden.clear();
        if (g_prefRoot == root) g_prefRoot = nullptr;
    }
    return CallWindowProcA(orig, root, msg, wp, lp);
}

// Domino draws its title bar where the hidden static 1008 is
static bool TitlePlace(HWND root, RECT* r) {
    HWND hidden = GetDlgItem(root, 1008);
    if (!hidden) return false;
    GetWindowRect(hidden, r);
    MapWindowPoints(nullptr, root, (POINT*)r, 2);
    return true;
}

static void AddOurPage(HWND root) {   // the Preferences are ready to be shown
    HWND pages = GetDlgItem(root, ID_PAGES), place = GetDlgItem(root, ID_PAGE_PLACE);
    RECT r, t;
    if (!SendMessageA(pages, TVM_GETCOUNT, 0, 0) || !TitlePlace(root, &t)) return;
    g_prefRoot = root;
    g_pending = g_set;
    g_pending.plugin = IsPluginDomino();
    g_pending.fl = startfl::Program();
    struct { DLGTEMPLATE d; WORD menu, cls, title; } empty = {};
    empty.d.style = WS_CHILD | WS_CLIPSIBLINGS | DS_CONTROL;
    empty.d.dwExtendedStyle = WS_EX_CONTROLPARENT;
    g_page = CreateDialogIndirectParamA(GetModuleHandleA(nullptr), &empty.d, root, PageProc, 0);
    if (!g_page) return;
    GetWindowRect(place, &r);
    MapWindowPoints(nullptr, root, (POINT*)&r, 2);
    SetWindowPos(g_page, pages, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE);   // after the list, for Tab
    g_pageTitle = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_OWNERDRAW, t.left, t.top, t.right - t.left, t.bottom - t.top, root,
                                  nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(g_pageTitle, WM_SETFONT, SendMessageW(root, WM_GETFONT, 0, 0), FALSE);
    FillPage();
    TVINSERTSTRUCTA in = {};
    in.hParent = TVI_ROOT;
    in.hInsertAfter = TVI_LAST;
    in.item.mask = TVIF_TEXT;
    in.item.pszText = (char*)"Domino+";
    SetPropA(root, kRootProc, (HANDLE)GetWindowLongPtrA(root, GWLP_WNDPROC));
    SetWindowLongPtrA(root, GWLP_WNDPROC, (LONG_PTR)PrefsProc);
    g_pageItem = (HTREEITEM)SendMessageA(pages, TVM_INSERTITEMA, 0, (LPARAM)&in);
    if (g_ourPageNext) PostMessageA(root, kShowOurPage, 0, 0);
    g_ourPageNext = false;
}
