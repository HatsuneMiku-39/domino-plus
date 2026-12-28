// Domino+ loader: the "version.dll" next to Domino.exe.
//
// Domino.exe stays as it is. It uses the system's version.dll, and Windows takes the one next to the program first,
// so this one is loaded. It passes those functions on unchanged (proxy_stubs.asm) and loads our add-ons:
//   * "addons\Domino Size.dll", "addons\Domino Themes.dll" and "addons\Domino Link.dll" when Domino starts.
//   * "addons\Domino Live.dll" only when Domino Live is connected (Domino+ > FL Studio > Connect Domino Live): "Domino Link.dll" then
//     sets the event Local\DominoLiveConnect-<pid>. Else it is never loaded.
// Each add-on can be deleted. Without version.dll, Domino is the plain one.
#include "../common/domino.h"
#include "../../live-sync/src/live_share.h"

// ------------------------------------------------------------------ version.dll pass-through --
extern "C" void* g_real[15] = {};
static const char* const kRealNames[15] = {
    "GetFileVersionInfoA", "GetFileVersionInfoByHandle", "GetFileVersionInfoExA", "GetFileVersionInfoExW",
    "GetFileVersionInfoSizeA", "GetFileVersionInfoSizeExA", "GetFileVersionInfoSizeExW", "GetFileVersionInfoSizeW",
    "GetFileVersionInfoW", "VerFindFileA", "VerFindFileW", "VerInstallFileA", "VerInstallFileW",
    "VerQueryValueA", "VerQueryValueW"};

static void LoadRealVersionDll() {
    wchar_t path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (!n || n > MAX_PATH - 20) return;
    wcscat_s(path, L"\\version.dll");
    HMODULE real = LoadLibraryW(path);
    if (!real) return;
    for (int i = 0; i < 15; i++) g_real[i] = (void*)GetProcAddress(real, kRealNames[i]);
}

// --------------------------------------------------------------------------------- add-ons --
static HMODULE g_self = nullptr;
static DWORD g_mainThread = 0;
static bool g_loaded = false;

static bool AddonPath(const wchar_t* name, wchar_t (&path)[MAX_PATH]) {   // false: it isn't there
    DWORD n = GetModuleFileNameW(g_self, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash) return false;
    slash[1] = 0;
    if (wcslen(path) + wcslen(name) + 8 >= MAX_PATH) return false;
    wcscat_s(path, L"addons\\");
    wcscat_s(path, name);
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static HMODULE LoadAddon(const wchar_t* name) {
    wchar_t path[MAX_PATH];
    if (!AddonPath(name, path)) return nullptr;
    HMODULE m = LoadLibraryW(path);
    if (!m) Log("%ls can't be loaded (error %lu)", name, GetLastError());
    return m;
}

static DWORD WINAPI WaitForLive(LPVOID event) {
    WaitForSingleObject((HANDLE)event, INFINITE);
    HMODULE m = LoadAddon(L"Domino Live.dll");
    auto start = m ? (bool (*)(DWORD))GetProcAddress(m, "DominoLiveStart") : nullptr;
    if (!start || !start(g_mainThread)) CloseHandle((HANDLE)event);   // the plugin then says that there is no live sync
    return 0;
}

// Domino starts itself again: the old one first has to save its settings and to let go of the MIDI ports.
static void WaitForOld() {
    char id[16] = "";
    if (!GetEnvironmentVariableA("DominoPlusAfter", id, sizeof id)) return;
    SetEnvironmentVariableA("DominoPlusAfter", nullptr);
    HANDLE old = OpenProcess(SYNCHRONIZE, FALSE, strtoul(id, nullptr, 10));
    if (!old) return;
    WaitForSingleObject(old, 15000);
    CloseHandle(old);
}

static void LoadAddons() {
    if (g_loaded) return;
    g_loaded = true;
    WaitForOld();
    LoadAddon(L"Domino Size.dll");                   // first: the others work in its sizes
    LoadAddon(L"Domino Themes.dll");                 // before the windows are made
    LoadAddon(L"Domino Link.dll");
    wchar_t path[MAX_PATH], name[64];
    if (!AddonPath(L"Domino Live.dll", path)) return;
    LiveStartName(name, GetCurrentProcessId());
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, name);
    HANDLE t = event ? CreateThread(nullptr, 0, WaitForLive, event, 0, nullptr) : nullptr;
    if (t) CloseHandle(t);
}

// The add-ons aren't loaded in DllMain, where Windows doesn't want that, but by the first thing Domino.exe itself does:
// its start-up code asks for the time.
typedef VOID(WINAPI* TimeFn)(LPFILETIME);
static TimeFn g_realTime = nullptr;

static VOID WINAPI FirstCall(LPFILETIME t) {
    PatchImport("KERNEL32.dll", "GetSystemTimeAsFileTime", (void*)g_realTime);
    LoadAddons();
    g_realTime(t);
}

static bool InsideDomino() {
    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    const char* name = strrchr(exe, '\\');
    return _stricmp(name ? name + 1 : exe, "Domino.exe") == 0;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(instance);
    g_self = instance;
    LoadRealVersionDll();
    if (!InsideDomino()) return TRUE;
    g_mainThread = GetCurrentThreadId();
    void** slot = ImportSlot("KERNEL32.dll", "GetSystemTimeAsFileTime");
    if (slot) g_realTime = (TimeFn)*slot;
    if (!slot || !PatchImport("KERNEL32.dll", "GetSystemTimeAsFileTime", (void*)&FirstCall)) LoadAddons();
    return TRUE;
}
