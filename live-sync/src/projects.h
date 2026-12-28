// Which FL Studio project belongs to which song. The Domino Live plugin notes it when FL saves or opens the project;
// Domino Link then offers to open it. In the registry: the song's path = the project's path.
#pragma once
#include <windows.h>
#include <string>
#include <vector>

static std::wstring ProjectsKey() {
    std::wstring key = L"Software\\Domino Link\\Projects";
#if defined(DOMINO_LINK_TEST) || defined(DOMINO_LIVE_TEST)
    wchar_t test[64];                                  // tests don't touch the user's
    if (GetEnvironmentVariableW(L"DOMINO_PROJECTS_TEST", test, 64)) key += test;
#endif
    return key;
}

static void NoteProject(const std::wstring& song, const std::wstring& project) {
    if (song.find(L'\\') == std::wstring::npos) return;   // never saved
    RegSetKeyValueW(HKEY_CURRENT_USER, ProjectsKey().c_str(), song.c_str(), REG_SZ, project.c_str(), (DWORD)(project.size() + 1) * sizeof(wchar_t));
}

inline std::vector<std::wstring> ProjectsOf(const std::wstring& songFile) {   // "song.dms", as in Domino's title
    std::vector<std::wstring> all;
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, ProjectsKey().c_str(), 0, KEY_READ, &key)) return all;
    for (DWORD i = 0;; i++) {
        wchar_t song[1024], project[MAX_PATH] = L"";
        DWORD n = 1024, size = sizeof project - sizeof(wchar_t), type;
        LONG r = RegEnumValueW(key, i, song, &n, nullptr, &type, (BYTE*)project, &size);
        if (r == ERROR_MORE_DATA) continue;
        if (r) break;
        const wchar_t* name = wcsrchr(song, L'\\');
        if (type == REG_SZ && name && !_wcsicmp(name + 1, songFile.c_str()) && GetFileAttributesW(project) != INVALID_FILE_ATTRIBUTES) all.push_back(project);
    }
    RegCloseKey(key);
    return all;
}
