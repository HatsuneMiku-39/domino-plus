// What the loader and both add-ons need to work inside Domino. Nothing here changes a file of Domino's:
// PatchImport only changes the running program's memory.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DOMINO_PLUS_VERSION "1.10"

// ---------------------------------------------------------------------------------- logging --
static void Log(const char* fmt, ...) {
    char path[MAX_PATH];
    DWORD n = GetTempPathA(MAX_PATH, path);
    if (!n || n > MAX_PATH - 20) return;
    strcat_s(path, "DominoLink.log");
    FILE* f = nullptr;
    if (fopen_s(&f, path, "a") || !f) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d [%lu] ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
            GetCurrentProcessId());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

// ------------------------------------------------------------------------- Domino's program --
static bool FindSection(BYTE* base, const char* name, BYTE** start, size_t* size) {
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if (strncmp((const char*)sec->Name, name, 8) == 0) {
            *start = base + sec->VirtualAddress;
            *size = sec->Misc.VirtualSize;
            return true;
        }
    }
    return false;
}

static int HexDigit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static bool Bytes(const BYTE* p, const char* hex) {   // "48 83 EC 38" (".." = any byte)
    for (const char* h = hex; *h;) {
        while (*h == ' ') h++;
        if (!*h) break;
        if (h[0] != '.' && HexDigit(h[0]) * 16 + HexDigit(h[1]) != *p) return false;
        h += 2;
        p++;
    }
    return true;
}

static bool InImage(const void* p) {
    BYTE* base = (BYTE*)GetModuleHandleA(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    return (BYTE*)p >= base && (BYTE*)p < base + nt->OptionalHeader.SizeOfImage;
}

// Where Domino.exe keeps the address of dll!func, a function it uses.
static void** ImportSlot(const char* dll, const char* func) {
    BYTE* base = (BYTE*)GetModuleHandleA(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return nullptr;
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; imp++) {
        if (_stricmp((const char*)(base + imp->Name), dll) != 0) continue;
        auto names = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto slots = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto ibn = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (strcmp((const char*)ibn->Name, func) != 0) continue;
            if (InImage((void*)slots->u1.Function)) return nullptr;   // not filled in by Windows yet
            return (void**)&slots->u1.Function;
        }
    }
    return nullptr;
}

// Point Domino.exe's import of dll!func at hook; returns the function that was there.
static void* PatchImport(const char* dll, const char* func, void* hook) {
    void** slot = ImportSlot(dll, func);
    DWORD old;
    if (!slot || !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return nullptr;
    void* orig = InterlockedExchangePointer(slot, hook);
    VirtualProtect(slot, sizeof(void*), old, &old);
    return orig;
}

// The colours of an open menu and of the menu bar. lit: under the mouse. Also for "Domino Size.dll", which draws larger menus.
struct MenuColors { COLORREF back, text, lit, grey, line, bar, barText, barLit, barGrey; };

// "Domino Size.dll" makes Domino larger. The other add-ons then work in Domino's normal size, too.
static void UseDominoSize(HMODULE self) {
    HMODULE m = GetModuleHandleA("Domino Size.dll");
    auto adopt = m ? (void (*)(HMODULE))GetProcAddress(m, "DominoSizeAdopt") : nullptr;
    if (adopt) adopt(self);
}

// ------------------------------------------------------------- what Domino Link tells Domino Live --
// "Domino Link.dll" exports DominoLinkGet for it. Domino Link itself knows nothing about live sync.
struct DominoLinkApi {
    bool ok;                                       // it knows this Domino: the offsets below are right
    int offPlaying, offPlayhead, offSong;          // in Domino's main object
    HWND window;                                   // Domino's main window, also when it is inside a plugin
    const char* iniDir;                            // Domino's settings of this Windows user
    void (*send)(const BYTE* sysex, DWORD size);   // to the port of Domino's time code, as soon as it is open
};
typedef const DominoLinkApi* (*DominoLinkGetFn)();
