// In the Domino+ menu, under FL Studio:
// "Launch FL Studio" only starts it.
// "Launch Domino template" makes a new project for the song, "Projects\<song>\<song>.flp", from one of the templates
// and opens it. With a Domino Live template it also connects Domino Live.
// "Open "song.flp"" opens the project that the song already has, and connects if Domino Live is in it.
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
static const struct { UINT id; bool live; const wchar_t *name, *text; } kTemplates[] = {
    {linkmenu::ID_LINK_TEMPLATE, false, L"Domino A1-A16", L"Domino Link A1-A16 (16 channels)"},
    {linkmenu::ID_LINK_TEMPLATE + 1, false, L"Domino A1-B16", L"Domino Link A1-B16 (32 channels)"},
    {linkmenu::ID_TEMPLATE, true, L"Domino Live A1-A16", L"Domino Live A1-A16 (16 channels)"},
    {linkmenu::ID_TEMPLATE + 1, true, L"Domino Live A1-B16", L"Domino Live A1-B16 (32 channels)"},
    {linkmenu::ID_TEMPLATE + 2, true, L"Domino Live A1-D16", L"Domino Live A1-D16 (64 channels)"}};
static std::wstring Template(int which) {
    std::wstring name = kTemplates[which].name, file = name + L"\\" + name + L".flp";
    for (auto& f : DataFolders())
        if (IsFile(f + L"Projects\\Templates\\Domino\\" + file)) return f + L"Projects\\Templates\\Domino\\" + file;
    file = Package() + (kTemplates[which].live ? L"live-sync" : L"setup") + L"\\fl-studio-templates\\" + file;
    return IsFile(file) ? file : L"";
}
static bool HasLive(const std::wstring& project) {     // Domino Live is in this project, or it can't be read
    HANDLE f = CreateFileW(project.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return true;
    DWORD size = GetFileSize(f, nullptr), got = 0;
    std::string all(size < 256u << 20 ? size : 0, '\0');
    bool ok = !all.empty() && ReadFile(f, &all[0], size, &got, nullptr) && got == size;
    CloseHandle(f);
    static const wchar_t kName[] = L"Domino Live";
    return !ok || all.find("DominoLive") != std::string::npos ||   // its data, else its name
           all.find(std::string((const char*)kName, sizeof kName - sizeof kName[0])) != std::string::npos;
}
static bool HasScript() {                              // Domino Link's script is in FL Studio's folder
    for (auto& f : DataFolders())
        if (IsFile(f + L"Settings\\Hardware\\Domino Link\\device_DominoLink.py")) return true;
    return false;
}

// Are the script and the plugin in FL Studio the ones of this Domino+? fl-studio-setup.cmd copies them as they are.
enum Files { SAME, OUTDATED, NOT_THERE, NOT_KNOWN };
static Files Compare(const std::wstring& ours, const std::wstring& theirs) {
    if (!IsFile(ours)) return NOT_KNOWN;               // Domino without the rest of the download
    if (!IsFile(theirs)) return NOT_THERE;
    std::string text[2];
    FILETIME time[2] = {};
    for (int i = 0; i < 2; i++) {
        HANDLE f = CreateFileW((i ? theirs : ours).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return NOT_KNOWN;
        DWORD got = 0;
        text[i].resize(min(GetFileSize(f, nullptr), 16u << 20));
        bool ok = !text[i].empty() && ReadFile(f, &text[i][0], (DWORD)text[i].size(), &got, nullptr) && got == text[i].size();
        GetFileTime(f, nullptr, nullptr, &time[i]);
        CloseHandle(f);
        if (!ok) return NOT_KNOWN;
    }
    if (text[0] == text[1]) return SAME;
    return CompareFileTime(&time[1], &time[0]) > 0 ? NOT_KNOWN : OUTDATED;   // a newer one is from a newer Domino+
}
static Files ScriptState() {
    static const wchar_t kScript[] = L"Domino Link\\device_DominoLink.py";
    std::wstring theirs;
    for (auto& f : DataFolders())
        if (theirs.empty() && IsFile(f + L"Settings\\Hardware\\" + kScript)) theirs = f + L"Settings\\Hardware\\" + kScript;
    return Compare(Package() + L"setup\\fl-studio-script\\" + kScript, theirs);
}
static int MajorVersion(const std::wstring& exe);
static Files PluginState() {
    static const wchar_t kPlugin[] = L"Domino Live\\Domino Live_x64.dll";
    std::wstring exe = Program();
    if (exe.empty()) return NOT_KNOWN;
    Files s = Compare(Package() + L"live-sync\\dist\\" + kPlugin, Folder(exe) + L"Plugins\\Fruity\\Effects\\" + kPlugin);
    return s == NOT_THERE && MajorVersion(exe) < 26 ? NOT_KNOWN : s;   // live sync needs FL Studio 2026
}
static const wchar_t* FilesText() {                    // for the page
    Files script = ScriptState(), plugin = PluginState();
    if (script == OUTDATED || plugin == OUTDATED) return L"Domino+'s files in FL are outdated.";
    if (script == NOT_THERE) return L"FL isn't set up for Domino+ yet.";
    if (plugin == NOT_THERE) return L"Domino Live isn't in FL yet.";
    return script == SAME ? L"Domino+'s files in FL are up to date." : L"";
}
static void AppendFiles(HMENU m) {                     // what can be updated leads to the page with the button for it
    const struct { Files state; const wchar_t* name; } all[] = {{ScriptState(), L"FL script"}, {PluginState(), L"Domino Live plugin"}};
    bool any = false;
    for (auto& f : all) {
        if (f.state == NOT_KNOWN) continue;
        if (!any) AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        any = true;
        std::wstring text = std::wstring(f.name) + (f.state == SAME ? L": up to date" : f.state == OUTDATED ? L": outdated" : L": not installed");
        AppendMenuW(m, MF_STRING | (f.state == SAME ? MF_GRAYED : 0), linkmenu::ID_FL_FILES, text.c_str());
    }
}

static bool RunSetup(HWND owner) {                     // false: this Domino has no setup file next to it
    std::wstring setup = Package() + L"setup\\fl-studio-setup.cmd";
    if (!IsFile(setup)) return false;
#ifdef DOMINO_LINK_TEST
    if (GetEnvironmentVariableW(L"DOMINO_LINK_FLDATA", nullptr, 0)) return Log("test: would run %ls", setup.c_str()), true;
#endif
    ShellExecuteW(owner, L"open", setup.c_str(), nullptr, Folder(setup).c_str(), SW_SHOWNORMAL);
    return true;
}
static void SetupFromPage(HWND owner, const std::wstring& exe) {   // the setup file looks for FL Studio where the setting says
    if (IsFile(exe)) SetProgram(exe);
    if (!RunSetup(owner)) MessageBoxW(owner, L"Run setup\\fl-studio-setup.cmd from the Domino+ download.", L"Domino+", MB_OK | MB_ICONINFORMATION);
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

static std::wstring Project(int which) {               // empty: it couldn't be made
    bool saved;
    std::wstring name = SongName(&saved), projects;
    for (auto& f : DataFolders())
        if (projects.empty() && GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES) projects = f + L"Projects\\";
    if (projects.empty()) return L"";
    for (int i = 1; i < 1000; i++) {
        std::wstring n = i > 1 ? name + L" " + std::to_wstring(i) : name, folder = projects + n, file = folder + L"\\" + n + L".flp";
        if (IsFile(file)) continue;
        std::wstring from = Template(which);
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
    HMENU sizes = CreatePopupMenu();
    for (int i = 0; i < _countof(kTemplates); i++) {
        if (i && kTemplates[i].live != kTemplates[i - 1].live) AppendMenuW(sizes, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(sizes, MF_STRING, kTemplates[i].id, kTemplates[i].text);
    }
    AppendMenuW(m, MF_POPUP | MF_STRING, (UINT_PTR)sizes, L"Launch Domino &template");
}

static void Run(const std::wstring& exe, const std::wstring& file) {
    std::wstring quoted = file.empty() ? L"" : L"\"" + file + L"\"";
    INT_PTR done = (INT_PTR)ShellExecuteW(g_main, L"open", exe.c_str(), quoted.c_str(), Folder(exe).c_str(), SW_SHOWNORMAL);
    Log("starting FL Studio (%d)", (int)done);
    if (done <= 32) Say(L"FL Studio couldn't be started.");
}

static bool Chosen(std::wstring* exe) {
    *exe = Program();
    if (!exe->empty()) return true;
    if (!Pick(g_main, exe, L"FL64.exe")) return false;
    SetProgram(*exe);
    return true;
}

static void Start(const std::wstring& project, int which = 0) {   // empty: a new one from this template
    std::wstring exe;
    if (!Chosen(&exe)) return;
    bool live = project.empty() ? kTemplates[which].live : HasLive(project);
    if (Running()) {
        if (live) connect::Connect(true);
        if (!project.empty()) return Say((L"FL Studio is already open. Open this project there:\n\n" + project).c_str());
        return Say(L"FL Studio is already open.\n\nIn FL Studio, click File > New from template > Domino, or open your project.");
    }
    if (live ? !IsFile(Folder(exe) + L"Plugins\\Fruity\\Effects\\Domino Live\\Domino Live_x64.dll") : project.empty() && !HasScript()) {
        int version = MajorVersion(exe);
        if (live && version && version < 26) return Say(L"Domino Live needs FL Studio 2026 or newer.");
        std::wstring what = live ? L"Domino Live" : L"Domino Link";
        if (!IsFile(Package() + L"setup\\fl-studio-setup.cmd")) return Say((L"FL Studio isn't set up for " + what + L" yet: run setup\\fl-studio-setup.cmd from the Domino+ download first.").c_str());
        if (MessageBoxW(g_main, (L"FL Studio isn't set up for " + what + L" yet. Set it up now?\n\nWhen it is done, click this again.").c_str(), L"Domino+", MB_YESNO | MB_ICONQUESTION) == IDYES)
            RunSetup(g_main);
        return;
    }
    if (live) connect::Connect(true);
    std::wstring file = project.empty() ? Project(which) : project;
    if (file.empty()) return Say(L"The FL Studio project couldn't be made.\n\nIn FL Studio, click File > New from template > Domino.");
    Run(exe, file);
}

static bool OnMenu(UINT id) {
    std::wstring exe;
    if (id == linkmenu::ID_LAUNCH_FL) {
        if (Chosen(&exe)) Run(exe, L"");
    } else if (id >= linkmenu::ID_PROJECT && id < linkmenu::ID_PROJECT + kProjects) {
        if (id - linkmenu::ID_PROJECT < g_projects.size()) Start(std::wstring(g_projects[id - linkmenu::ID_PROJECT]));
    } else {
        int which = 0;
        while (which < _countof(kTemplates) && kTemplates[which].id != id) which++;
        if (which == _countof(kTemplates)) return false;
        Start(L"", which);
    }
    return true;
}
}  // namespace startfl
