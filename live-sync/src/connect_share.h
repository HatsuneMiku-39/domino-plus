// "Connect Domino Live" in Domino's Domino+ menu: what Domino (Domino Link) and the Domino Live plugin in FL Studio tell
// each other about it. Without a connection there is only this small memory, and "Domino Live.dll" isn't even loaded.
#pragma once
#include <windows.h>

static const LONG kConnectMagic = 0x31435044;       // "DPC1"
static const DWORD kConnectTimeout = 3000;          // ms without a sign of life = no plugin
static const wchar_t* const kConnectMessage = L"DominoPlusConnect";   // to Domino's window: "ask" has changed
enum { CONNECT_WAIT, CONNECT_OK, CONNECT_WRONG };   // the dot: grey, green, red
enum { CONNECT_USE_SONG = 1, CONNECT_BOTH = 2 };    // choices: Use this song | Use Domino's, Use FL's
enum { CONNECT_SEND = 1, CONNECT_DOMINO, CONNECT_FL };   // commandId. SEND is also Use this song

// "Local\DominoPlusConnect-<process id>": every Domino that has the Connect command makes one
struct ConnectShare {
    LONG magic;
    // written by Domino
    volatile LONG clicked;                          // someone clicked Connect: the song may go into a new project
    volatile LONG command, commandId;               // +1 with every command from the menu
    // written by FL Studio
    volatile LONG ask;                              // +1 when Domino was opened inside FL: connect, please
    volatile LONGLONG alive;                        // GetTickCount64() of the plugin's last sign of life
    volatile LONG lock;                             // odd while the plugin writes the rest
    LONG state, choices;
    wchar_t text[400];
};

// "Local\DominoPlusConnected": the process id of the one Domino that is connected, 0 = none. The last click counts.
static const wchar_t* ConnectedName() {
#if defined(DOMINO_LINK_TEST) || defined(DOMINO_LIVE_TEST)
    static wchar_t test[64];                        // away from the Dominos that are really used
    if (GetEnvironmentVariableW(L"DOMINO_CONNECT_TEST", test, 64)) return test;
#endif
    return L"Local\\DominoPlusConnected";
}

static void ConnectName(wchar_t (&name)[64], DWORD pid) { swprintf_s(name, L"Local\\DominoPlusConnect-%lu", pid); }
