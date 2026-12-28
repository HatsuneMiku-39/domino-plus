// In the Domino+ menu, under FL Studio:
// "Launch FL Studio" only starts it.
// "Launch Domino template" makes a new project for the song, "Projects\<song>\<song>.flp", from the Domino Live template that
// has enough channels, opens it and connects Domino Live.
// "Open "song.flp"" opens the project that the song already has, and connects.
// Where FL Studio is: from the setting on our page of the Preferences, else from what FL Studio's setup notes in the registry.
#pragma once
#include <tlhelp32.h>
#include "../../live-sync/src/projects.h"

namespace startfl {
static const wchar_t kPaths[] = L"Software\\Image-Line\\Shared\\Paths";

static const wchar_t kSetting[] = L"FlStudioExe";
static std::wstring Setting() { return FromRegistry(HKEY_CURRENT_USER, kPluginKey, ValueName(kSetting)); }
static std::wstring Found() {
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        std::wstring exe = FromRegistry(root, kPaths, L"FL Studio");
        if (IsFile(exe)) return exe;
    }
    return L"";
}
static std::wstring Program() {
    std::wstring exe = Setting();
    return IsFile(exe) ? exe : Found();
}
static void SetProgram(const std::wstring& exe) {      // the one that is found anyway isn't noted: FL Studio may move
    Remember(ValueName(kSetting), _wcsicmp(exe.c_str(), Found().c_str()) ? exe : L"");
}

static std::vector<std::wstring> DataFolders() {       // FL Studio's folder in Documents, or where the user has put it
    std::vector<std::wstring> all;
#ifdef DOMINO_LINK_TEST
    wchar_t test[MAX_PATH];
    if (GetEnvironmentVariableW(L"DOMINO_LINK_FLDATA", test, MAX_PATH)) return {std::wstring(test) + L"\\"};
#endif
    std::wstring shared = FromRegistry(HKEY_CURRENT_USER, kPaths, L"Shared data");
    if (!shared.empty()) all.push_back(shared + (shared.back() == L'\\' ? L"" : L"\\") + L"FL Studio\\");
    wchar_t documents[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, documents))) all.push_back(std::wstring(documents) + L"\\Image-Line\\FL Studio\\");
    return all;
}
static std::wstring Package() {                        // Domino+'s own folder, the one with "domino" and "setup"
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring domino = Folder(exe);
    return domino.size() > 1 ? Folder(domino.substr(0, domino.size() - 1)) : L"";
}
static std::wstring Template(int topPort) {
    std::wstring name = topPort < 1 ? L"Domino Live A1-A16" : topPort < 2 ? L"Domino Live A1-B16" : L"Domino Live A1-D16";
    std::wstring file = name + L"\\" + name + L".flp";
    for (auto& f : DataFolders())
        if (IsFile(f + L"Projects\\Templates\\Domino\\" + file)) return f + L"Projects\\Templates\\Domino\\" + file;
    file = Package() + L"live-sync\\fl-studio-templates\\" + file;
    return IsFile(file) ? file : L"";
}

static bool Running() {
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W e = {sizeof e};
    bool found = false;
    for (BOOL ok = all != INVALID_HANDLE_VALUE && Process32FirstW(all, &e); ok && !found; ok = Process32NextW(all, &e))
        found = !_wcsicmp(e.szExeFile, L"FL64.exe") || !_wcsicmp(e.szExeFile, L"FL.exe");
    if (all != INVALID_HANDLE_VALUE) CloseHandle(all);
#ifdef DOMINO_LINK_TEST
    if (GetEnvironmentVariableW(L"DOMINO_LINK_FLDATA", nullptr, 0)) return GetEnvironmentVariableW(L"DOMINO_LINK_FLRUNS", nullptr, 0) != 0;
#endif
    return found;
}
static int MajorVersion(const std::wstring& exe) {     // 26 = FL Studio 2026; 0 = not known
    HMODULE m = LoadLibraryW(L"version.dll");
    auto size = (DWORD(WINAPI*)(LPCWSTR, LPDWORD))GetProcAddress(m, "GetFileVersionInfoSizeW");
    auto get = (BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID))GetProcAddress(m, "GetFileVersionInfoW");
    auto query = (BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT))GetProcAddress(m, "VerQueryValueW");
    DWORD none, n = size ? size(exe.c_str(), &none) : 0;
    std::vector<BYTE> data(n);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!n || !get || !query || !get(exe.c_str(), 0, n, data.data()) || !query(data.data(), L"\\", (void**)&info, &length) || !info) return 0;
    return HIWORD(info->dwFileVersionMS);
}

static void Say(const wchar_t* text) { MessageBoxW(g_main, text, L"Domino+", MB_OK | MB_ICONINFORMATION); }

static std::wstring SongFile() {                       // of the title "Demo [song.dms *] - Domino"
    wchar_t title[600] = L"";
    InternalGetWindowText(g_main, title, 600);
    std::wstring t = title;
    size_t end = t.rfind(L"] - Domino"), start = end == std::wstring::npos ? end : t.rfind(L'[', end);
    t = start == std::wstring::npos ? L"" : t.substr(start + 1, end - start - 1);
    if (t.size() > 2 && t.compare(t.size() - 2, 2, L" *") == 0) t.resize(t.size() - 2);
    return t;
}
static std::wstring SongName(bool* saved) {
    std::wstring t = SongFile();
    size_t dot = t.rfind(L'.');
    if (dot != std::wstring::npos) t.resize(dot);
    while (!t.empty() && (t.back() == L' ' || t.back() == L'.')) t.pop_back();
    *saved = !t.empty() && _wcsicmp(t.c_str(), L"noname") != 0;
    return *saved ? t : L"Domino song";
}

static std::wstring Project(int topPort) {             // empty: it couldn't be made
    bool saved;
    std::wstring name = SongName(&saved), projects;
    for (auto& f : DataFolders())
        if (projects.empty() && GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES) projects = f + L"Projects\\";
    if (projects.empty()) return L"";
    for (int i = 1; i < 1000; i++) {
        std::wstring n = i > 1 ? name + L" " + std::to_wstring(i) : name, folder = projects + n, file = folder + L"\\" + n + L".flp";
        if (IsFile(file)) continue;
        std::wstring from = Template(topPort);
        if (from.empty()) return L"";
        CreateDirectoryW(projects.c_str(), nullptr);
        CreateDirectoryW(folder.c_str(), nullptr);
        if (!CopyFileW(from.c_str(), file.c_str(), TRUE)) return L"";   // never over another file
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
        return file;
    }
    return L"";
}

static std::vector<std::wstring> g_projects;           // of this song, as in the menu
static const size_t kProjects = 3;                     // songs of the same name in different folders
static void AppendProjects(HMENU m) {
    bool saved;
    std::wstring name = SongName(&saved);
    g_projects.clear();
    if (saved) {
        g_projects = ProjectsOf(SongFile());
        for (auto& f : DataFolders()) {                // made from the template, but never saved in FL Studio
            std::wstring file = f + L"Projects\\" + name + L"\\" + name + L".flp";
            bool known = !IsFile(file);
            for (auto& p : g_projects) known = known || !_wcsicmp(p.c_str(), file.c_str());
            if (!known) g_projects.push_back(file);
        }
        if (g_projects.size() > kProjects) g_projects.resize(kProjects);
    }
    for (size_t i = 0; i < g_projects.size(); i++) {
        std::wstring text = L"Open \"" + g_projects[i].substr(Folder(g_projects[i]).size()) + L"\"";
        for (size_t a = 0; (a = text.find(L'&', a)) != std::wstring::npos; a += 2) text.insert(a, L"&");
        AppendMenuW(m, MF_STRING, linkmenu::ID_PROJECT + i, text.c_str());
    }
    AppendMenuW(m, MF_STRING, linkmenu::ID_START_FL, L"Launch Domino &template");
}

static std::wstring g_exe;
static UINT_PTR g_timer = 0;
static ULONGLONG g_since = 0;

static void Run(const std::wstring& exe, const std::wstring& file) {
    std::wstring quoted = file.empty() ? L"" : L"\"" + file + L"\"";
    INT_PTR done = (INT_PTR)ShellExecuteW(g_main, L"open", exe.c_str(), quoted.c_str(), Folder(exe).c_str(), SW_SHOWNORMAL);
    Log("starting FL Studio (%d)", (int)done);
    if (done <= 32) Say(L"FL Studio couldn't be started.");
}

static VOID CALLBACK Launch(HWND, UINT, UINT_PTR, DWORD) {   // once "Domino Live.dll" can tell which channels the song has
    HMODULE m = GetModuleHandleW(L"Domino Live.dll");
    auto top = m ? (int (*)())GetProcAddress(m, "DominoLiveTopPort") : nullptr;
    int port = top ? top() : -1;
    if (port < 0 && GetTickCount64() - g_since < 5000) return;
    KillTimer(nullptr, g_timer);
    g_timer = 0;
    if (!g_main) return;
    std::wstring file = Project(port);
    if (file.empty()) return Say(L"The FL Studio project couldn't be made.\n\nIn FL Studio, click File > New from template > Domino > Domino Live A1-A16.");
    Run(g_exe, file);
}

static bool Chosen(std::wstring* exe) {
    *exe = Program();
    if (!exe->empty()) return true;
    if (!Pick(g_main, exe, L"FL64.exe")) return false;
    SetProgram(*exe);
    return true;
}

static void Start(const std::wstring& project) {       // empty: a new one from the template
    std::wstring exe;
    if (g_timer || !Chosen(&exe)) return;
    if (Running()) {
        connect::Connect(true);
        if (!project.empty()) return Say((L"FL Studio is already open. Open this project there:\n\n" + project).c_str());
        return Say(L"FL Studio is already open.\n\nIn FL Studio, click File > New from template > Domino > Domino Live A1-A16, or open your project.");
    }
    if (!IsFile(Folder(exe) + L"Plugins\\Fruity\\Effects\\Domino Live\\Domino Live_x64.dll")) {
        int version = MajorVersion(exe);
        if (version && version < 26) return Say(L"Domino Live needs FL Studio 2026 or newer.");
        std::wstring setup = Package() + L"setup\\fl-studio-setup.cmd";
        if (!IsFile(setup)) return Say(L"FL Studio isn't set up for Domino Live yet: run setup\\fl-studio-setup.cmd from the Domino+ download first.");
        if (MessageBoxW(g_main, L"FL Studio isn't set up for Domino Live yet. Set it up now?\n\nWhen it is done, click this again.", L"Domino+", MB_YESNO | MB_ICONQUESTION) == IDYES)
            ShellExecuteW(g_main, L"open", setup.c_str(), nullptr, Folder(setup).c_str(), SW_SHOWNORMAL);
        return;
    }
    connect::Connect(true);
    if (!project.empty()) return Run(exe, project);
    g_exe = exe;
    g_since = GetTickCount64();
    g_timer = SetTimer(nullptr, 0, 100, Launch);
}

static bool OnMenu(UINT id) {
    std::wstring exe;
    if (id == linkmenu::ID_LAUNCH_FL) {
        if (Chosen(&exe)) Run(exe, L"");
    } else if (id == linkmenu::ID_START_FL) Start(L"");
    else if (id >= linkmenu::ID_PROJECT && id < linkmenu::ID_PROJECT + kProjects) {
        if (id - linkmenu::ID_PROJECT < g_projects.size()) Start(std::wstring(g_projects[id - linkmenu::ID_PROJECT]));
    } else return false;
    return true;
}
}  // namespace startfl
