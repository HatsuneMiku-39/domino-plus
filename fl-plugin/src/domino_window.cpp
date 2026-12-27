// Domino Window: a VST2 plugin (x64) that shows the Domino MIDI editor inside FL Studio's plugin window.
//
// It makes no sound and handles no MIDI: Domino keeps talking to FL through loopMIDI and the Domino Link
// script, exactly as when it has its own window. The plugin only borrows Domino's window:
//   * plugin window opens   -> a running Domino is put into it; if none runs, Domino is started
//   * plugin window closes  -> Domino goes back to the desktop (minimized), and keeps running
//   * plugin is removed     -> Domino goes back to the desktop
// So unsaved work always stays in a running Domino. The plugin never closes Domino.
// If FL Studio crashes, Windows destroys everything in FL's windows and Domino ends too. The Domino Link
// add-on (Domino Link.dll) then has Domino save its auto backup first; if it can't, because the
// add-on is older or Domino's auto backup is off, the plugin shows a warning.
// Its Domino+ menu has the plugin's commands and the settings of the add-on (link_menu.h).
//
// Where Domino.exe is: %DOMINO_LINK_EXE% (for tests), else HKCU\Software\Domino Link "DominoExe", else the
// one next to the plugin (..\domino\Domino.exe, as in the download), else the plugin asks. It is set by "Choose Domino...", by the add-on's option in Domino's Preferences, and by the
// first Domino that is shown. A Domino that is already running is used even if it is another one.
//
// The few VST2 structures and numbers needed are declared here; no SDK is used.
// The window itself is in domino_view.h.
#include "domino_view.h"

// -------------------------------------------------------------------------------- VST2 interface --
struct AEffect;
typedef intptr_t (*HostCallback)(AEffect*, int32_t op, int32_t index, intptr_t value, void* ptr, float opt);
struct AEffect {
    int32_t magic;   // 'VstP'
    intptr_t (*dispatcher)(AEffect*, int32_t op, int32_t index, intptr_t value, void* ptr, float opt);
    void (*process)(AEffect*, float**, float**, int32_t);
    void (*setParameter)(AEffect*, int32_t, float);
    float (*getParameter)(AEffect*, int32_t);
    int32_t numPrograms, numParams, numInputs, numOutputs, flags;
    intptr_t reserved1, reserved2;
    int32_t initialDelay, realQualities, offQualities;
    float ioRatio;
    void* object;
    void* user;
    int32_t uniqueID, version;
    void (*processReplacing)(AEffect*, float**, float**, int32_t);
    void (*processDoubleReplacing)(AEffect*, double**, double**, int32_t);
    char future[56];
};
struct ERect { int16_t top, left, bottom, right; };
enum { kFlagEditor = 1, kFlagReplacing = 1 << 4, kFlagChunks = 1 << 5, kFlagSynth = 1 << 8, kFlagSilentWhenStopped = 1 << 9 };
enum {
    effOpen = 0, effClose = 1, effEditGetRect = 13, effEditOpen = 14, effEditClose = 15, effGetChunk = 23, effSetChunk = 24,
    effGetPlugCategory = 35, effGetEffectName = 45, effGetVendorString = 47, effGetProductString = 48,
    effGetVendorVersion = 49, effCanDo = 51, effGetVstVersion = 58
};
enum { hostSizeWindow = 15 };

// ----------------------------------------------------------------------------------------- plugin --
struct Vst {
    AEffect fx = {};
    HostCallback host = nullptr;
    ERect rect = {};
    char chunk[64] = "";
    Plugin view;
};

static bool SizeWindow(Plugin* p, int w, int h) {
    Vst* v = (Vst*)p->owner;
    return v->host(&v->fx, hostSizeWindow, w, h, nullptr, 0) != 0;
}

// ------------------------------------------------------------------------------------ VST2 calls --
static intptr_t Dispatcher(AEffect* fx, int32_t op, int32_t, intptr_t value, void* ptr, float) {
    Vst* v = (Vst*)fx->object;
    Plugin* p = &v->view;
    switch (op) {
    case effClose:
        FreeView(p);
        delete v;
        return 1;
    case effEditGetRect:
        v->rect = {0, 0, (int16_t)p->h, (int16_t)p->w};
        *(ERect**)ptr = &v->rect;
        return 1;
    case effEditOpen: return OpenView(p, (HWND)ptr);
    case effEditClose: CloseView(p); return 1;
    case effGetChunk:
        sprintf_s(v->chunk, "DominoWindow 1 %d %d", p->w, p->h);
        *(void**)ptr = v->chunk;
        return (intptr_t)strlen(v->chunk) + 1;
    case effSetChunk: {
        char text[64] = "";
        int w, h;
        if (value <= 0 || !ptr) return 0;
        memcpy(text, ptr, value < 63 ? (size_t)value : 63);
        if (sscanf_s(text, "DominoWindow 1 %d %d", &w, &h) == 2 && w >= kMinW && h >= kMinH && w <= 8000 && h <= 8000) {
            p->w = w;
            p->h = h;
        }
        return 1;
    }
    case effGetPlugCategory: return 2;   // instrument
    case effGetEffectName:
    case effGetProductString: strcpy_s((char*)ptr, 32, "Domino Window"); return 1;
    case effGetVendorString: strcpy_s((char*)ptr, 32, "Domino Link"); return 1;
    case effGetVendorVersion: return 120;
    case effGetVstVersion: return 2400;
    }
    return 0;
}

static void Silence(AEffect* fx, float**, float** out, int32_t frames) {
    for (int c = 0; c < fx->numOutputs; c++) memset(out[c], 0, frames * sizeof(float));
}
static void NoSetParameter(AEffect*, int32_t, float) {}
static float NoGetParameter(AEffect*, int32_t) { return 0; }

extern "C" __declspec(dllexport) AEffect* VSTPluginMain(HostCallback host) {
    if (!host) return nullptr;
    Vst* v = new Vst;
    v->host = host;
    v->view.owner = v;
    v->view.sizeWindow = SizeWindow;
    AEffect& f = v->fx;
    f.magic = 0x56737450;   // 'VstP'
    f.dispatcher = Dispatcher;
    f.process = Silence;
    f.processReplacing = Silence;
    f.setParameter = NoSetParameter;
    f.getParameter = NoGetParameter;
    f.numOutputs = 2;
    f.flags = kFlagEditor | kFlagReplacing | kFlagChunks | kFlagSynth | kFlagSilentWhenStopped;
    f.ioRatio = 1;
    f.object = v;
    f.uniqueID = 0x446D6E57;   // 'DmnW'
    f.version = 120;
    return &f;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}
