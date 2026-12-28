// Domino+ size: "addons\Domino Size.dll", loaded by version.dll when Domino starts.
//
// Makes all of Domino larger, for example 150 %. Windows can only do that for the whole screen.
// Domino and its controls keep working in their normal size:
//   * They draw into a picture, which the window shows larger (picture.h), with letters in a larger font (letters.h, texts.h).
//   * Positions and sizes are converted where Domino talks to Windows (places.h, messages.h, hooks.h).
// Windows' own windows, such as "Open", stay as they are. At 100 % this add-on does nothing.
#include "../common/domino.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <shlwapi.h>
#include <algorithm>
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "shlwapi.lib")
#include "picture.h"
#include "places.h"
#include "lending.h"
#include "letters.h"
#include "texts.h"
#include "bars.h"
#include "messages.h"
#include "hooks.h"

static bool g_on = false;

// For our other add-ons.
extern "C" __declspec(dllexport) void DominoSizeAdopt(HMODULE module) { if (g_on) Adopt(module); }
extern "C" __declspec(dllexport) bool DominoSizeOn() { return g_on; }
extern "C" __declspec(dllexport) bool DominoSizeWindowDC(HDC dc) { return g_on && LoanOf(dc); }

static bool Folder(char (&dir)[MAX_PATH], char (&user)[MAX_PATH]) {   // Domino's, and the one with the settings
    char name[256] = "";
    DWORD n = GetModuleFileNameA(nullptr, dir, MAX_PATH), m = sizeof name;
    char* slash = n && n < MAX_PATH ? strrchr(dir, '\\') : nullptr;
    if (!slash) return false;
    *slash = 0;
    if (!GetUserNameA(name, &m)) name[0] = 0;
    return _snprintf_s(user, _TRUNCATE, "%s\\IniFiles\\%s", dir, name) > 0;
}

static int Setting() {
    char dir[MAX_PATH], user[MAX_PATH], ini[MAX_PATH];
    if (!Folder(dir, user)) return 100;
    if (_snprintf_s(ini, _TRUNCATE, "%s\\DominoLink.ini", user) < 0) return 100;
    if (GetFileAttributesA(ini) == INVALID_FILE_ATTRIBUTES && _snprintf_s(ini, _TRUNCATE, "%s\\DominoLink.ini", dir) < 0) return 100;
    return GetPrivateProfileIntA("Look", "Size", 100, ini);
}

// Domino keeps its windows and toolbars for each size of the screen, and the screen now looks smaller to it.
// The first time it gets a copy of what it has for the real one.
static void CopyLayout() {
    char dir[MAX_PATH], user[MAX_PATH], from[MAX_PATH], to[MAX_PATH];
    if (!Folder(dir, user)) return;
    int real[] = {GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)}, normal[] = {Normal(real[0]), Normal(real[1])};
    for (auto name : {"%s\\Window%dx%d.ini", "%s\\WindowBar%dx%d.dat"}) {
        if (_snprintf_s(from, _TRUNCATE, name, user, real[0], real[1]) < 0 || _snprintf_s(to, _TRUNCATE, name, user, normal[0], normal[1]) < 0) return;
        if (!CopyFileA(from, to, TRUE) || !strstr(name, ".dat")) continue;
        // The toolbars: version, screen, bars. For another screen Domino would move them.
        HANDLE f = CreateFileA(to, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) continue;
        int head[3];
        DWORD n;
        if (ReadFile(f, head, sizeof head, &n, nullptr) && n == sizeof head && !memcmp(head + 1, real, sizeof real)) {
            SetFilePointer(f, 4, nullptr, FILE_BEGIN);
            WriteFile(f, normal, sizeof normal, &n, nullptr);
        }
        CloseHandle(f);
    }
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(instance);
    int percent = Setting();
    if (percent <= 100 || percent > 300) return TRUE;
    g_percent = percent;
    InitializeCriticalSection(&g_lock);
    void** slot = ImportSlot("COMCTL32.dll", "ImageList_Draw");   // there are two versions, this finds Domino's
    if (!slot || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)*slot, &g_controls)) return TRUE;
    auto nt = (IMAGE_NT_HEADERS*)((BYTE*)g_controls + ((IMAGE_DOS_HEADER*)g_controls)->e_lfanew);
    g_controlsEnd = (BYTE*)g_controls + nt->OptionalHeader.SizeOfImage;
    g_hook = SetWindowsHookExA(WH_CBT, WindowMade, nullptr, GetCurrentThreadId());
    if (!g_hook) return TRUE;
    g_on = true;
    CopyLayout();
    int a = Adopt(GetModuleHandleA(nullptr)), b = Adopt(g_controls);
    Log("size: %d %%, %d functions of Domino, %d of its controls", percent, a, b);
    return TRUE;
}
