// Domino+ themes: "addons\Domino Themes.dll", loaded by version.dll when Domino starts.
//
// Domino draws everything in its normal colours. This add-on shows it in the colours of the chosen theme:
//   * Domino's own windows: what they paint goes into a picture first, which is recoloured and then shown.
//   * Windows' buttons, lists, toolbars and tabs in Domino: the same, or their own colour settings.
//   * Menus and title bars: Windows' dark mode.
// A theme is a small file in the "themes" folder next to Domino.exe. No theme chosen: this add-on does nothing.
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

static bool g_on = false;                              // Domino was started with a theme

static void UseTheme(const Theme& theme) {
    g_theme = theme;
    g_controls = g_tabs = g_titles = theme;
    Greys(g_controls, theme.field);
    Greys(g_tabs, Mix(theme.panel, theme.background, 1, 2));
    for (int y = 0; y < 256; y++)
        g_titles.grey[y] = y > (int)kPanelGrey ? Mix(theme.panel, theme.text, y - kPanelGrey, 255 - kPanelGrey)
                                               : Mix(theme.background, theme.panel, max(0, y - 0x80), kPanelGrey - 0x80);
    g_themeNumber++;
    for (auto& w : g_windows) {
        if (w.second.kind == kTree) TreeColors(w.first);
        if (!(GetWindowLongPtrA(w.first, GWL_STYLE) & WS_CHILD))
            RedrawWindow(w.first, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
}

#include "theme_window.h"

// "Domino Size.dll" draws larger menus.
extern "C" __declspec(dllexport) bool DominoThemesMenu(COLORREF* c) {   // background, text, chosen, greyed out, line, bar
    if (!g_on) return false;
    bool dark = g_theme.dark;
    c[0] = dark ? RGB(43, 43, 43) : ToColor(g_theme.panel);
    c[1] = dark ? RGB(255, 255, 255) : ToColor(g_theme.text);
    c[2] = dark ? RGB(65, 65, 65) : ToColor(g_theme.selection);
    c[3] = dark ? RGB(109, 109, 109) : Mapped(COLOR_GRAYTEXT);
    c[4] = dark ? RGB(128, 128, 128) : ToColor(g_theme.panelLine);
    c[5] = ToColor(g_theme.panel);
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
    char ini[MAX_PATH], name[100], file[MAX_PATH];
    if (!SettingsFile(ini)) return TRUE;
    GetPrivateProfileStringA("Look", "Theme", "", name, sizeof name, ini);
    if (!name[0] || !ThemeFile(name, file)) return TRUE;
    Theme theme;
    if (!ReadTheme(file, &theme)) {
        Log("the theme %s can't be read", file);
        return TRUE;
    }
    UseDominoSize(instance);
    UseTheme(theme);
    g_on = true;
    HookPainting();
    HookWindows();
    return TRUE;
}
