// Test builds only (cl /DDOMINO_LINK_TEST): Domino and the add-on get pretend MIDI outputs "1".."16" and
// "SysEx" instead of the real ones, and everything sent is written to the file %DOMINO_LINK_MIDILOG%,
// one message a line: milliseconds, port, bytes in hex. So a test makes no sound and reaches no other program.
#pragma once
namespace fake {
static CRITICAL_SECTION lock;
static FILE* file = nullptr;
static double scale = 0;
static const UINT kPorts = 17;
static UINT Port(UINT_PTR x) { return (UINT)(x >= 0x1000 ? x - 0x1000 : x); }   // from a handle or a number

static void Write(HMIDIOUT h, const BYTE* data, DWORD size) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    if (!file) return;
    EnterCriticalSection(&lock);
    fprintf(file, "%.3f %u", t.QuadPart * scale, Port((UINT_PTR)h) + 1);
    for (DWORD i = 0; i < size; i++) fprintf(file, " %02x", data[i]);
    fputc('\n', file);
    fflush(file);
    LeaveCriticalSection(&lock);
}
static UINT WINAPI GetNumDevs() { return kPorts; }
static MMRESULT WINAPI GetDevCapsA(UINT_PTR dev, LPMIDIOUTCAPSA caps, UINT size) {
    if (Port(dev) >= kPorts) return MMSYSERR_BADDEVICEID;
    MIDIOUTCAPSA c = {};
    if (Port(dev) == kPorts - 1) strcpy_s(c.szPname, "SysEx");
    else sprintf_s(c.szPname, "%u", Port(dev) + 1);
    c.wTechnology = MOD_MIDIPORT;
    c.wChannelMask = 0xFFFF;
    memcpy(caps, &c, size < sizeof c ? size : sizeof c);
    return MMSYSERR_NOERROR;
}
static MMRESULT WINAPI Open(LPHMIDIOUT out, UINT dev, DWORD_PTR, DWORD_PTR, DWORD) {
    if (dev >= kPorts) return MMSYSERR_BADDEVICEID;
    *out = (HMIDIOUT)(UINT_PTR)(0x1000 + dev);
    return MMSYSERR_NOERROR;
}
static MMRESULT WINAPI Close(HMIDIOUT) { return MMSYSERR_NOERROR; }
static MMRESULT WINAPI Reset(HMIDIOUT) { return MMSYSERR_NOERROR; }
static MMRESULT WINAPI SetVolume(HMIDIOUT, DWORD) { return MMSYSERR_NOERROR; }
static MMRESULT WINAPI GetVolume(HMIDIOUT, LPDWORD v) { *v = 0xFFFFFFFF; return MMSYSERR_NOERROR; }
static MMRESULT WINAPI GetID(HMIDIOUT h, LPUINT id) { *id = Port((UINT_PTR)h); return MMSYSERR_NOERROR; }
static MMRESULT WINAPI Prepare(HMIDIOUT, LPMIDIHDR h, UINT) { h->dwFlags |= MHDR_PREPARED; return MMSYSERR_NOERROR; }
static MMRESULT WINAPI Unprepare(HMIDIOUT, LPMIDIHDR h, UINT) { h->dwFlags &= ~MHDR_PREPARED; return MMSYSERR_NOERROR; }
static MMRESULT WINAPI LongMsg(HMIDIOUT h, LPMIDIHDR d, UINT) {
    Write(h, (BYTE*)d->lpData, d->dwBufferLength);
    d->dwFlags |= MHDR_DONE;
    return MMSYSERR_NOERROR;
}
static MMRESULT WINAPI ShortMsg(HMIDIOUT h, DWORD msg) {
    BYTE s = (BYTE)msg;
    DWORD n = s >= 0xF4 ? 1 : s == 0xF1 || s == 0xF3 || (s & 0xE0) == 0xC0 ? 2 : 3;
    Write(h, (BYTE*)&msg, n);
    return MMSYSERR_NOERROR;
}
static void Install(void* (*patch)(const char*, const char*, void*)) {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    scale = 1000.0 / (double)f.QuadPart;
    InitializeCriticalSection(&lock);
    char path[MAX_PATH] = "";
    GetEnvironmentVariableA("DOMINO_LINK_MIDILOG", path, MAX_PATH);
    if (path[0]) file = _fsopen(path, "w", _SH_DENYNO);
    const struct { const char* name; void* to; } all[] = {
        {"midiOutGetNumDevs", (void*)GetNumDevs}, {"midiOutGetDevCapsA", (void*)GetDevCapsA}, {"midiOutOpen", (void*)Open},
        {"midiOutClose", (void*)Close}, {"midiOutReset", (void*)Reset}, {"midiOutSetVolume", (void*)SetVolume},
        {"midiOutGetVolume", (void*)GetVolume}, {"midiOutGetID", (void*)GetID}, {"midiOutPrepareHeader", (void*)Prepare},
        {"midiOutUnprepareHeader", (void*)Unprepare}, {"midiOutLongMsg", (void*)LongMsg}, {"midiOutShortMsg", (void*)ShortMsg}};
    for (auto& a : all) patch("WINMM.dll", a.name, a.to);
}
}  // namespace fake
#undef midiOutGetDevCaps
#define midiOutGetNumDevs fake::GetNumDevs
#define midiOutGetDevCapsA fake::GetDevCapsA
#define midiOutPrepareHeader fake::Prepare
#define midiOutUnprepareHeader fake::Unprepare
#define midiOutLongMsg fake::LongMsg
#define midiOutClose fake::Close
