// The loopMIDI buttons on the page "Domino+": Download, Set up, Check, Undo setup. Part of addon.cpp.
//
// loopMIDI makes the ports Domino plays into. Without them Domino is silent and doesn't say why. Nothing here runs
// by itself, only when a button is pressed. loopMIDI keeps its list of ports in the registry, reads it when it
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

static bool FindExe(char* exe) {
#ifdef DOMINO_LINK_TEST_LOOP
    return GetEnvironmentVariableA("DOMINO_LINK_FAKE_LOOP", exe, MAX_PATH) && GetFileAttributesA(exe) != INVALID_FILE_ATTRIBUTES;
#else
    for (const char* folder : {"ProgramFiles(x86)", "ProgramFiles"}) {
        DWORD n = GetEnvironmentVariableA(folder, exe, MAX_PATH);
        if (!n || n > MAX_PATH - 50) continue;
        strcat_s(exe, MAX_PATH, "\\Tobias Erichsen\\loopMIDI\\loopMIDI.exe");
        if (GetFileAttributesA(exe) != INVALID_FILE_ATTRIBUTES) return true;
    }
    DWORD size = MAX_PATH;   // installed somewhere else: its entry for starting with Windows
    if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Run", "loopMIDI", RRF_RT_REG_SZ, nullptr, exe,
                     &size) != ERROR_SUCCESS)
        return false;
    if (exe[0] == '"') {
        memmove(exe, exe + 1, strlen(exe));
        if (char* end = strchr(exe, '"')) *end = 0;
    }
    return GetFileAttributesA(exe) != INVALID_FILE_ATTRIBUTES;
#endif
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
    char exe[MAX_PATH];
    if (!FindExe(exe)) return false;
    STARTUPINFOA si = {sizeof si};
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWMINNOACTIVE;
    PROCESS_INFORMATION pi;
    std::string dir = exe, cmd = std::string("\"") + exe + "\"";
    dir.erase(dir.find_last_of('\\'));
    if (!CreateProcessA(exe, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi)) {
        Log("loopMIDI: couldn't start %s (error %lu)", exe, GetLastError());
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
    char exe[MAX_PATH];
    if (!FindExe(exe)) {
        Say(w, "loopMIDI isn't installed. Press Download.");
        return;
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

static void Check(HWND w, HWND) {
    char exe[MAX_PATH];
    Names missing = Missing(), silent, used;
    if (!missing.empty()) {
        Say(w, !FindExe(exe) ? "loopMIDI isn't installed. Press Download."
               : !IsRunning() ? "loopMIDI isn't running. Press Set up."
                              : (missing.size() == Ports().size() ? "The ports are missing." : "Missing: " + Join(missing) + ".") + " Press Set up.",
            MB_OK | MB_ICONWARNING);
        return;
    }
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
    std::string text = "All ports work.";
    if (!used.empty()) text = std::to_string(works) + " ports work. In use, not tested: " + Join(used) + ".";
    Say(w, text);
}
}  // namespace loop
