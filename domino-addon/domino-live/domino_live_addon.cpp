// Domino Live add-on for Domino 1.45 (x64): "addons\Domino Live.dll", Domino's half of live sync with FL Studio.
//
// The loader (version.dll) loads it only when Domino Live gets connected (domino-link/connect.h), and calls DominoLiveStart.
// Until then none of this runs. After that it still does nothing while no plugin with live sync on is there.
// It needs "Domino Link.dll" beside it, which knows Domino's playback and sends the tempo and the messages to FL.
// live_export.h: notes and playback to FL. live_import.h: notes changed in FL.
#include "../common/domino.h"
#include <vector>

static DominoLinkApi g_dom = {};
static double g_qpcScale = 0;

#include "live_export.h"

typedef MMRESULT(WINAPI* MidiOutShortMsgFn)(HMIDIOUT, DWORD);
typedef MMRESULT(WINAPI* MidiOutCloseFn)(HMIDIOUT);
static MidiOutShortMsgFn g_realShortMsg = nullptr;
static MidiOutCloseFn g_realClose = nullptr;

static MMRESULT WINAPI HookMidiOutShortMsg(HMIDIOUT h, DWORD msg) {
    static ULONGLONG lastTimeCode = 0;
    if ((msg & 0xFF) == 0xF1) {                    // time code: only sent during playback
        ULONGLONG now = GetTickCount64();
        if (now - lastTimeCode > 150) live::SendLive();   // just started
        lastTimeCode = now;
    }
    live::Watch();
    if (live::Drop(h, msg)) return MMSYSERR_NOERROR;   // FL plays this note from its pattern
    return g_realShortMsg(h, msg);
}

static MMRESULT WINAPI HookMidiOutClose(HMIDIOUT h) {
    live::Closed(h);
    return g_realClose(h);
}

static void HookMidiOut() {                        // Domino may be playing: the way on has to be known before the hook is in
    void **send = ImportSlot("WINMM.dll", "midiOutShortMsg"), **close = ImportSlot("WINMM.dll", "midiOutClose");
    void **id = ImportSlot("WINMM.dll", "midiOutGetID"), **caps = ImportSlot("WINMM.dll", "midiOutGetDevCapsA");
    if (!send || !close || !id || !caps) return Log("live sync: Domino's MIDI outputs not found, notes sound twice");
    live::g_getID = (live::GetIDFn)*id;
    live::g_getDevCaps = (live::GetDevCapsFn)*caps;
    g_realShortMsg = (MidiOutShortMsgFn)*send;
    g_realClose = (MidiOutCloseFn)*close;
    PatchImport("WINMM.dll", "midiOutClose", (void*)&HookMidiOutClose);
    PatchImport("WINMM.dll", "midiOutShortMsg", (void*)&HookMidiOutShortMsg);
}

static DominoLinkGetFn g_getLink = nullptr;
static HANDLE g_started = nullptr;

static LRESULT CALLBACK MessageHook(int code, WPARAM wp, LPARAM lp) {   // messages Domino takes from its queue
    if (code == HC_ACTION && wp == PM_REMOVE) live::Input(((MSG*)lp)->message);
    return CallNextHookEx(nullptr, code, wp, lp);
}

static LRESULT CALLBACK CallHook(int code, WPARAM wp, LPARAM lp) {      // messages sent to its windows
    if (code == HC_ACTION) live::Input(((CWPSTRUCT*)lp)->message);
    return CallNextHookEx(nullptr, code, wp, lp);
}

static void UiStart(const DominoLinkApi* link) {
    g_dom = *link;
    if (!g_dom.ok) return Log("live sync off: this Domino isn't known");
    live::Start(g_dom.iniDir);
    if (!live::g_share) return;
    HookMidiOut();
    SetWindowsHookExA(WH_GETMESSAGE, MessageHook, nullptr, GetCurrentThreadId());
    SetWindowsHookExA(WH_CALLWNDPROC, CallHook, nullptr, GetCurrentThreadId());
}

static LRESULT CALLBACK StartHook(int code, WPARAM wp, LPARAM lp) {     // a message: now on Domino's UI thread
    static bool done = false;
    const DominoLinkApi* link = code == HC_ACTION && !done ? g_getLink() : nullptr;
    if (link) {   // not yet when Domino asks something at its start: such a question handles messages before Domino Link is ready
        done = true;
        UiStart(link);
        SetEvent(g_started);
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// From the loader, on a thread of its own. Windows removes a hook when the thread that set it ends, so this one only
// brings the start to the UI thread, which sets the lasting ones.
extern "C" __declspec(dllexport) bool DominoLiveStart(DWORD uiThread) {
    HMODULE link = GetModuleHandleW(L"Domino Link.dll");
    g_getLink = link ? (DominoLinkGetFn)GetProcAddress(link, "DominoLinkGet") : nullptr;
    if (!g_getLink) return Log("live sync off: it needs Domino Link.dll"), false;
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_qpcScale = 1.0 / (double)f.QuadPart;
    g_started = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HHOOK h = g_started ? SetWindowsHookExA(WH_GETMESSAGE, StartHook, nullptr, uiThread) : nullptr;
    if (!h) return Log("live sync off: no hook (error %lu)", GetLastError()), false;
    do PostThreadMessageA(uiThread, WM_NULL, 0, 0);
    while (WaitForSingleObject(g_started, 200) == WAIT_TIMEOUT);
    UnhookWindowsHookEx(h);
    Log("Domino Live add-on " DOMINO_PLUS_VERSION " %s", live::g_share ? "started" : "has no live sync here");
    return live::g_share != nullptr;
}

// The last of Domino's ports A..P that has notes, 0 = A. For the choice of FL Studio's template. On Domino's UI thread; -1: not yet.
extern "C" __declspec(dllexport) int DominoLiveTopPort() {
    dms::Song song;
    int top = 0;
    if (!live::g_share || !*live::f.app) return -1;
    void* now = *(void**)(*live::f.app + live::f.offSong);
    if (!now || !live::ReadSong(now, song)) return -1;
    for (auto& n : song.notes) top = max(top, (int)n.port);
    return top;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(instance);
    return TRUE;
}
