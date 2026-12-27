// The parts of FL Studio's native plugin interface that Domino Live needs, declared here; no SDK is used.
#pragma once
#include <windows.h>
#include <objidl.h>
#include <stdint.h>

#pragma pack(push, 4)
struct FlPlugInfo {
    int sdkVersion;
    const char *longName, *shortName;
    int flags, numParams, defPoly, numOutCtrls, numOutVoices;
    int reserved[30];
};
#pragma pack(pop)
enum { FPF_WantNewTick = 1 << 5, FPF_NewVoiceParams = 1 << 21, FPF_CantSmartDisable = 1 << 23 };
enum { FPD_ShowEditor = 0, FPD_SetPlaying = 12 };                      // FL to plugin
enum { FHD_EditorResized = 2, FHD_WantIdle = 13, FHD_LocateDataFile = 14, FHD_AddNotesToPR = 17 };   // plugin to FL

#pragma pack(push, 1)
struct FlNote { int position, length; float pan, volume; short key, color; int finePitch; float cutoff, resonance; };   // volume: 0..1
#pragma pack(pop)
struct FlNotes {
    int target;         // 1 = piano roll
    int flags;          // 1 = empty it first
    int pattern;        // 1..999
    int channel;        // FL ignores it: an effect writes to the selected channel
    int count;
    FlNote notes[1];
};

struct FlHost {
    virtual intptr_t Dispatcher(intptr_t tag, intptr_t id, intptr_t index, intptr_t value) = 0;
    // more follow that aren't needed here
};

struct FlPlugin {
    intptr_t hostTag = 0;
    FlPlugInfo* info = nullptr;
    HWND editor = nullptr;
    BOOL mono = FALSE;
    int reserved[32] = {};
    virtual void DestroyObject() = 0;
    virtual intptr_t Dispatcher(intptr_t id, intptr_t index, intptr_t value) = 0;
    virtual void Idle() = 0;
    virtual void SaveRestoreState(IStream* stream, BOOL save) = 0;
    virtual void GetName(int section, int index, int value, char* name) = 0;
    virtual int ProcessEvent(int id, int value, int flags) = 0;
    virtual int ProcessParam(int index, int value, int flags) = 0;
    virtual void EffRender(void* in, void* out, int frames) = 0;       // stereo, 32 bit float
    virtual void GenRender(void* out, int& frames) = 0;
    virtual intptr_t TriggerVoice(void*, intptr_t) = 0;
    virtual void VoiceRelease(intptr_t) = 0;
    virtual void VoiceKill(intptr_t) = 0;
    virtual int VoiceProcessEvent(intptr_t, int, int, int) = 0;
    virtual int VoiceRender(intptr_t, void*, int&) = 0;
    virtual void NewTick() = 0;
    virtual void MidiTick() = 0;
    virtual void MidiIn(int&) = 0;
    virtual void MsgIn(intptr_t) = 0;
    virtual int OutVoiceProcessEvent(intptr_t, int, int, int) = 0;
    virtual void OutVoiceKill(intptr_t) = 0;
    virtual ~FlPlugin() {}
};
