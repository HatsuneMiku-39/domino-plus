// The settings in the "Domino+" menu in Domino's menu bar. Dominos up to 1.00 hide it inside of a plugin window: there the
// plugin (fl-plugin, live-sync) shows them in a menu of its own.
//
// The add-on notes the settings on Domino's main window, so the plugin can read them without waiting for Domino,
// and takes changes from the plugin as a posted message.
#pragma once
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

namespace linkmenu {
static const wchar_t* const kProp = L"DominoLinkSettings";      // on Domino's window: the settings
static const wchar_t* const kShownProp = L"DominoLinkMenuInPlugin";   // from the plugin: old Dominos hide the menu
static const wchar_t* const kOwnProp = L"DominoPlusMenu";       // on Domino's window: it always shows the menu itself
static const wchar_t* const kMessage = L"DominoLinkSetSettings";      // to Domino's window, wParam: the new settings
static const int kPreferences = 32793;             // Domino's own command
enum { ID_FIRST = 0x7E80, ID_PREROLL = ID_FIRST, ID_OFFSET = 0x7EA0, ID_TEMPO = 0x7EB0, ID_VALUES, ID_THIS_DOMINO,
       ID_CONNECT, ID_DISCONNECT, ID_LIVE_SEND, ID_LIVE_DOMINO, ID_LIVE_FL, ID_LAUNCH_FL,
       ID_PROJECT, ID_TEMPLATE = ID_PROJECT + 3, ID_LAST = 0x7EBF,
       ID_CATCHER = 0x7EA8, ID_CATCHER_FL, ID_CATCHER_FRONT, ID_PLAYING, ID_CATCHER_NOW,
       ID_LINK_TEMPLATE,                           // two of them
       ID_LOOP = 0x7E90, ID_FL_FILES };            // these open our page in the Preferences, like ID_VALUES
static const wchar_t* const kPlaying = L"Show &instrument and selected channel";

struct Values {
    int amount, unit;      // pre-roll; unit 0 = 16th notes, 1 = beats
    int offset;            // recording offset in ms
    bool tempo, preroll;   // send the tempo; pre-roll works in this Domino
    bool catcher, catcherFl, catcherFront;   // the FL script selects the catcher when Domino starts, when FL starts, while the
                                             // user works in Domino
    bool playing;          // show the selected track's instrument and FL's selected channel in the menu bar
};
static const struct { int amount, unit; const wchar_t* text; } kPrerolls[] = {
    {0, 1, L"Off"}, {1, 1, L"1 beat"}, {2, 1, L"2 beats"}, {4, 1, L"4 beats"}, {8, 1, L"8 beats"}};
static const struct { int ms; const wchar_t* text; } kOffsets[] = {
    {0, L"0 ms"}, {50, L"50 ms (FL 21)"}};

inline UINT_PTR Pack(const Values& v) {
    return 1u << 30 | v.amount | v.unit << 7 | (UINT)v.tempo << 8 | (UINT)v.preroll << 9 | v.offset << 10 | (UINT)!v.catcher << 20 |
           (UINT)!v.catcherFl << 21 | (UINT)!v.catcherFront << 22 | (UINT)!v.playing << 23;
}
inline bool Unpack(UINT_PTR n, Values* v) {
    *v = {(int)(n & 127), (int)(n >> 7 & 1), (int)(n >> 10 & 1023), (n >> 8 & 1) != 0, (n >> 9 & 1) != 0, !(n >> 20 & 1),
          !(n >> 21 & 1), !(n >> 22 & 1), !(n >> 23 & 1)};
    return (n >> 30 & 1) != 0;
}

inline void AppendPreroll(HMENU m, const Values& v) {
    wchar_t text[64];
    HMENU pre = CreatePopupMenu();
    bool known = false;
    for (int i = 0; i < _countof(kPrerolls); i++) {
        bool on = v.amount == kPrerolls[i].amount && (!v.amount || v.unit == kPrerolls[i].unit);
        AppendMenuW(pre, MF_STRING, ID_PREROLL + i, kPrerolls[i].text);
        if (on) CheckMenuRadioItem(pre, i, i, i, MF_BYPOSITION);
        known = known || on;
    }
    if (!known) {                                  // set in the Preferences
        swprintf_s(text, v.unit ? L"%d beats" : L"%d 16th notes", v.amount);
        AppendMenuW(pre, MF_STRING | MF_GRAYED | MF_CHECKED, 0, text);
    }
    AppendMenuW(pre, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(pre, MF_STRING, ID_VALUES, L"Other...");
    AppendMenuW(m, MF_POPUP | MF_STRING | (v.preroll ? 0 : MF_GRAYED), (UINT_PTR)pre, L"&Pre-roll");
}
inline void AppendFlSettings(HMENU m, const Values& v) {   // only the Domino Link script in FL Studio understands these
    wchar_t text[64];
    HMENU off = CreatePopupMenu();
    bool known = false;
    AppendMenuW(m, MF_STRING | (v.tempo ? MF_CHECKED : 0), ID_TEMPO, L"Send &tempo");
    for (int i = 0; i < _countof(kOffsets); i++) {
        AppendMenuW(off, MF_STRING, ID_OFFSET + i, kOffsets[i].text);
        if (v.offset == kOffsets[i].ms) CheckMenuRadioItem(off, i, i, i, MF_BYPOSITION), known = true;
    }
    if (!known) {
        swprintf_s(text, L"%d ms", v.offset);
        AppendMenuW(off, MF_STRING | MF_GRAYED | MF_CHECKED, 0, text);
    }
    AppendMenuW(off, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(off, MF_STRING, ID_VALUES, L"Other...");
    AppendMenuW(m, MF_POPUP | MF_STRING, (UINT_PTR)off, L"Recording &offset");
}

inline bool Change(UINT id, Values* v) {           // true: the command changed a setting
    if (id >= ID_PREROLL && id < ID_PREROLL + _countof(kPrerolls)) {
        v->amount = kPrerolls[id - ID_PREROLL].amount;
        if (v->amount) v->unit = kPrerolls[id - ID_PREROLL].unit;
    } else if (id >= ID_OFFSET && id < ID_OFFSET + _countof(kOffsets)) {
        v->offset = kOffsets[id - ID_OFFSET].ms;
    } else if (id == ID_TEMPO) {
        v->tempo = !v->tempo;
    } else if (id == ID_CATCHER) {
        v->catcher = !v->catcher;
    } else if (id == ID_CATCHER_FL) {
        v->catcherFl = !v->catcherFl;
    } else if (id == ID_CATCHER_FRONT) {
        v->catcherFront = !v->catcherFront;
    } else if (id == ID_PLAYING) {
        v->playing = !v->playing;
    } else {
        return false;
    }
    return true;
}
}  // namespace linkmenu
