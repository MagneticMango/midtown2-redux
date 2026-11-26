/* music: the game's music must never take a race down (research 81).
 *
 * The music (Options > Audio > Music, and Ambience) is DirectMusic: segments, styles,
 * bands and instrument collections in mm2aud.ar, read by the game's own copy of the DirectX
 * SDK's sample loader. A piece of music (0x18 bytes: band, segment, segment state) is
 * played through methods that use its band and the DirectMusic performance without
 * looking: a band that did not load made the game read through 0 at 0x5179B1 at race load
 * (reproduced under Wine 11 with Music ticked and the launcher's -nomusic off), a missing
 * performance at 0x517A0C (research 35), and so on. [music] Guard=1 (default) wraps every
 * method that uses a band, the performance, the loader or the composer unchecked (eight,
 * listed in game.h, plus the performance's Stop in the music's teardown): what is missing is
 * skipped and logged, the race goes on without that piece.
 *
 * Test aids, off by default: TestBandFails=1 makes every band load fail (the crash's
 * state on any system), TestNoPerformance=1 makes the set-up of the performance fail.
 * TestClone=1 gives the game's music file stream a Clone (research 81: Wine's DirectMusic
 * needs one for every sample of an instrument collection and so loads no collection and no
 * band, nor any segment's tracks, from the game). An experiment: with it everything loads,
 * but Wine 11.0's style track only prints "stub", and all the game's music is in style
 * tracks. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "musicstream.h"
#include <objbase.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static int g_test_band_fails;

/* Each kind of skip is logged its first three times and then counted. */
static LONG st_band, st_perf, st_loader, st_composer;

static void note(LONG *count, const char *what)
{
    LONG n = InterlockedIncrement(count);
    if (n <= 3) log_printf("music: %s (%ld)", what, n);
}

static void *global(DWORD addr) { return *(void *volatile *)addr; } /* the exe's own data: read directly */
static void *field(void *object, DWORD offset)
{
    void *v = NULL;
    if (object) mem_read(&v, (BYTE *)object + offset, sizeof(v));
    return v;
}

/* ---- the guards ---- */
static int (__thiscall *real_play_band)(void *piece);
static int (__thiscall *real_playing)(void *piece);
static int (__thiscall *real_play)(void *piece, DWORD flags, DWORD repeats);
static int (__thiscall *real_load_band)(void *piece, const char *name);
static int (__thiscall *real_switch)(void *music, int to, DWORD a, DWORD b);
static int (__thiscall *real_init_performance)(void *music, DWORD arg);
static int (__thiscall *real_load_motif)(void *music, const char *style, const char *motif, int which);
static int (__thiscall *real_scale_volume)(void *music, DWORD value);
static int (__thiscall *real_scale_tempo)(void *music, DWORD value);

static int __thiscall my_play_band(void *piece)
{
    if (!field(piece, 0)) { note(&st_band, "a band that did not load was not played"); return 0; }
    if (!global(GAME_DM_PERFORMANCE)) { note(&st_perf, "no DirectMusic performance: a band not played"); return 0; }
    return real_play_band(piece);
}

static int __thiscall my_playing(void *piece)
{
    if (!global(GAME_DM_PERFORMANCE)) { note(&st_perf, "no DirectMusic performance: a piece taken as not playing"); return 0; }
    return real_playing(piece);
}

static int __thiscall my_play(void *piece, DWORD flags, DWORD repeats)
{
    if (!global(GAME_DM_PERFORMANCE)) { note(&st_perf, "no DirectMusic performance: a piece not played"); return 0; }
    return real_play(piece, flags, repeats);
}

static int __thiscall my_load_band(void *piece, const char *name)
{
    static LONG said;
    if (g_test_band_fails) {
        if (!InterlockedExchange(&said, 1)) log_printf("music: test: band loads made to fail");
        return 0;
    }
    if (!global(GAME_DM_LOADER) || !global(GAME_DM_PERFORMANCE)) { note(&st_loader, "no DirectMusic loader or performance: a band not loaded"); return 0; }
    return real_load_band(piece, name);
}

static int __thiscall my_switch(void *music, int to, DWORD a, DWORD b)
{
    if (!field(music, GAME_MUSIC_COMPOSER) || !field(music, GAME_MUSIC_PIECES)) { note(&st_composer, "no composer or pieces: a change of piece skipped"); return 0; }
    return real_switch(music, to, a, b);
}

static int __thiscall my_load_motif(void *music, const char *style, const char *motif, int which)
{
    if (!field(music, GAME_MUSIC_LOADER)) { note(&st_loader, "no DirectMusic loader: a motif not loaded"); return 0; }
    return real_load_motif(music, style, motif, which);
}

static int __thiscall my_scale_volume(void *music, DWORD value)
{
    if (!field(music, GAME_MUSIC_PERFORMANCE)) { note(&st_perf, "no DirectMusic performance: the music's volume not set"); return 0; }
    return real_scale_volume(music, value);
}

static int __thiscall my_scale_tempo(void *music, DWORD value)
{
    if (!field(music, GAME_MUSIC_PERFORMANCE)) { note(&st_perf, "no DirectMusic performance: the music's tempo not set"); return 0; }
    return real_scale_tempo(music, value);
}

/* In place of the teardown's unchecked performance->Stop(0, 0, 0, 0). */
static void __stdcall teardown_stop(void *music)
{
    void *perf = field(music, GAME_MUSIC_PERFORMANCE);
    if (!perf) { note(&st_perf, "no DirectMusic performance: nothing to stop at the end of a phase"); return; }
    {
        HRESULT (__stdcall *stop)(void *, void *, void *, LONG, DWORD) = NULL; /* Stop(segment, state, MUSIC_TIME, flags) */
        void **vt = com_vtable(perf);
        if (vt && mem_read(&stop, &vt[5], sizeof(stop)) && stop) stop(perf, NULL, NULL, 0, 0);
    }
}

static void patch_teardown(void)
{
    static const BYTE expect_stop[GAME_MUSIC_TEARDOWN_STOP_LEN] = { 0x8B, 0x46, 0x08, 0x53, 0x53, 0x53, 0x8B, 0x08, 0x53, 0x50, 0xFF, 0x51, 0x14 }; /* GAME_MUSIC_TEARDOWN_STOP_ADDR */
    BYTE *site = (BYTE *)GAME_MUSIC_TEARDOWN_STOP_ADDR;
    BYTE code[GAME_MUSIC_TEARDOWN_STOP_LEN];
    LONG rel = (LONG)((BYTE *)teardown_stop - (site + 6));
    if (memcmp(site, expect_stop, sizeof(expect_stop)) != 0) { log_printf("music: unexpected code at %p (the end of a phase), not guarded", site); return; }
    memset(code, 0x90, sizeof(code));
    code[0] = 0x56;                 /* push esi: the music object */
    code[1] = 0xE8;                 /* call teardown_stop */
    memcpy(code + 2, &rel, 4);
    patch_bytes(site, code, sizeof(code));
}

static int __thiscall my_init_performance(void *music, DWORD arg)
{
    (void)music; (void)arg;
    log_printf("music: test: the DirectMusic performance made to fail");
    return 0;
}

/* Divert one game function after checking its first bytes. */
static void *divert(DWORD fn, const BYTE *expect, size_t len, void *mine, const char *what)
{
    void *t;
    if (memcmp((void *)fn, expect, len) != 0) {
        log_printf("music: unexpected code at %p (%s), not guarded", (void *)fn, what);
        return NULL;
    }
    t = hook_function((void *)fn, mine, len);
    if (!t) log_printf("music: %s could not be diverted", what);
    return t;
}

/* ---- TestClone: a Clone for the game's music file stream ---- */
typedef struct { LONG refs; uint32_t size; unsigned char data[]; } shared_file;
/* A clone answers as a stream and, like the game's own stream, as IDirectMusicGetLoader:
 * Wine loads every track of a segment from a clone and gets the loader for the track's
 * style and bands through it (dlls/dmime/segment.c, dlls/dmusic/dmobject.c). */
typedef struct { void *const *vtbl; } getter_face;
typedef struct { IStream face; getter_face getter; LONG refs; shared_file *file; uint64_t pos; } clone_stream;

static CRITICAL_SECTION g_clone_lock;
/* The file last read whole. No reference to the game's stream is kept: the game empties its
 * own memory at every phase (menu, race) whatever an object's count says, so the stream may
 * be gone and its address reused. The file is known again by stream, size, first and last
 * bytes. */
static IStream *g_cached_stream;
static shared_file *g_cached_file;
static LONG st_clones, st_files;
static HRESULT (STDMETHODCALLTYPE *real_clone)(IStream *, IStream **);
#define SAME_BYTES 64

static void file_release(shared_file *f) { if (f && !InterlockedDecrement(&f->refs)) free(f); }

static const IStreamVtbl clone_vtbl;
/* The interface IDs a stream answers to (defined here: no link library for three GUIDs). */
static const GUID iid_unknown = { 0x00000000, 0x0000, 0x0000, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID iid_stream = { 0x0000000C, 0x0000, 0x0000, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID iid_sequential = { 0x0C733A30, 0x2A1C, 0x11CE, { 0xAD, 0xE5, 0x00, 0xAA, 0x00, 0x44, 0x77, 0x3D } };
static const GUID iid_get_loader = { 0x68A04844, 0xD13D, 0x11D1, { 0xAF, 0xA6, 0x00, 0xAA, 0x00, 0x24, 0xD8, 0xB6 } }; /* IDirectMusicGetLoader */
static void *const getter_vtbl[4];

static IStream *clone_new(shared_file *f, uint64_t pos)
{
    clone_stream *c = calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->face.lpVtbl = (IStreamVtbl *)&clone_vtbl;
    c->getter.vtbl = getter_vtbl;
    c->refs = 1;
    InterlockedIncrement(&f->refs);
    c->file = f;
    c->pos = pos;
    InterlockedIncrement(&st_clones);
    return &c->face;
}

static HRESULT STDMETHODCALLTYPE c_query(IStream *s, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualIID(iid, &iid_unknown) || IsEqualIID(iid, &iid_stream) || IsEqualIID(iid, &iid_sequential)) {
        *out = s;
        s->lpVtbl->AddRef(s);
        return S_OK;
    }
    if (IsEqualIID(iid, &iid_get_loader)) {
        *out = &((clone_stream *)s)->getter;
        s->lpVtbl->AddRef(s);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE c_addref(IStream *s) { return (ULONG)InterlockedIncrement(&((clone_stream *)s)->refs); }
static ULONG STDMETHODCALLTYPE c_release(IStream *s)
{
    clone_stream *c = (clone_stream *)s;
    LONG n = InterlockedDecrement(&c->refs);
    if (!n) { file_release(c->file); free(c); }
    return (ULONG)n;
}
static HRESULT STDMETHODCALLTYPE c_read(IStream *s, void *dst, ULONG n, ULONG *got)
{
    clone_stream *c = (clone_stream *)s;
    uint32_t r = clone_read(c->file->data, c->file->size, &c->pos, dst, n);
    if (got) *got = r;
    return r == n ? S_OK : S_FALSE;
}
static HRESULT STDMETHODCALLTYPE c_write(IStream *s, const void *src, ULONG n, ULONG *done)
{
    (void)s; (void)src; (void)n;
    if (done) *done = 0;
    return STG_E_ACCESSDENIED;
}
static HRESULT STDMETHODCALLTYPE c_seek(IStream *s, LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER *now)
{
    clone_stream *c = (clone_stream *)s;
    if (!clone_seek(&c->pos, c->file->size, move.QuadPart, (int)origin)) return STG_E_INVALIDFUNCTION;
    if (now) now->QuadPart = c->pos;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE c_setsize(IStream *s, ULARGE_INTEGER n) { (void)s; (void)n; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE c_copyto(IStream *s, IStream *to, ULARGE_INTEGER n, ULARGE_INTEGER *r, ULARGE_INTEGER *w)
{
    (void)s; (void)to; (void)n; (void)r; (void)w;
    return E_NOTIMPL;
}
static HRESULT STDMETHODCALLTYPE c_commit(IStream *s, DWORD f) { (void)s; (void)f; return S_OK; }
static HRESULT STDMETHODCALLTYPE c_revert(IStream *s) { (void)s; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE c_lock(IStream *s, ULARGE_INTEGER o, ULARGE_INTEGER n, DWORD t) { (void)s; (void)o; (void)n; (void)t; return E_NOTIMPL; }
static HRESULT STDMETHODCALLTYPE c_stat(IStream *s, STATSTG *st, DWORD flag)
{
    (void)flag;
    if (!st) return E_POINTER;
    memset(st, 0, sizeof(*st));
    st->type = STGTY_STREAM;
    st->cbSize.QuadPart = ((clone_stream *)s)->file->size;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE c_clone(IStream *s, IStream **out)
{
    clone_stream *c = (clone_stream *)s;
    if (!out) return E_POINTER;
    *out = clone_new(c->file, c->pos);
    return *out ? S_OK : E_OUTOFMEMORY;
}

/* IDirectMusicGetLoader on a clone. The loader is the game's, read at each call and not
 * kept: the game's memory is emptied at every phase, a clone may live longer. */
static clone_stream *from_getter(void *g) { return (clone_stream *)((BYTE *)g - offsetof(clone_stream, getter)); }
static HRESULT STDMETHODCALLTYPE g_query(void *g, REFIID iid, void **out) { return c_query(&from_getter(g)->face, iid, out); }
static ULONG STDMETHODCALLTYPE g_addref(void *g) { return c_addref(&from_getter(g)->face); }
static ULONG STDMETHODCALLTYPE g_release(void *g) { return c_release(&from_getter(g)->face); }
static HRESULT STDMETHODCALLTYPE g_get_loader(void *g, void **out)
{
    void *loader = global(GAME_DM_LOADER);
    void **vt = com_vtable(loader);
    ULONG (STDMETHODCALLTYPE *addref)(void *) = NULL;
    (void)g;
    if (!out) return E_POINTER;
    *out = NULL;
    if (!vt || !mem_read(&addref, &vt[1], sizeof(addref)) || !addref) return E_FAIL;
    addref(loader);
    *out = loader;
    return S_OK;
}
static void *const getter_vtbl[4] = { (void *)g_query, (void *)g_addref, (void *)g_release, (void *)g_get_loader };

static const IStreamVtbl clone_vtbl = {
    c_query, c_addref, c_release, c_read, c_write, c_seek, c_setsize, c_copyto,
    c_commit, c_revert, c_lock, c_lock, c_stat, c_clone,
};

/* Read `n` bytes at `at` through one of the game's streams. */
static int read_at(IStream *s, uint64_t at, void *dst, ULONG n)
{
    LARGE_INTEGER to;
    ULONG got = 0;
    to.QuadPart = (LONGLONG)at;
    return SUCCEEDED(s->lpVtbl->Seek(s, to, STREAM_SEEK_SET, NULL)) && SUCCEEDED(s->lpVtbl->Read(s, dst, n, &got));
}

/* A clone of one of the game's streams at its place, over the whole file read once. The
 * stream's place is put back. */
static HRESULT STDMETHODCALLTYPE my_game_clone(IStream *s, IStream **out)
{
    LARGE_INTEGER zero, back;
    ULARGE_INTEGER pos, end;
    unsigned char head[SAME_BYTES], tail[SAME_BYTES];
    shared_file *f = NULL;
    uint32_t size, k;
    if (!out) return E_POINTER;
    *out = NULL;
    zero.QuadPart = 0;
    if (FAILED(s->lpVtbl->Seek(s, zero, STREAM_SEEK_CUR, &pos))) return E_FAIL;
    back.QuadPart = (LONGLONG)pos.QuadPart;
    if (FAILED(s->lpVtbl->Seek(s, zero, STREAM_SEEK_END, &end)) || end.HighPart || end.LowPart > (64u << 20)) {
        s->lpVtbl->Seek(s, back, STREAM_SEEK_SET, NULL);
        return real_clone(s, out);
    }
    size = end.LowPart;
    k = size < SAME_BYTES ? size : SAME_BYTES;
    EnterCriticalSection(&g_clone_lock);
    if (s == g_cached_stream && g_cached_file && g_cached_file->size == size && read_at(s, 0, head, k) && read_at(s, size - k, tail, k)
        && !memcmp(head, g_cached_file->data, k) && !memcmp(tail, g_cached_file->data + size - k, k)) {
        f = g_cached_file;
    } else if ((f = malloc(sizeof(*f) + size)) != NULL) {
        f->refs = 1;
        f->size = size;
        if (!read_at(s, 0, f->data, size)) { free(f); f = NULL; }
        else {
            file_release(g_cached_file);   /* the cache's reference */
            g_cached_stream = s;
            g_cached_file = f;
            if (InterlockedIncrement(&st_files) <= 12)
                log_printf("music: test: a music file read whole for clones of its stream (%lu bytes; %ld files, %ld clones so far)",
                           (unsigned long)size, st_files, st_clones);
        }
    }
    s->lpVtbl->Seek(s, back, STREAM_SEEK_SET, NULL);
    if (f) *out = clone_new(f, pos.QuadPart);
    LeaveCriticalSection(&g_clone_lock);
    if (!f) { log_printf("music: test: a game stream could not be read for a clone"); return real_clone(s, out); }
    return *out ? S_OK : E_OUTOFMEMORY;
}

static void init(void)
{
    static const BYTE expect_play_band[GAME_MUSIC_PLAY_BAND_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x51, 0x8B, 0x01 }; /* GAME_MUSIC_PLAY_BAND_FN */
    static const BYTE expect_playing[GAME_MUSIC_PLAYING_PROLOGUE] = { 0xA1, 0x94, 0x15, 0x6B, 0x00 }; /* GAME_MUSIC_PLAYING_FN */
    static const BYTE expect_play[GAME_MUSIC_PLAY_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x57, 0x8B, 0xF9 }; /* GAME_MUSIC_PLAY_FN */
    static const BYTE expect_load_band[GAME_MUSIC_LOAD_BAND_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x50, 0x03, 0x00, 0x00 }; /* GAME_MUSIC_LOAD_BAND_FN */
    static const BYTE expect_switch[GAME_MUSIC_SWITCH_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x51, 0x53 }; /* GAME_MUSIC_SWITCH_FN */
    static const BYTE expect_load_motif[GAME_MUSIC_LOAD_MOTIF_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xBC, 0x05, 0x00, 0x00 }; /* GAME_MUSIC_LOAD_MOTIF_FN */
    static const BYTE expect_volume[GAME_MUSIC_SCALE_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x8B, 0x41, 0x08 }; /* GAME_MUSIC_SCALE_VOLUME_FN */
    static const BYTE expect_tempo[GAME_MUSIC_SCALE_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x8B, 0x41, 0x08 }; /* GAME_MUSIC_SCALE_TEMPO_FN */
    static const BYTE expect_init_perf[GAME_DMUSIC_INITPERF_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x8B, 0x41, 0x08 }; /* GAME_DMUSIC_INITPERF_FN */
    static const BYTE expect_clone[8] = { 0xB8, 0x01, 0x40, 0x00, 0x80, 0xC2, 0x08, 0x00 }; /* GAME_MUSIC_STREAM_CLONE_FN: mov eax, E_NOTIMPL; ret 8 */
    int guard = cfg_int("music", "Guard", 1);

    g_test_band_fails = cfg_int("music", "TestBandFails", 0);
    if (guard || g_test_band_fails) {
        *(void **)&real_load_band = divert(GAME_MUSIC_LOAD_BAND_FN, expect_load_band, sizeof(expect_load_band), (void *)my_load_band, "loading a band");
    }
    if (guard) {
        *(void **)&real_play_band = divert(GAME_MUSIC_PLAY_BAND_FN, expect_play_band, sizeof(expect_play_band), (void *)my_play_band, "playing a band");
        *(void **)&real_playing = divert(GAME_MUSIC_PLAYING_FN, expect_playing, sizeof(expect_playing), (void *)my_playing, "asking whether a piece plays");
        *(void **)&real_play = divert(GAME_MUSIC_PLAY_FN, expect_play, sizeof(expect_play), (void *)my_play, "playing a piece");
        *(void **)&real_switch = divert(GAME_MUSIC_SWITCH_FN, expect_switch, sizeof(expect_switch), (void *)my_switch, "changing the piece");
        *(void **)&real_load_motif = divert(GAME_MUSIC_LOAD_MOTIF_FN, expect_load_motif, sizeof(expect_load_motif), (void *)my_load_motif, "loading a motif");
        *(void **)&real_scale_volume = divert(GAME_MUSIC_SCALE_VOLUME_FN, expect_volume, sizeof(expect_volume), (void *)my_scale_volume, "setting the music's volume");
        *(void **)&real_scale_tempo = divert(GAME_MUSIC_SCALE_TEMPO_FN, expect_tempo, sizeof(expect_tempo), (void *)my_scale_tempo, "setting the music's tempo");
        patch_teardown();
        if (real_play_band && real_playing && real_play && real_load_band && real_switch && real_load_motif && real_scale_volume && real_scale_tempo)
            log_printf("music: guards installed: a piece of music that did not load is skipped");
    } else {
        log_printf("music: guards off ([music] Guard=0)");
    }
    if (cfg_int("music", "TestNoPerformance", 0))
        *(void **)&real_init_performance = divert(GAME_DMUSIC_INITPERF_FN, expect_init_perf, sizeof(expect_init_perf), (void *)my_init_performance, "the performance's set-up");
    if (cfg_int("music", "TestClone", 0)) {
        void **vt = (void **)GAME_MUSIC_STREAM_VT;
        InitializeCriticalSection(&g_clone_lock);
        if (vt[13] != (void *)GAME_MUSIC_STREAM_CLONE_FN || memcmp((void *)GAME_MUSIC_STREAM_CLONE_FN, expect_clone, sizeof(expect_clone)) != 0)
            log_printf("music: test: the game's stream is not as known, no Clone given");
        else if (hook_vtable(vt, 13, (void *)my_game_clone, &real_clone) >= 0)
            log_printf("music: test: the game's music file stream can be cloned");
    }
}

const mm2_module mod_music = { "music", 1, init, NULL };
