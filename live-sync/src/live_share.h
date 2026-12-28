// The memory Domino (the add-on) and FL Studio (the Domino Live plugin) share: "Local\DominoLinkLive-<pid>",
// with the process id of Domino. The add-on makes it; it only fills it while a plugin says it is there.
#pragma once
#include <windows.h>
#include "dms.h"

static const LONG kLiveMagic = 0x32564C44;          // "DLV2"
static const uint32_t kLiveMaxNotes = 1000000;
static const uint32_t kLiveMaxEdits = 200000;
static const DWORD kLiveTimeout = 1500;             // ms without a sign of life = the other side is gone

struct LiveEdit { LiveNote note; int32_t add; };    // add: 1 = put it in, 0 = take it out
enum { LIVE_DONE = 1, LIVE_LATER, LIVE_NO_TRACK, LIVE_FAILED };   // LATER: the song was changed meanwhile, look again

struct LiveShare {
    LONG magic;
    // written by Domino
    volatile LONG lock;                             // odd while Domino writes the notes
    volatile LONG version;                          // +1 with every change
    volatile LONG song;                             // +1 when another song is opened
    volatile LONG failed;                           // Domino's song can't be read
    volatile LONG answered;                         // the last request below that was answered
    int32_t ppq;
    uint32_t noteCount;                             // more than kLiveMaxNotes: too many, none are given
    char path[260];                                 // the song's file ("noname.dms" when it was never saved)
    volatile LONG running;                          // 1 = Domino plays, 2 = it plays only one track, 0 = stopped
    volatile LONG run;                              // +1 when it starts, and when it jumps while playing
    volatile LONG runTick;                          // where to
    volatile LONG loopStart, loopEnd;               // the loop it plays, 0 and 0 = none
    volatile LONG pos;                              // where it is now
    volatile LONG edited;                           // the last edits below that were answered,
    volatile LONG editResult, editPart;             // how it went, and the channel it failed with
    // written by FL Studio
    volatile LONGLONG alive;                        // GetTickCount64() of the plugin's last sign of life
    volatile LONG request;                          // +1 when a plugin connects: read the song now
    volatile LONG follow;                           // FL starts, jumps and stops together with Domino
    volatile LONG playing;                          // FL plays its song
    volatile LONG parts[8];                         // port * 16 + channel: FL has this channel's notes and plays
                                                    // them, so Domino doesn't send them as well
    volatile LONG edit;                             // +1 when there are changes from FL to make in Domino,
    volatile LONG editVersion;                      // worked out with this version of the notes
    volatile LONG editCount;
    LiveEdit edits[kLiveMaxEdits];
    LiveNote notes[1];
};
static const size_t kLiveBytes = sizeof(LiveShare) + sizeof(LiveNote) * kLiveMaxNotes;

// Which channels Domino has tracks for and their names, by port * 16 + channel, "" = no name. Its own memory, so that older halves still fit.
struct LiveTracks {
    LONG magic;
    volatile LONG lock;                             // odd while Domino writes
    volatile LONG version;                          // +1 with every change
    BYTE there[256];
    wchar_t names[256][48];
};
inline void LiveTracksName(wchar_t (&name)[64], DWORD pid) { swprintf_s(name, L"Local\\DominoLinkTracks-%lu", pid); }

static void LiveName(wchar_t (&name)[64], DWORD pid) { swprintf_s(name, L"Local\\DominoLinkLive-%lu", pid); }
// Domino's loader waits for this event and only then loads its half of live sync. Domino Link sets it when Domino connects.
inline void LiveStartName(wchar_t (&name)[64], DWORD pid) { swprintf_s(name, L"Local\\DominoLiveConnect-%lu", pid); }
// Dominos up to 1.00 have no Connect. There the plugin sets it.
static void OldLiveStartName(wchar_t (&name)[64], DWORD pid) { swprintf_s(name, L"Local\\DominoLiveStart-%lu", pid); }
