/* fhvoice: lets server Lua hear what players say in voice chat (Garry's Mod, Windows, 64-bit and 32-bit).
 * When somebody talks, the server gets a CLC_VoiceData message and calls its Process(). This has a look at the message first,
 * decodes it (Steam voice: Opus, 24 kHz mono) and keeps the sound in memory until Lua takes it. The game's own voice chat goes
 * on untouched. It writes no files, opens no connections, and only listens to somebody while Lua keeps asking for them.
 * It finds its way by the names of the engine's own classes and not by bytes of code, so it doesn't matter which build of the
 * game it is. One pointer in the game's memory is changed and put back at the end. If the engine isn't what it knows, it
 * changes nothing and says so.
 *   require("fhvoice")
 *   fhvoice.Take(entIndex) -> string of 16-bit samples (24000 a second) since the last call, or nil
 *   fhvoice.Stats() -> packets, bad packets
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "opus.h"

#define RATE 24000
#define SLOTS 128
#define KEEP (RATE * 20)            /* at most 20 s per player waiting for Lua */
typedef struct lua_State lua_State;
typedef int (*lua_CFunction)(lua_State *);
#define GLOBALS (-10002)
#define API(X) \
 X(void, lua_pushcclosure, (lua_State *, lua_CFunction, int)) X(void, lua_setfield, (lua_State *, int, const char *)) \
 X(void, lua_createtable, (lua_State *, int, int)) X(void, lua_pushlstring, (lua_State *, const char *, size_t)) \
 X(void, lua_pushstring, (lua_State *, const char *)) X(void, lua_pushnumber, (lua_State *, double)) \
 X(double, lua_tonumber, (lua_State *, int)) X(int, lua_error, (lua_State *)) X(void, lua_pushnil, (lua_State *))
#define X(r, n, a) static r (*p_##n) a;
API(X)
#undef X

#define DEAF 10000                  /* nobody has asked for a player for that long (ms): not listening to them any more */

typedef struct Msg {                /* the engine's CLC_VoiceData */
    void **vt; char reliable; void *chan;
    void ***from;                   /* the client who sent it, the part of it that deals with messages */
    int bits;                       /* how long the voice is */
    const unsigned char *data; int bytes, total, at;    /* and where it is (a bf_read) */
} Msg;
typedef unsigned char (__thiscall *Process)(Msg *);
typedef int (__thiscall *Slot)(void *);
static void **place;                /* the pointer that's changed */
static Process process;             /* what was there */
static void **who;                  /* what a player's client looks like from a message's side */
static int client, slotAt;          /* from there to the part that knows its number, and where that is */

static CRITICAL_SECTION cs;
static struct { OpusDecoder *dec; uint16_t seq; int16_t *pcm; int n, on; DWORD asked; } slot[SLOTS];
static double packets, bad;

static void add(int s, const int16_t *p, int n) {
    if (n <= 0 || slot[s].n + n > KEEP) return;
    if (p) memcpy(slot[s].pcm + slot[s].n, p, n * 2); else memset(slot[s].pcm + slot[s].n, 0, n * 2);
    slot[s].n += n;
}
#define U16(p) ((uint16_t)((p)[0] | (p)[1] << 8))
static int frames(int s, const unsigned char *p, const unsigned char *e) {
    int16_t out[5760];
    while (e - p >= 2) {
        unsigned len = U16(p); p += 2;
        if (len == 0xFFFF) { opus_decoder_ctl(slot[s].dec, OPUS_RESET_STATE); slot[s].seq = 0; continue; }
        if (e - p < 2) return 0;
        uint16_t seq = U16(p); p += 2;
        if (!len || (size_t)(e - p) < len) return 0;
        if (seq < slot[s].seq) opus_decoder_ctl(slot[s].dec, OPUS_RESET_STATE);
        else for (int lost = seq - slot[s].seq, i = 0; i < lost && i < 10; i++) add(s, out, opus_decode(slot[s].dec, NULL, 0, out, 480, 0));
        slot[s].seq = (uint16_t)(seq + 1);
        int n = opus_decode(slot[s].dec, p, (int)len, out, 5760, 0);
        if (n < 0) return 0;
        add(s, out, n);
        p += len;
    }
    return 1;
}
static int packet(int s, const unsigned char *p, int n) {
    if (n < 13 || n > 65535) return 0;
    const unsigned char *e = p + n - 4;     /* (steam id first, checksum last) */
    p += 8;
    if (!slot[s].dec) {
        int err;
        slot[s].pcm = malloc(KEEP * 2);
        slot[s].dec = slot[s].pcm ? opus_decoder_create(RATE, 1, &err) : NULL;
        if (!slot[s].dec) { free(slot[s].pcm); slot[s].pcm = NULL; return 0; }
    }
    while (p < e) {
        int op = *p++;
        if (e - p < 2) return 0;
        unsigned v = U16(p); p += 2;
        if (op == 0) add(s, NULL, (int)v);              /* silence */
        else if (op == 11) { if (v != RATE) return 0; }  /* sample rate */
        else if (op == 6) { if ((size_t)(e - p) < v || !frames(s, p, p + v)) return 0; p += v; }
        else return 0;
    }
    return 1;
}
/* is there anything to read? */
static int can(const void *p, size_t n) {
    MEMORY_BASIC_INFORMATION i;
    if (!p || !VirtualQuery(p, &i, sizeof i) || i.State != MEM_COMMIT || (i.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    size_t left = (size_t)((const unsigned char *)i.BaseAddress + i.RegionSize - (const unsigned char *)p);
    return left >= n || can((const unsigned char *)p + left, n - left);
}
static void hear(const Msg *m) {
    unsigned char b[4096];
    if (!can(m, sizeof *m) || !can(m->from, sizeof *m->from) || *m->from != who) return;
    void *cl = (char *)m->from + client;
    int s = ((Slot)(*(void ***)cl)[slotAt])(cl);        /* IClient::GetPlayerSlot */
    if (s < 0 || s >= SLOTS || !slot[s].on || GetTickCount() - slot[s].asked > DEAF) return;
    int bits = m->total - m->at, off = m->at & 7;
    if (m->bits < bits) bits = m->bits;
    if (bits > (int)sizeof b * 8) bits = sizeof b * 8;
    if (bits <= 0 || m->at < 0) return;
    const unsigned char *d = m->data + (m->at >> 3);
    int n = (bits + 7) >> 3, all = (off + bits + 7) >> 3;
    if (!can(d, all)) return;
    for (int i = 0; i < n; i++) b[i] = (unsigned char)(d[i] >> off | (off && i + 1 < all ? d[i + 1] << (8 - off) : 0));
    EnterCriticalSection(&cs);
    packets++;
    if (!packet(s, b, n)) bad++;
    LeaveCriticalSection(&cs);
}
static unsigned char __thiscall onVoice(Msg *m) { hear(m); return process(m); }

/* The engine's own tables: a class has a name, a locator (what it is) points at the name, and in front of a class's table of functions
 * there's a pointer to its locator. In the 64-bit game they point at each other from the start of the file, in the 32-bit one directly */
#ifdef _WIN64
#define REF(p) ((uint32_t)((const unsigned char *)(p) - img))
#define AT(r) (img + (uint32_t)(r))
#else
#define REF(p) ((uint32_t)(p))
#define AT(r) ((const unsigned char *)(r))
#endif
typedef struct { uint32_t kind, offset, cd, name, tree; } Locator;
static const unsigned char *img;
static struct { const unsigned char *b, *e; int code; } part[24];
static int parts;
static int in(const void *p, size_t n, int code) {
    const unsigned char *q = p;
    for (int i = 0; i < parts; i++) if (part[i].code == code && q >= part[i].b && q < part[i].e && (size_t)(part[i].e - q) >= n) return 1;
    return 0;
}
static const unsigned char *find(const unsigned char *from, const void *what, size_t n, size_t step) {
    for (int i = 0; i < parts; i++) {
        if (part[i].code || (size_t)(part[i].e - part[i].b) < n) continue;
        const unsigned char *p = part[i].b, *e = part[i].e - n;
        if (from > p) p += ((size_t)(from - p) + step - 1) / step * step;
        for (; p <= e; p += step) if (*p == *(const unsigned char *)what && !memcmp(p, what, n)) return p;
    }
    return NULL;
}
/* the functions of a class, seen from the part of it that begins at offset */
static void **table(const char *name, uint32_t offset) {
    const unsigned char *t = find(NULL, name, strlen(name) + 1, 1), *p, *v;
    if (!t) return NULL;
    uint32_t r = REF(t - 2 * sizeof(void *));
    for (p = find(NULL, &r, 4, 4); p; p = find(p + 4, &r, 4, 4)) {
        const Locator *l = (const Locator *)(p - 12);
        if (!in(l, sizeof *l, 0) || l->offset != offset || l->kind != (sizeof(void *) == 8)) continue;
        if ((v = find(NULL, &l, sizeof l, sizeof l)) && in(v + sizeof l, 24 * sizeof l, 0)) return (void **)(v + sizeof l);
    }
    return NULL;
}
/* where a class has a part of another one */
static int inside(void **vt, const char *name) {
    const Locator *l = ((const Locator **)vt)[-1];
    const uint32_t *tree = (const uint32_t *)AT(l->tree);
    if (!in(tree, 16, 0) || tree[2] > 64) return -1;
    const uint32_t *list = (const uint32_t *)AT(tree[3]);
    if (!in(list, tree[2] * 4, 0)) return -1;
    for (uint32_t i = 0; i < tree[2]; i++) {
        const uint32_t *b = (const uint32_t *)AT(list[i]);
        if (!in(b, 12, 0)) continue;
        const char *n = (const char *)AT(b[0]) + 2 * sizeof(void *);
        if (in(n, strlen(name) + 1, 0) && !strcmp(n, name)) return (int)b[2];
    }
    return -1;
}
/* does a function do nothing but give back a number it has? (mov eax, [this+x]; ret) */
static int number(const void *f) {
    const unsigned char *c = f;
    return in(c, 7, 1) && c[0] == 0x8B && ((c[1] == 0x41 && c[3] == 0xC3) || (c[1] == 0x81 && c[6] == 0xC3));
}
/* does it do nothing but give back this text? */
static int text(const void *f, const char *s) {
    const unsigned char *c = f, *t;
    int32_t d;
    if (!in(c, 8, 1)) return 0;
#ifdef _WIN64
    if (c[0] != 0x48 || c[1] != 0x8D || c[2] != 0x05 || c[7] != 0xC3) return 0;
    memcpy(&d, c + 3, 4); t = c + 7 + d;
#else
    if (c[0] != 0xB8 || c[5] != 0xC3) return 0;
    memcpy(&d, c + 1, 4); t = (const unsigned char *)d;
#endif
    return in(t, strlen(s) + 1, 0) && !strcmp((const char *)t, s);
}
static int swap(void *to) {
    DWORD old;
    if (!VirtualProtect(place, sizeof *place, PAGE_READWRITE, &old)) return 0;
    *place = to;
    VirtualProtect(place, sizeof *place, old, &old);
    return 1;
}
#define NOT_KNOWN "this version of Garry's Mod isn't known to it"
static const char *install(void) {
    img = (const unsigned char *)GetModuleHandleA("engine.dll");
    if (!img) return "engine.dll isn't loaded";
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(img + ((const IMAGE_DOS_HEADER *)img)->e_lfanew);
    const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    parts = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections && parts < 24; i++, sec++) {
        DWORD n = sec->Misc.VirtualSize, c = sec->Characteristics;
        if (sec->SizeOfRawData < n) n = sec->SizeOfRawData;
        if (!n || (c & IMAGE_SCN_MEM_DISCARDABLE) || !(c & IMAGE_SCN_MEM_READ)) continue;
        part[parts].b = img + sec->VirtualAddress; part[parts].e = part[parts].b + n; part[parts++].code = (c & IMAGE_SCN_MEM_EXECUTE) != 0;
    }
    void **msg = table(".?AVCLC_VoiceData@@", 0), **cl = table(".?AVCGameClient@@", 0);
    if (!msg || !cl) return NOT_KNOWN " (1)";
    if (!text(msg[9], "clc_VoiceData") || !in(msg[3], 1, 1)) return NOT_KNOWN " (2)";     /* INetMessage: 3 is Process, 9 is GetName */
    int a = inside(cl, ".?AVIClient@@"), b = inside(cl, ".?AVIClientMessageHandler@@");
    if (a < 0 || b < 0 || !(cl = table(".?AVCGameClient@@", (uint32_t)a)) || !(who = table(".?AVCGameClient@@", (uint32_t)b))) return NOT_KNOWN " (3)";
    /* IClient: the first two of these in a row are GetPlayerSlot and GetUserID */
    for (slotAt = 8; slotAt < 22; slotAt++) if (number(cl[slotAt]) && number(cl[slotAt + 1])) break;
    if (slotAt == 22) return NOT_KNOWN " (4)";
    client = a - b;
    place = msg + 3;
    process = (Process)*place;
    if (!swap((void *)onVoice)) { place = NULL; return "Windows wouldn't allow it"; }
    return NULL;
}

static int l_take(lua_State *L) {
    int s = (int)p_lua_tonumber(L, 1) - 1;
    if (s < 0 || s >= SLOTS) { p_lua_pushnil(L); return 1; }
    EnterCriticalSection(&cs);
    DWORD now = GetTickCount();
    if (!slot[s].on || now - slot[s].asked > DEAF) slot[s].n = 0;       /* (what's left from before nobody asked) */
    slot[s].on = 1; slot[s].asked = now;
    int n = slot[s].n;
    if (n) p_lua_pushlstring(L, (const char *)slot[s].pcm, n * 2); else p_lua_pushnil(L);
    slot[s].n = 0;
    LeaveCriticalSection(&cs);
    return 1;
}
static int l_stats(lua_State *L) { p_lua_pushnumber(L, packets); p_lua_pushnumber(L, bad); return 2; }

__declspec(dllexport) int gmod13_open(lua_State *L) {
    HMODULE h = GetModuleHandleA("lua_shared.dll");
    if (!h) return 0;
#define X(r, n, a) if (!(p_##n = (r (*) a)(void *)GetProcAddress(h, #n))) return 0;
    API(X)
#undef X
    if (!place) {
        InitializeCriticalSection(&cs);
        packets = bad = 0;
        const char *why = install();
        if (why) { DeleteCriticalSection(&cs); p_lua_pushstring(L, why); p_lua_setfield(L, GLOBALS, "FHVoiceError"); return 0; }
    }
    p_lua_createtable(L, 0, 3);
    p_lua_pushcclosure(L, l_take, 0); p_lua_setfield(L, -2, "Take");
    p_lua_pushcclosure(L, l_stats, 0); p_lua_setfield(L, -2, "Stats");
    p_lua_pushnumber(L, 3); p_lua_setfield(L, -2, "Version");
    p_lua_setfield(L, GLOBALS, "fhvoice");
    return 0;
}
__declspec(dllexport) int gmod13_close(lua_State *L) {
    (void)L;
    if (place) {
        if (*place == (void *)onVoice) swap((void *)process);     /* the game's own function back */
        place = NULL;
        for (int i = 0; i < SLOTS; i++) if (slot[i].dec) { opus_decoder_destroy(slot[i].dec); free(slot[i].pcm); slot[i].dec = NULL; }
        memset(slot, 0, sizeof slot);
        DeleteCriticalSection(&cs);
    }
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID x) { (void)x; if (r == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h); return TRUE; }
