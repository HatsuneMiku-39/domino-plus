// Domino+ size: "addons\Domino Size.dll", loaded by version.dll when Domino starts.
//
// Makes all of Domino larger, for example 150 %. Windows can only do that for the whole screen.
// Domino and its controls keep working in their normal size:
//   * They draw into a picture, which the window shows larger (picture.h).
//   * Positions and sizes are converted where Domino talks to Windows (places.h, messages.h, hooks.h).
// Windows' own windows, such as "Open", stay as they are. At 100 % this add-on does nothing.
#include "../common/domino.h"
#include <commctrl.h>
#include <algorithm>
#include "picture.h"
#include "places.h"
#include "lending.h"
#include "messages.h"
#include "hooks.h"

static bool g_on = false;

// For our other add-ons.
extern "C" __declspec(dllexport) void DominoSizeAdopt(HMODULE module) { if (g_on) Adopt(module); }
extern "C" __declspec(dllexport) bool DominoSizeWindowDC(HDC dc) { return g_on && LoanOf(dc); }

static int Setting() {
    char dir[MAX_PATH], ini[MAX_PATH], user[256] = "";
    DWORD n = GetModuleFileNameA(nullptr, dir, MAX_PATH);
    char* slash = n && n < MAX_PATH ? strrchr(dir, '\\') : nullptr;
    if (!slash) return 100;
    *slash = 0;
    n = sizeof user;
    if (!GetUserNameA(user, &n)) user[0] = 0;
    if (_snprintf_s(ini, _TRUNCATE, "%s\\IniFiles\\%s\\DominoLink.ini", dir, user) < 0) return 100;
    if (GetFileAttributesA(ini) == INVALID_FILE_ATTRIBUTES && _snprintf_s(ini, _TRUNCATE, "%s\\DominoLink.ini", dir) < 0) return 100;
    return GetPrivateProfileIntA("Look", "Size", 100, ini);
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
    int a = Adopt(GetModuleHandleA(nullptr)), b = Adopt(g_controls);
    Log("size: %d %%, %d functions of Domino, %d of its controls", percent, a, b);
    return TRUE;
}
