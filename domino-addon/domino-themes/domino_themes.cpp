// Domino+ themes: "addons\Domino Themes.dll", loaded by version.dll when Domino starts.
//
// Domino draws everything in its normal colours. This add-on shows it in the colours of the chosen theme:
//   * Domino's own windows: what they paint goes into a picture first, which is recoloured and then shown.
//   * Windows' buttons, lists, toolbars and tabs in Domino: the same, or their own colour settings.
//   * Menus: their own colours, or left as they are. Title bars: Windows' dark mode.
// A theme is a small file in the "themes" folder next to Domino.exe. With "Normal" all of this
// is ready but passes everything on unchanged, so that a theme can be chosen without starting Domino again.
// With "Use themes" off it does nothing at all.
#include "../common/domino.h"
#include <dwmapi.h>
#include <uxtheme.h>
#include <commctrl.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <unordered_map>
#include "buffer.h"
#include "views.h"
#include "icons.h"
#include "painting.h"
#include "controls.h"
#include "menus.h"

static void UseTheme(const Theme& theme, bool normal) {
    bool swap = normal != g_normal;
    g_normal = normal;
    g_theme = theme;
    Greys(g_theme, theme.background);
    g_controls = g_tabs = g_titles = theme;
    Greys(g_controls, theme.field);
    Greys(g_tabs, Mix(theme.panel, theme.background, 1, 2));
    for (int y = 0; y < 256; y++)
        g_titles.grey[y] = y > (int)kPanelGrey ? Mix(theme.panel, theme.text, y - kPanelGrey, 255 - kPanelGrey)
                                               : Mix(theme.background, theme.panel, max(0, y - 0x80), kPanelGrey - 0x80);
    g_menus = g_menuLit = theme;
    g_menus.text = g_menuLit.text = theme.menuText;
    g_menus.panel = theme.menu;
    g_menuLit.panel = theme.selection;
    Greys(g_menus, theme.menu);
    Greys(g_menuLit, theme.selection);
    g_themeNumber++;
    MenuMode();
    if (normal || !theme.colorMenus)
        for (HMENU m : std::set<HMENU>(g_backs)) MenuBack(m, false);
    std::vector<HWND> all;
    for (auto& w : g_windows) all.push_back(w.first);
    for (HWND w : all) {
        auto it = g_windows.find(w);
        if (it == g_windows.end()) continue;
        if (swap) SwapIcons(it->second, w);
        Dress(it->second, w);
    }
    if (normal) {                                      // no control has them any more
        for (auto& i : g_icons) if (i.second) DestroyIcon(i.second);
        g_icons.clear();
    }
    for (HWND w : all)
        if (IsWindow(w) && !(GetWindowLongPtrA(w, GWL_STYLE) & WS_CHILD)) {
            if (GetMenu(w) && (GetWindowLongPtrA(w, GWL_STYLE) & WS_CAPTION) != WS_CAPTION) DrawMenuBar(w);   // in a plugin: BarInPlugin
            RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
        }
}

static bool g_running = false;                         // "Use themes" was on when Domino started

#include "theme_window.h"

// "Domino Size.dll" draws larger menus.
extern "C" __declspec(dllexport) bool DominoThemesMenus(MenuColors* c) { return ThemeColors(c); }

// "Domino Link.dll" draws the title of its page in the Preferences.
extern "C" __declspec(dllexport) bool DominoThemesPanel(COLORREF* c) {
    if (g_normal) return false;
    *c = ToColor(g_theme.panel);
    return true;
}

static bool SettingsFile(char (&ini)[MAX_PATH]) {
    char dir[MAX_PATH], user[256] = "";
    if (!DominoFolder(dir)) return false;
    DWORD n = sizeof user;
    if (!GetUserNameA(user, &n)) user[0] = 0;
    if (_snprintf_s(ini, _TRUNCATE, "%s\\IniFiles\\%s\\DominoLink.ini", dir, user) < 0) return false;
    return GetFileAttributesA(ini) != INVALID_FILE_ATTRIBUTES || _snprintf_s(ini, _TRUNCATE, "%s\\DominoLink.ini", dir) > 0;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(instance);
    UseDominoSize(instance);                           // for the theme window
    char ini[MAX_PATH], name[100] = "", file[MAX_PATH];
    if (SettingsFile(ini)) {
        if (!GetPrivateProfileIntA("Look", "Themes", 1, ini)) return TRUE;
        GetPrivateProfileStringA("Look", "Theme", "", name, sizeof name, ini);
    }
    g_running = true;
    Theme theme = NormalTheme();
    bool chosen = name[0] && ThemeFile(name, file);
    if (chosen && !ReadTheme(file, &theme)) {
        Log("the theme %s can't be read", file);
        chosen = false;
    }
    UseTheme(theme, !chosen);
    HookPainting();
    HookWindows();
    return TRUE;
}
