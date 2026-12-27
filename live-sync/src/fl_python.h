// Runs a few lines of Python in FL Studio, where FL's own script modules (channels, patterns, ...) are.
//
// FL's Python is already in the process, and the window thread already holds its lock. The modules only exist
// in the separate interpreters FL makes for running MIDI scripts (Domino Link is one), so one of those is
// borrowed for the moment of the call. No MIDI script running = nothing to borrow.
#pragma once
#include <windows.h>
#include <string>

namespace py {

static HMODULE Library() {
    static HMODULE m = nullptr;
    for (int v = 9; !m && v < 30; v++) {
        wchar_t name[32];
        swprintf_s(name, L"python3%d.dll", v);
        m = GetModuleHandleW(name);
    }
    return m;
}
template <class T> static bool Get(T& f, const char* name) { return f || (f = (T)GetProcAddress(Library(), name)) != nullptr; }

static struct {
    void* (*PyInterpreterState_Head)();
    void* (*PyInterpreterState_Next)(void*);
    void* (*PyInterpreterState_ThreadHead)(void*);
    void* (*PyThreadState_Swap)(void*);
    void* (*Unchecked)();
    void* (*PyDict_New)();
    int (*PyDict_SetItemString)(void*, const char*, void*);
    void* (*PyDict_GetItemString)(void*, const char*);
    void* (*PyRun_String)(const char*, int, void*, void*);
    const char* (*PyUnicode_AsUTF8)(void*);
    void* (*PyImport_AddModule)(const char*);
    void (*PyErr_Clear)();
    void (*Py_DecRef)(void*);
} f;

static bool Ready() {
    if (!Library()) return false;
#define PY_GET(n) Get(f.n, #n)
    return PY_GET(PyInterpreterState_Head) && PY_GET(PyInterpreterState_Next) && PY_GET(PyInterpreterState_ThreadHead) &&
           PY_GET(PyThreadState_Swap) && PY_GET(PyDict_New) && PY_GET(PyDict_SetItemString) && PY_GET(PyDict_GetItemString) &&
           PY_GET(PyRun_String) && PY_GET(PyUnicode_AsUTF8) && PY_GET(PyImport_AddModule) && PY_GET(PyErr_Clear) && PY_GET(Py_DecRef) &&
           (Get(f.Unchecked, "_PyThreadState_UncheckedGet") || Get(f.Unchecked, "PyThreadState_GetUnchecked"));
#undef PY_GET
}

// The code can call say(...): the words come back in out, one line per call. false = the code failed.
static bool RunIn(void* interpreter, const std::string& code, std::string& out) {
    void* thread = f.PyInterpreterState_ThreadHead(interpreter);
    if (!thread) return false;
    void* before = f.PyThreadState_Swap(thread);
    void* g = f.PyDict_New();
    f.PyDict_SetItemString(g, "__builtins__", f.PyImport_AddModule("builtins"));
    const int file = 257;   // Py_file_input
    std::string all = "_o = []\ndef say(*a): _o.append(' '.join(str(x).replace('\\n', ' ') for x in a))\n" + code + "\n_o = '\\n'.join(_o)\n";
    void* r = f.PyRun_String(all.c_str(), file, g, g);
    if (r) {
        f.Py_DecRef(r);
        void* o = f.PyDict_GetItemString(g, "_o");
        const char* t = o ? f.PyUnicode_AsUTF8(o) : nullptr;
        out = t ? t : "";
    } else {
        f.PyErr_Clear();
    }
    f.Py_DecRef(g);
    f.PyThreadState_Swap(before);
    return r != nullptr;
}

// Not every script will do: when FL can't open a MIDI input (another program has that keyboard), the script for it
// stays blocked for good, "Operation unsafe at current time", for everything that changes the project. So one is
// taken that may choose the pattern that is chosen anyway. Until there is one, any can be asked for information.
static bool Run(const std::string& code, std::string& out) {
    static void* good = nullptr;
    if (!Ready() || !f.Unchecked()) return false;
    bool there = false;                            // FL may have closed the script it belonged to
    for (void* i = f.PyInterpreterState_Head(); i; i = f.PyInterpreterState_Next(i)) there |= i == good;
    if (!there) good = nullptr;
    void* asks = nullptr;
    std::string none;
    for (void* i = f.PyInterpreterState_Head(); i && !good; i = f.PyInterpreterState_Next(i)) {
        if (!RunIn(i, "import channels, patterns, mixer, transport, general, ui\nchannels.channelCount(1)", none)) continue;
        if (!asks) asks = i;
        if (RunIn(i, "import patterns\npatterns.jumpToPattern(patterns.patternNumber())", none)) good = i;
    }
    if (!good) return asks && RunIn(asks, code, out);
    if (RunIn(good, code, out)) return true;
    good = nullptr;                                // look again next time
    return false;
}

}  // namespace py
