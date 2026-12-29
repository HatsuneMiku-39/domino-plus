// The loopMIDI buttons on the page "Domino+": Download, Set up, Check, Undo setup. Part of addon.cpp.
//
// loopMIDI makes the ports Domino plays into. Without them Domino is silent and doesn't say why. The buttons
// only do something when they are pressed; loop_status.h shows whether it works. loopMIDI keeps its list of ports in the registry, reads it when it
// starts and writes it when it exits. So it has to be closed while the list is changed; the user does that.
// loopMIDI isn't part of the download: its author doesn't allow passing it on without asking.
#pragma once
#include <cfgmgr32.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <string>

namespace loop {
#ifdef DOMINO_LINK_TEST_LOOP   // a pretend loopMIDI with its own port names and list
static const char* const kPrefix = "ZZ";
static const char* const kList = "Software\\Domino Link Test\\Ports";
static const char* const kProcess = "fakeloop.exe";
#else
static const char* const kPrefix = "";
static const char* const kList = "Software\\Tobias Erichsen\\loopMIDI\\Ports";
static const char* const kProcess = "loopMIDI.exe";
#endif
static const char* const kPage = "https://www.tobias-erichsen.de/software/loopmidi.html";
static const char* const kTitle = "loopMIDI";
typedef std::vector<std::string> Names;

static Names Ports() {   // "1".."16", "SysEx"
    Names n;
    int count = 16;
#ifdef DOMINO_LINK_TEST_LOOP
    char v[8];
    if (GetEnvironmentVariableA("DOMINO_LINK_FAKE_PORTS", v, sizeof v)) count = atoi(v);
#endif
    for (int i = 1; i <= count; i++) n.push_back(kPrefix + std::to_string(i));
    n.push_back(std::string(kPrefix) + "SysEx");
#ifdef DOMINO_LINK_TEST_LOOP
    char other[64];                                    // a port that has the name of one of these, but isn't loopMIDI's
    if (GetEnvironmentVariableA("DOMINO_LINK_OTHER_PORT", other, sizeof other)) n.push_back(other);
#endif
    return n;
}

static int Find(const std::string& name, bool input) {   // the number of the port, -1 = not there
    UINT n = input ? midiInGetNumDevs() : midiOutGetNumDevs();
    for (UINT i = 0; i < n; i++) {
        MIDIOUTCAPSA out;
        MIDIINCAPSA in;
        if (input ? midiInGetDevCapsA(i, &in, sizeof in) == MMSYSERR_NOERROR && name == in.szPname
                  : midiOutGetDevCapsA(i, &out, sizeof out) == MMSYSERR_NOERROR && name == out.szPname)
            return (int)i;
    }
    return -1;
}

// The ports that loopMIDI's driver has right now, from Windows' list of devices. The usual MIDI functions don't do:
// a program that is already running never hears from them that a port is gone.
static Names Present() {
    GUID audio = {0x6994AD04, 0x93EF, 0x11D0, {0xA3, 0xCC, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96}};   // KSCATEGORY_AUDIO
    Names r;
    ULONG size = 0;
    std::vector<char> list;
    CONFIGRET got = CR_BUFFER_SMALL;
    for (int i = 0; i < 5 && got == CR_BUFFER_SMALL; i++) {   // devices can come in between
        if (CM_Get_Device_Interface_List_SizeA(&size, &audio, nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || !size) return r;
        list.assign(size + 1, 0);
        got = CM_Get_Device_Interface_ListA(&audio, nullptr, list.data(), size, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    }
    if (got != CR_SUCCESS) return r;
    for (const char* d = list.data(); *d; d += strlen(d) + 1) {
        const char* last = strrchr(d, '\\');
        HKEY k;
        if (!last || _strnicmp(last, "\\tevmidi", 8) ||
            CM_Open_Device_Interface_KeyA(d, KEY_READ, RegDisposition_OpenExisting, &k, 0) != CR_SUCCESS)
            continue;
        char name[128];
        DWORD n = sizeof name;
        if (RegGetValueA(k, nullptr, "FriendlyName", RRF_RT_REG_SZ, nullptr, name, &n) == ERROR_SUCCESS) r.push_back(name);
        RegCloseKey(k);
    }
    return r;
}

static Names Missing() {
    Names r, present = Present();
    for (auto& p : Ports()) {
        bool there = false;
        for (auto& x : present) there |= x == p;
        if (!there) r.push_back(p);
    }
    return r;
}

static bool InList(const std::string& name) {
    return RegGetValueA(HKEY_CURRENT_USER, kList, name.c_str(), RRF_RT_ANY, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

static std::string Join(const Names& n) {   // "1, 2 and SysEx"
    std::string s;
    for (size_t i = 0; i < n.size(); i++) s += (i ? i + 1 == n.size() ? " and " : ", " : "") + n[i];
    return s;
}

static std::wstring Running() {                        // where the running one is
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return L"";
    PROCESSENTRY32 e = {sizeof e};
    std::wstring exe;
    for (BOOL ok = Process32First(all, &e); ok && exe.empty(); ok = Process32Next(all, &e)) {
        if (_stricmp(e.szExeFile, kProcess)) continue;
        wchar_t path[MAX_PATH];
        DWORD size = MAX_PATH;
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        if (p && QueryFullProcessImageNameW(p, 0, path, &size)) exe = path;
        if (p) CloseHandle(p);
    }
    CloseHandle(all);
    return exe;
}

static std::wstring Usual() {
#ifdef DOMINO_LINK_TEST_LOOP
    wchar_t fake[MAX_PATH];
    return GetEnvironmentVariableW(L"DOMINO_LINK_FAKE_LOOP", fake, MAX_PATH) && IsFile(fake) ? fake : L"";
#else
    for (int folder : {CSIDL_PROGRAM_FILESX86, CSIDL_PROGRAM_FILES}) {
        wchar_t path[MAX_PATH];
        if (FAILED(SHGetFolderPathW(nullptr, folder, nullptr, 0, path))) continue;
        std::wstring exe = std::wstring(path) + L"\\Tobias Erichsen\\loopMIDI\\loopMIDI.exe";
        if (IsFile(exe)) return exe;
    }
    std::wstring exe = FromRegistry(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"loopMIDI");   // it starts with Windows
    if (!exe.empty() && exe[0] == L'"') exe = exe.substr(1, exe.find(L'"', 1) - 1);
    return IsFile(exe) ? exe : L"";
#endif
}

static const wchar_t kSetting[] = L"LoopMidiExe";      // where it was seen or shown to us, if not in its usual folder
static std::wstring FindExe() {
    std::wstring usual = Usual(), running = Running();
    if (!running.empty()) {
        if (_wcsicmp(running.c_str(), usual.c_str())) Remember(ValueName(kSetting), running);
        return running;
    }
    if (!usual.empty()) return usual;
    std::wstring exe = FromRegistry(HKEY_CURRENT_USER, kPluginKey, ValueName(kSetting));
    return IsFile(exe) ? exe : L"";
}

static bool IsRunning() {
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32 e = {sizeof e};
    bool found = false;
    for (BOOL ok = Process32First(all, &e); ok && !found; ok = Process32Next(all, &e)) found = !_stricmp(e.szExeFile, kProcess);
    CloseHandle(all);
    return found;
}

static int Say(HWND w, const std::string& text, UINT kind = MB_OK | MB_ICONINFORMATION) {
    return MessageBoxA(w, text.c_str(), "Domino+ - loopMIDI", kind);
}

static bool Start(HWND w) {
    std::wstring exe = FindExe();
    if (exe.empty()) return false;
    STARTUPINFOW si = {sizeof si};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWMINNOACTIVE;
    PROCESS_INFORMATION pi;
    std::wstring cmd = L"\"" + exe + L"\"";
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, Folder(exe).c_str(), &si, &pi)) {
        Log("loopMIDI: couldn't start %ls (error %lu)", exe.c_str(), GetLastError());
        Say(w, "loopMIDI couldn't be started.", MB_OK | MB_ICONWARNING);
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

// Waits in the Preferences: they stay drawn, but nothing can be pressed meanwhile
static void Pause(int ms) {
    for (ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end; Sleep(10)) {
        MSG m;
        while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    }
}
struct Lock {
    HWND w;
    Lock(HWND x) : w(x) { EnableWindow(w, FALSE); }
    ~Lock() { EnableWindow(w, TRUE); }
};

// Windows takes a second or two for each new port. Goes on waiting as long as new ones appear.
static bool WaitForPorts(HWND w, HWND status) {
    Lock lock(w);
    size_t all = Ports().size(), left = Missing().size();
    for (ULONGLONG last = GetTickCount64(); left && GetTickCount64() - last < 15000;) {
        SetWindowTextA(status, ("loopMIDI: " + std::to_string(all - left) + " of " + std::to_string(all) + " ports...").c_str());
        Pause(250);
        size_t now = Missing().size();
        if (now != left) last = GetTickCount64();
        left = now;
    }
    SetWindowTextA(status, kTitle);
    return !left;
}

// Its list can only be changed while it is closed
static bool AskToClose(HWND w) {
    while (IsRunning()) {
        if (Say(w, "Close loopMIDI first: right-click its icon next to the clock > Exit.", MB_RETRYCANCEL | MB_ICONINFORMATION) != IDRETRY)
            return false;
        Lock lock(w);
        for (int i = 0; i < 20 && IsRunning(); i++) Pause(250);   // it takes a moment to remove its ports
    }
    return true;
}

static void Download(HWND w, HWND) {
#ifdef DOMINO_LINK_TEST_LOOP
    Log("loopMIDI: would open %s", kPage);
    return;
#endif
    if ((INT_PTR)ShellExecuteA(w, "open", kPage, nullptr, nullptr, SW_SHOWNORMAL) <= 32)
        Say(w, std::string("The page couldn't be opened:\n") + kPage, MB_OK | MB_ICONWARNING);
}

static void SetUp(HWND w, HWND status) {
    std::wstring exe = FindExe();
    if (exe.empty()) {
        if (Say(w, "loopMIDI wasn't found. Is it installed in another folder?", MB_YESNO | MB_ICONQUESTION) != IDYES) {
            Say(w, "Press Download and install it first.");
            return;
        }
        if (!Pick(w, &exe, L"loopMIDI.exe")) return;
        Remember(ValueName(kSetting), exe);
    }
    Names add;
    if (Missing().empty()) {
        Say(w, "Already set up.");
        return;
    }
    for (auto& p : Ports())
        if (!InList(p)) add.push_back(p);
    bool running = IsRunning();
    if (running || !add.empty()) {   // a running one without the ports: read the list again
        if (!AskToClose(w)) return;
        add.clear();                 // it has just written its list
        for (auto& p : Ports())
            if (!InList(p)) add.push_back(p);
    }
    DWORD on = 1;
    for (auto& p : add)
        if (RegSetKeyValueA(HKEY_CURRENT_USER, kList, p.c_str(), REG_DWORD, &on, sizeof on) != ERROR_SUCCESS) {
            Say(w, "The ports couldn't be added.", MB_OK | MB_ICONWARNING);
            return;
        }
    Log("loopMIDI: added %d ports", (int)add.size());
    if (!Start(w)) return;
    if (WaitForPorts(w, status))
        Say(w, "Done. Restart Domino.");
    else
        Say(w, "These ports didn't appear: " + Join(Missing()) + ".", MB_OK | MB_ICONWARNING);
}

static void Undo(HWND w, HWND status) {
    Names mine;
    for (auto& p : Ports())
        if (InList(p)) mine.push_back(p);
    if (mine.empty() && !IsRunning()) {
        Say(w, "Nothing to undo.");
        return;
    }
    if (Say(w, "Remove the ports 1 to 16 and SysEx? Other ports stay.", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    if (!AskToClose(w)) return;
    int gone = 0;
    for (auto& p : Ports())
        if (InList(p) && RegDeleteKeyValueA(HKEY_CURRENT_USER, kList, p.c_str()) == ERROR_SUCCESS) gone++;
    Log("loopMIDI: removed %d ports", gone);
    bool others = false;
    HKEY k;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, kList, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        DWORD n = 0;
        others = RegQueryInfoKeyA(k, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &n, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS && n;
        RegCloseKey(k);
    }
    {
        Lock lock(w);
        SetWindowTextA(status, "loopMIDI: removing ports...");
        for (int i = 0; i < 40 && Missing().size() < Ports().size(); i++) Pause(250);   // Windows has them a moment longer
        SetWindowTextA(status, kTitle);
    }
    if (others && !Start(w)) return;
    Say(w, "Done.");
}

// Does a message sent into the port come out again? Active sensing (FE) does nothing in any instrument.
static volatile LONG g_heard = 0;
static void CALLBACK Heard(HMIDIIN, UINT msg, DWORD_PTR, DWORD_PTR data, DWORD_PTR) {
    if (msg == MIM_DATA && (data & 0xFF) == 0xFE) InterlockedExchange(&g_heard, 1);
}
enum Result { WORKS, IN_USE, SILENT };
static Result Try(const std::string& port) {
    HMIDIIN in = nullptr;
    HMIDIOUT out = nullptr;
    Result r = IN_USE;
    if (Find(port, true) < 0 || Find(port, false) < 0 || midiInOpen(&in, Find(port, true), (DWORD_PTR)Heard, 0, CALLBACK_FUNCTION) != MMSYSERR_NOERROR) return IN_USE;
    if (midiOutOpen(&out, Find(port, false), 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
        InterlockedExchange(&g_heard, 0);
        midiInStart(in);
        midiOutShortMsg(out, 0xFE);
        for (int i = 0; i < 50 && !g_heard; i++) Sleep(10);
        r = g_heard ? WORKS : SILENT;
        midiInStop(in);
        midiOutClose(out);
    }
    midiInClose(in);
    return r;
}

// What is set wrong in Domino itself: port A has to play into "1", B into "2" and so on, the time code into "SysEx"
static std::string DominoWrong() {
    char out[MAX_PATH], device[128], section[] = "PortA";
    strcpy_s(out, g_syncIni);
    char* file = strrchr(out, '\\');
    if (!file) return "";
    strcpy_s(file + 1, MAX_PATH - (file + 1 - out), "MidiOut.ini");
    Names all = Ports(), ports, want;
    for (size_t i = 0; i + 1 < all.size(); i++, section[4]++) {
        GetPrivateProfileStringA(section, "DevName", "", device, sizeof device, out);
        if (all[i] == device) continue;
        ports.push_back(std::string(1, section[4]));
        want.push_back(all[i]);
    }
    if (ports.size() + 1 == all.size())
        return "Domino doesn't use its ports yet. Click File > Import Preferences and open setup\\domino-settings\\DominoLink.dmc.";
    if (!ports.empty())
        return std::string("In Domino, port") + (ports.size() > 1 ? "s " : " ") + Join(ports) + " should be set to " + Join(want) + " (page MIDI-OUT).";
    GetPrivateProfileStringA("MTCMaster", "MidiDeviceName", "", device, sizeof device, g_syncIni);
    if (all.back() != device || !GetPrivateProfileIntA("MTCMaster", "Enable", 0, g_syncIni))
        return "FL Studio can't follow Domino yet: MTC Master should be on and set to " + all.back() + " (page Synchronization).";
    return "";
}

static void Check(HWND w, HWND) {
    Names missing = Missing(), silent, used;
    if (!missing.empty()) {
        Say(w, FindExe().empty() ? "loopMIDI wasn't found. Not installed yet: press Download. In another folder: press Set up."
               : !IsRunning() ? "loopMIDI isn't running. Press Set up."
                              : (missing.size() == Ports().size() ? "The ports are missing." : "Missing: " + Join(missing) + ".") + " Press Set up.",
            MB_OK | MB_ICONWARNING);
        return;
    }
    for (auto& p : Ports())
        if (Find(p, false) < 0) return (void)Say(w, "loopMIDI has all ports, but Domino doesn't see them yet. Restart Domino.", MB_OK | MB_ICONWARNING);
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    int works = 0;
    for (auto& p : Ports()) {
        Result r = Try(p);
        works += r == WORKS;
        if (r == SILENT) silent.push_back(p);
        if (r == IN_USE) used.push_back(p);
    }
    SetCursor(old);
    Log("loopMIDI: check: %d work, %d in use, %d silent", works, (int)used.size(), (int)silent.size());
    if (!silent.empty()) {
        Say(w, "Nothing comes through: " + Join(silent) + ". Muted in loopMIDI?", MB_OK | MB_ICONWARNING);
        return;
    }
    std::string text = "All ports work.", wrong = DominoWrong();
    if (!used.empty()) text = std::to_string(works) + " ports work. In use, not tested: " + Join(used) + ".";
    if (!wrong.empty()) return (void)Say(w, text + "\n\n" + wrong, MB_OK | MB_ICONWARNING);
    Say(w, text);
}
}  // namespace loop
