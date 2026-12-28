// The functions that write text, for Domino, its controls and our other add-ons: they do the same as before, and the
// letters are remembered (letters.h).
#pragma once
#include <uxtheme.h>

static bool Remembers(HDC dc) {
    void* page;
    POINT at;
    bool plain;
    return PageOf(dc, &page, &at, &plain);
}
static std::wstring Wide(HDC dc, const char* s, int n, const int* dx, std::vector<int>* wide) {   // dx is for each byte
    CHARSETINFO c;
    UINT page = TranslateCharsetInfo((DWORD*)(DWORD_PTR)GetTextCharset(dc), &c, TCI_SRCCHARSET) ? c.ciACP : CP_ACP;
    std::wstring w;
    for (int i = 0; i < n;) {
        int m = i + 1 < n && IsDBCSLeadByteEx(page, (BYTE)s[i]) ? 2 : 1;
        wchar_t out[4];
        int k = MultiByteToWideChar(page, 0, s + i, m, out, 4);
        for (int j = 0; j < k; j++) {
            w += out[j];
            if (dx) wide->push_back(j ? 0 : dx[i] + (m == 2 ? dx[i + 1] : 0));
        }
        i += m;
    }
    return w;
}

struct Where {                                         // some calls go on where the last one ended
    int x, y;
    UINT align;
    Where(HDC dc, int px, int py) : x(px), y(py), align(GetTextAlign(dc)) {
        POINT p;
        if (align != GDI_ERROR && (align & TA_UPDATECP) && GetCurrentPositionEx(dc, &p)) x = p.x, y = p.y;
    }
};
static BOOL WINAPI MyExtTextOutW(HDC dc, int x, int y, UINT options, const RECT* r, LPCWSTR s, UINT n, const int* dx) {
    if (!n || !s || !Remembers(dc)) return ExtTextOutW(dc, x, y, options, r, s, n, dx);
    Where at(dc, x, y);
    BOOL ok = ExtTextOutW(dc, x, y, options, r, s, n, dx);
    Wrote(dc, at.x, at.y, options, r, s, (int)n, dx, at.align, nullptr);
    return ok;
}
static BOOL WINAPI MyExtTextOutA(HDC dc, int x, int y, UINT options, const RECT* r, LPCSTR s, UINT n, const int* dx) {
    if (!n || !s || (options & ETO_GLYPH_INDEX) || !Remembers(dc)) return ExtTextOutA(dc, x, y, options, r, s, n, dx);
    Where at(dc, x, y);
    BOOL ok = ExtTextOutA(dc, x, y, options, r, s, n, dx);
    std::vector<int> wide;
    std::wstring w = Wide(dc, s, (int)n, dx, &wide);
    Wrote(dc, at.x, at.y, options, r, w.c_str(), (int)w.size(), dx ? wide.data() : nullptr, at.align, nullptr);
    return ok;
}
static BOOL WINAPI MyTextOutW(HDC dc, int x, int y, LPCWSTR s, int n) { return n > 0 ? MyExtTextOutW(dc, x, y, 0, nullptr, s, n, nullptr) : TextOutW(dc, x, y, s, n); }
static BOOL WINAPI MyTextOutA(HDC dc, int x, int y, LPCSTR s, int n) { return n > 0 ? MyExtTextOutA(dc, x, y, 0, nullptr, s, n, nullptr) : TextOutA(dc, x, y, s, n); }

// These place the letters themselves. The same call to a recording of Windows' (a metafile) tells where.
struct SmallText { EMR emr; LONG x, y; DWORD count, options, mode; FLOAT sx, sy; };   // EMR_SMALLTEXTOUT, not in Windows' headers
struct Recording {
    HDC dc;
    UINT align = 0;
    POINT at = {0, 0}, moved = {0, 0};
    RECT clip = {-30000, -30000, 30000, 30000};
    std::vector<RECT> saved;
    std::map<DWORD, LOGFONTW> fonts;
    LOGFONTW font = {};
    bool haveFont = false, pairs = false;              // pairs: DrawText wrote it
};
static int CALLBACK Recorded(HDC, HANDLETABLE*, const ENHMETARECORD* e, int, LPARAM lp) {
    auto& r = *(Recording*)lp;
    auto text = [&](int x, int y, UINT options, RECT clip, const wchar_t* s, int n, const int* dx) {
        if (r.align & TA_UPDATECP) x = r.at.x, y = r.at.y;
        RECT all = r.clip;
        if (options & ETO_CLIPPED) IntersectRect(&all, &all, &clip);
        x += r.moved.x, y += r.moved.y;
        OffsetRect(&all, r.moved.x, r.moved.y);
        Wrote(r.dc, x, y, (options & ETO_GLYPH_INDEX) | ETO_CLIPPED, &all, s, n, dx, r.align, r.haveFont ? &r.font : nullptr, r.pairs);
    };
    switch (e->iType) {
        case EMR_SETTEXTALIGN: r.align = e->dParm[0]; break;
        case EMR_MOVETOEX: r.at = {(LONG)e->dParm[0], (LONG)e->dParm[1]}; break;
        case EMR_SAVEDC: r.saved.push_back(r.clip); break;
        case EMR_RESTOREDC: if (!r.saved.empty()) r.clip = r.saved.back(), r.saved.pop_back(); break;
        case EMR_INTERSECTCLIPRECT: IntersectRect(&r.clip, &r.clip, (const RECT*)e->dParm); break;
        case EMR_EXTCREATEFONTINDIRECTW: r.fonts[e->dParm[0]] = *(const LOGFONTW*)&e->dParm[1]; break;
        case EMR_SELECTOBJECT: {
            auto f = r.fonts.find(e->dParm[0]);
            if (f != r.fonts.end()) r.font = f->second, r.haveFont = true;
            break;
        }
        case EMR_EXTTEXTOUTW: {
            auto t = (const EMREXTTEXTOUTW*)e;
            auto base = (const BYTE*)e;
            text(t->emrtext.ptlReference.x, t->emrtext.ptlReference.y, t->emrtext.fOptions, *(const RECT*)&t->emrtext.rcl, (const wchar_t*)(base + t->emrtext.offString),
                 (int)t->emrtext.nChars, t->emrtext.offDx ? (const int*)(base + t->emrtext.offDx) : nullptr);
            break;
        }
        case 108: {
            auto t = (const SmallText*)e;
            auto p = (const BYTE*)(t + 1);
            RECT clip = r.clip;
            if (!(t->options & 0x100)) clip = *(const RECT*)p, p += sizeof(RECT);
            std::wstring s;
            for (DWORD i = 0; i < t->count; i++) s += t->options & 0x200 ? (wchar_t)p[i] : ((const wchar_t*)p)[i];
            text(t->x, t->y, t->options & (ETO_GLYPH_INDEX | ETO_CLIPPED), clip, s.c_str(), (int)s.size(), nullptr);
            break;
        }
    }
    return 1;
}
template <class F> static void Record(HDC dc, F draw, bool pairs = false, POINT moved = {0, 0}) {
    HDC m = CreateEnhMetaFileW(nullptr, nullptr, nullptr, nullptr);
    if (!m) return;
    Recording r;
    r.dc = dc;
    r.moved = moved;
    r.pairs = pairs;
    SelectObject(m, GetCurrentObject(dc, OBJ_FONT));
    SetTextAlign(m, r.align = GetTextAlign(dc));
    SetBkMode(m, TRANSPARENT);
    GetCurrentPositionEx(dc, &r.at);
    MoveToEx(m, r.at.x, r.at.y, nullptr);
    draw(m);
    HENHMETAFILE f = CloseEnhMetaFile(m);
    if (!f) return;
    EnumEnhMetaFile(nullptr, f, (ENHMFENUMPROC)Recorded, &r, nullptr);
    DeleteEnhMetaFile(f);
}

static int WINAPI MyDrawTextW(HDC dc, LPCWSTR s, int n, RECT* r, UINT format) {
    if (!(format & (DT_CALCRECT | DT_MODIFYSTRING)) && s && r && Remembers(dc)) Record(dc, [&](HDC m) { RECT q = *r; DrawTextW(m, s, n, &q, format); }, true);
    return DrawTextW(dc, s, n, r, format);
}
static int WINAPI MyDrawTextA(HDC dc, LPCSTR s, int n, RECT* r, UINT format) {
    if (!(format & (DT_CALCRECT | DT_MODIFYSTRING)) && s && r && Remembers(dc)) Record(dc, [&](HDC m) { RECT q = *r; DrawTextA(m, s, n, &q, format); }, true);
    return DrawTextA(dc, s, n, r, format);
}
static int WINAPI MyDrawTextExW(HDC dc, LPWSTR s, int n, RECT* r, UINT format, DRAWTEXTPARAMS* p) {
    if (!(format & (DT_CALCRECT | DT_MODIFYSTRING)) && s && r && Remembers(dc)) Record(dc, [&](HDC m) { RECT q = *r; DrawTextExW(m, s, n, &q, format, p); }, true);
    return DrawTextExW(dc, s, n, r, format, p);
}
static int WINAPI MyDrawTextExA(HDC dc, LPSTR s, int n, RECT* r, UINT format, DRAWTEXTPARAMS* p) {
    if (!(format & (DT_CALCRECT | DT_MODIFYSTRING)) && s && r && Remembers(dc)) Record(dc, [&](HDC m) { RECT q = *r; DrawTextExA(m, s, n, &q, format, p); }, true);
    return DrawTextExA(dc, s, n, r, format, p);
}
static LONG WINAPI MyTabbedTextOutW(HDC dc, int x, int y, LPCWSTR s, int n, int tabs, const int* at, int origin) {
    if (s && Remembers(dc)) Record(dc, [&](HDC m) { TabbedTextOutW(m, x, y, s, n, tabs, at, origin); });
    return TabbedTextOutW(dc, x, y, s, n, tabs, at, origin);
}
static LONG WINAPI MyTabbedTextOutA(HDC dc, int x, int y, LPCSTR s, int n, int tabs, const int* at, int origin) {
    if (s && Remembers(dc)) Record(dc, [&](HDC m) { TabbedTextOutA(m, x, y, s, n, tabs, at, origin); });
    return TabbedTextOutA(dc, x, y, s, n, tabs, at, origin);
}
// Greyed-out text of a control: Windows has it drawn by the control and shows that twice, first a light one a dot further.
static void Grey(HDC dc, DRAWSTATEPROC f, LPARAM what, WPARAM n, int x, int y, int w, int h, UINT flags) {
    HMODULE m;
    char name[MAX_PATH] = "";
    if ((flags & 15) != DST_COMPLEX || !(flags & DSS_DISABLED) || !f || !Remembers(dc)) return;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)f, &m)) return;
    if (!GetModuleFileNameA(m, name, MAX_PATH - 1) || !StrStrIA(name, "comctl32")) return;
    for (int more = 1; more >= 0; more--) Record(dc, [&](HDC to) { f(to, what, n, w, h); }, true, {x + more, y + more});
}
static BOOL WINAPI MyDrawStateW(HDC dc, HBRUSH b, DRAWSTATEPROC f, LPARAM what, WPARAM n, int x, int y, int w, int h, UINT flags) {
    Grey(dc, f, what, n, x, y, w, h, flags);
    return DrawStateW(dc, b, f, what, n, x, y, w, h, flags);
}

// The entries of an open menu: menus.h writes their text itself, in the larger size.
struct EntryLine { std::wstring text; RECT r; UINT format; COLORREF color; };
static thread_local std::vector<EntryLine>* t_entry = nullptr;

static HRESULT WINAPI MyDrawThemeText(HTHEME t, HDC dc, int part, int state, LPCWSTR s, int n, DWORD format, DWORD more, const RECT* r) {
    if (t_entry && s && r) {
        COLORREF color;
        if (FAILED(GetThemeColor(t, part, state, TMT_TEXTCOLOR, &color))) color = GetTextColor(dc);
        t_entry->push_back({n < 0 ? std::wstring(s) : std::wstring(s, wcsnlen(s, n)), *r, format, color});
        return S_OK;
    }
    if (s && r && Remembers(dc)) Record(dc, [&](HDC m) { DrawThemeText(t, m, part, state, s, n, format, more, r); }, true);
    return DrawThemeText(t, dc, part, state, s, n, format, more, r);
}
static HRESULT WINAPI MyDrawThemeTextEx(HTHEME t, HDC dc, int part, int state, LPCWSTR s, int n, DWORD format, RECT* r, const DTTOPTS* o) {
    if (s && r && !(format & DT_CALCRECT) && Remembers(dc)) Record(dc, [&](HDC m) { RECT q = *r; DrawThemeText(t, m, part, state, s, n, format, 0, &q); }, true);
    return DrawThemeTextEx(t, dc, part, state, s, n, format, r, o);
}

static BOOL WINAPI MyBitBlt(HDC to, int x, int y, int w, int h, HDC from, int fx, int fy, DWORD rop) {
    BOOL ok = BitBlt(to, x, y, w, h, from, fx, fy, rop);
    if (ok && rop == SRCCOPY && from) Copied(to, x, y, w, h, from, fx, fy);
    return ok;
}
static HRESULT WINAPI MyEndBufferedPaint(HPAINTBUFFER b, BOOL update) {
    RECT r;
    HDC from = GetBufferedPaintDC(b), to = GetBufferedPaintTargetDC(b);
    if (update && from && to && SUCCEEDED(GetBufferedPaintTargetRect(b, &r))) Copied(to, r.left, r.top, r.right - r.left, r.bottom - r.top, from, r.left, r.top);
    return EndBufferedPaint(b, update);
}
