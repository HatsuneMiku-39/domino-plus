// A new size, or themes on or off, needs a new start of Domino. After the Preferences the add-on offers it: Domino closes as always,
// so it still asks to save the song, and starts again with the same one. Not inside of a plugin window, that one opens Domino.
#pragma once
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

static UINT_PTR g_askTimer = 0;
static bool g_restart = false;

static bool OpenSong(char (&path)[MAX_PATH]) {         // the title only has its name: "Song [song.dms] - Domino"
    char title[600], name[MAX_PATH], ini[MAX_PATH];
    if (!GetWindowTextA(g_main, title, sizeof title)) return false;
    char *end = strstr(title, "] - Domino"), *start = nullptr;
    if (!end) return false;
    *end = 0;
    if (end - title > 2 && !strcmp(end - 2, " *")) end[-2] = 0;   // changed
    strcpy_s(ini, g_ini);
    char* slash = strrchr(ini, '\\');
    if (!slash) return false;
    slash[1] = 0;
    strcat_s(ini, "FileHistory.ini");
    for (int i = 0; i < 30; i++) {                     // the last ones it has opened or saved, the newest first
        sprintf_s(name, "Path_%02d", i);
        if (!GetPrivateProfileStringA("FileHistory", name, "", path, MAX_PATH, ini)) continue;
        const char* file = PathFindFileNameA(path);
        size_t n = strlen(file), all = strlen(title);
        start = n && n < all ? title + all - n : nullptr;
        if (start && start[-1] == '[' && !strcmp(start, file) && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return true;
    }
    return false;
}

static void StartAgain() {                             // the main window is going away
    if (!g_restart) return;
    g_restart = false;
    char exe[MAX_PATH], song[MAX_PATH] = "", cmd[2 * MAX_PATH + 8], id[16];
    if (!OpenSong(song)) song[0] = 0;
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    if (song[0]) sprintf_s(cmd, "\"%s\" \"%s\"", exe, song);
    else sprintf_s(cmd, "\"%s\"", exe);
    sprintf_s(id, "%lu", GetCurrentProcessId());
    SetEnvironmentVariableA("DominoPlusAfter", id);    // version.dll waits until this Domino has ended
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(exe, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        Log("couldn't start Domino again (error %lu)", GetLastError());
        return;
    }
    AllowSetForegroundWindow(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

static VOID CALLBACK AskTimer(HWND, UINT, UINT_PTR, DWORD) {
    if (g_prefRoot || (g_main && !IsWindowEnabled(g_main))) return;   // the Preferences are still closing
    KillTimer(nullptr, g_askTimer);
    g_askTimer = 0;
    int themes = ThemesRestart();
    bool size = g_set.size != g_startSize;
    if (!g_main || (!size && !themes) || GetPropW(g_main, L"DominoWindowHost")) return;
    char text[100], to[40] = "";
    if (size) sprintf_s(to, "change its size to %d %%", g_set.size);
    sprintf_s(text, "Restart Domino now to %s%s%s?", to, size && themes ? " and " : "", !themes ? "" : themes == 1 ? "turn themes on" : "turn themes off");
    if (MessageBoxA(g_main, text, "Domino+", MB_YESNO | MB_ICONQUESTION) != IDYES || !g_main) return;
    g_restart = true;
    SendMessageA(g_main, WM_CLOSE, 0, 0);
    g_restart = false;                                 // still here: the question about saving was cancelled
}
static void AskForRestart() {
    if (!g_askTimer) g_askTimer = SetTimer(nullptr, 0, 100, AskTimer);
}
