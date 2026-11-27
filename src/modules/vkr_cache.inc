/* Part of module vkr (included by vkr.c, which holds what all parts share): what the game keeps in Direct3D objects (textures, vertex buffers) and our copies of it. */

/* ---- caches of what the game keeps in Direct3D objects ----
 * Keyed by object address. The game pools and reuses these objects, so every way their
 * contents can change marks the entry stale (Lock, Blt, Load) and the last Release drops it. */
typedef struct {
    void *key; uint32_t texture; int stale;
    /* The pixels as the game last loaded them (from its system-memory copy, taken when it
     * called Load), so that using the texture never means reading it back from video memory. */
    BYTE *raw; DWORD raw_w, raw_h, raw_pitch, raw_cap; DDPIXELFORMAT raw_pf; int have_raw;
    void *last_src;
    /* what the game calls it, asked from module scene: decides the material */
    int named, name_tries; unsigned long name_frame; uint32_t material; int glow; /* GLOW_: which light its glow belongs to */ int glow_told; uint32_t name;
    int ground_map; /* its map is made from its own pixels (vkr_ground.c) */
    uint32_t maps_name; /* the picture (its name's number) the map was decided for */
    int retry_frame; /* a texture that could not be made: not tried again before this frame (research 74) */
    uint32_t maps; int maps_state; /* the surface-detail map: its texture; 0 = not looked for, 1 = none, 2 = loaded, 3 = there, to be loaded */ /* (a number made of the name, only to tell a change by; 0 = none) */
} tex_entry;
typedef struct { void *key; BYTE *data; DWORD fvf, count, stride; int stale; } vb_entry;
#define NCACHE 16384 /* power of two */
static tex_entry g_texs[NCACHE];
static vb_entry g_vbs[NCACHE];
static int g_own_lock; /* our own read-only Lock must not mark anything stale */

static unsigned hash_ptr(void *p) { return (unsigned)(((ULONG_PTR)p >> 4) * 2654435761u) & (NCACHE - 1); }

static long st_tex_named, st_tex_unnamed, st_tex_renamed; /* textures the game's name was found for, and given up on */
static long st_tex_metal, st_tex_painted; /* textures named as metal or painted (vkr_texnames.h; the option Materials, research 89) */
/* An entry whose object the game let go of for good (its last Release): its place in the
 * table is free for another object, but the search goes on past it (research 99). Entries
 * never move, so a pointer to one stays valid. */
#define CACHE_GONE ((void *)1)
static long st_tex_given_back, st_vb_given_back;
static tex_entry *tex_find(void *key, int create)
{
    unsigned i = hash_ptr(key), n;
    tex_entry *gone = NULL, *e;
    for (n = 0; n < NCACHE; n++, i = (i + 1) & (NCACHE - 1)) {
        if (g_texs[i].key == key) return &g_texs[i];
        if (g_texs[i].key == CACHE_GONE) { if (!gone) gone = &g_texs[i]; continue; }
        if (!g_texs[i].key) break;
    }
    if (!create) return NULL;
    e = gone ? gone : (n < NCACHE ? &g_texs[i] : NULL);
    if (!e) return NULL;
    memset(e, 0, sizeof(*e));   /* (a place given back was cleared then; a new one is empty) */
    e->key = key; e->stale = 1; e->material = VKR_MAT_NONE;
    return e;
}

static vb_entry *vb_find(void *key, int create)
{
    unsigned i = hash_ptr(key), n;
    vb_entry *gone = NULL, *e;
    for (n = 0; n < NCACHE; n++, i = (i + 1) & (NCACHE - 1)) {
        if (g_vbs[i].key == key) return &g_vbs[i];
        if (g_vbs[i].key == CACHE_GONE) { if (!gone) gone = &g_vbs[i]; continue; }
        if (!g_vbs[i].key) break;
    }
    if (!create) return NULL;
    e = gone ? gone : (n < NCACHE ? &g_vbs[i] : NULL);
    if (!e) return NULL;
    memset(e, 0, sizeof(*e));
    e->key = key; e->stale = 1;
    return e;
}

static HRESULT (WINAPI *real_SurfLock)(IDirectDrawSurface7 *, RECT *, DDSURFACEDESC2 *, DWORD, HANDLE);
static HRESULT (WINAPI *real_SurfBlt)(IDirectDrawSurface7 *, RECT *, IDirectDrawSurface7 *, RECT *, DWORD, DDBLTFX *);
static HRESULT (WINAPI *real_SurfBltFast)(IDirectDrawSurface7 *, DWORD, DWORD, IDirectDrawSurface7 *, RECT *, DWORD);
static ULONG (WINAPI *real_SurfRelease)(IDirectDrawSurface7 *);
static HRESULT (WINAPI *real_SurfUnlock)(IDirectDrawSurface7 *, RECT *);
static HRESULT (WINAPI *real_VbLock)(IDirect3DVertexBuffer7 *, DWORD, void **, DWORD *);
static HRESULT (WINAPI *real_VbProcess)(IDirect3DVertexBuffer7 *, DWORD, DWORD, DWORD, IDirect3DVertexBuffer7 *, DWORD, IDirect3DDevice7 *, DWORD);
static ULONG (WINAPI *real_VbRelease)(IDirect3DVertexBuffer7 *);

static LONG st_slow_reads, st_same_src; static LONGLONG st_load_time;
static LONG st_why[8]; /* Load outcomes: no source, offset, no description, source lock failed, size or rect differs, copied; slow reads of a texture never loaded / loaded */
static LONG st_by_cause[5]; /* how textures we know were changed: Lock, Blt, BltFast, Load, Release */
static void tex_stale_by(void *surface, int cause) { tex_entry *e = tex_find(surface, 0); if (e) { e->stale = 1; e->have_raw = 0; e->named = 0; e->name_tries = 0; st_by_cause[cause]++; } }
static void tex_stale(void *surface) { tex_stale_by(surface, 1); }

/* Textures being written by the game right now: between its Lock and Unlock of a whole
 * texture the pixels sit in plain memory. Copying them at Unlock costs next to nothing and
 * spares us from ever reading the texture back from video memory (tens of milliseconds). */
static struct { IDirectDrawSurface7 *s; const BYTE *pixels; DWORD w, h, pitch; DDPIXELFORMAT pf; } g_writing[8];
static LONG st_written;

static void keep_pixels(tex_entry *e, const BYTE *pixels, DWORD w, DWORD h, DWORD pitch, const DDPIXELFORMAT *pf)
{
    DWORD need = pitch * h;
    if (need > e->raw_cap) { BYTE *q = realloc(e->raw, need); if (q) { e->raw = q; e->raw_cap = need; } }
    e->stale = 1;
    e->named = 0; e->name_tries = 0; /* new content: it may be another texture of the game's (asked again) */
    e->have_raw = 0;
    if (need && need <= e->raw_cap) {
        memcpy(e->raw, pixels, need);
        e->raw_w = w; e->raw_h = h; e->raw_pitch = pitch; e->raw_pf = *pf;
        e->have_raw = 1;
    }
}

static HRESULT WINAPI my_SurfLock(IDirectDrawSurface7 *s, RECT *r, DDSURFACEDESC2 *sd, DWORD flags, HANDLE h)
{
    HRESULT hr = real_SurfLock(s, r, sd, flags, h);
    if (g_own_lock || FAILED(hr) || (flags & DDLOCK_READONLY)) return hr;
    if (sd && !r && sd->lpSurface && sd->lPitch > 0 && (sd->ddsCaps.dwCaps & DDSCAPS_TEXTURE) && !(sd->ddsCaps.dwCaps2 & DDSCAPS2_MIPMAPSUBLEVEL)) {
        int i;
        for (i = 0; i < 8 && g_writing[i].s && g_writing[i].s != s; i++) {}
        if (i < 8) {
            g_writing[i].s = s; g_writing[i].pixels = sd->lpSurface;
            g_writing[i].w = sd->dwWidth; g_writing[i].h = sd->dwHeight; g_writing[i].pitch = (DWORD)sd->lPitch; g_writing[i].pf = sd->ddpfPixelFormat;
            return hr;
        }
    }
    tex_stale_by(s, 0); /* written in a way we do not follow: read it back when it is used */
    return hr;
}

static HRESULT WINAPI my_SurfUnlock(IDirectDrawSurface7 *s, RECT *r)
{
    int i;
    for (i = 0; i < 8; i++) {
        if (g_writing[i].s == s) {
            tex_entry *e = tex_find(s, 1);
            if (e) { keep_pixels(e, g_writing[i].pixels, g_writing[i].w, g_writing[i].h, g_writing[i].pitch, &g_writing[i].pf); st_written++; }
            g_writing[i].s = NULL;
            break;
        }
    }
    return real_SurfUnlock(s, r);
}
static int present_frame(IDirectDrawSurface7 *rend);
static HRESULT WINAPI my_SurfBlt(IDirectDrawSurface7 *s, RECT *dr, IDirectDrawSurface7 *src, RECT *sr, DWORD flags, DDBLTFX *fx)
{
    IDirectDrawSurface7 *rend = *(IDirectDrawSurface7 **)GAME_LPDSREND_ADDR;
    /* The game presents a frame by copying its render surface to the window. That is the
     * moment its 2D drawing is complete: draw our frame with it on top, and skip the copy. */
    if (src && src == rend && s != rend && present_frame(rend)) return DD_OK;
    {
        static int said;
        if (said < 4 && tex_find(s, 0)) {
            DDSURFACEDESC2 a, b;
            memset(&a, 0, sizeof(a)); a.dwSize = sizeof(a); memset(&b, 0, sizeof(b)); b.dwSize = sizeof(b);
            IDirectDrawSurface7_GetSurfaceDesc(s, &a);
            if (src) IDirectDrawSurface7_GetSurfaceDesc(src, &b);
            said++;
            log_printf("vkr: game blits to texture %p (%lux%lu caps %lx) from %p (%lux%lu caps %lx), flags %lx, rects %s/%s", (void *)s, a.dwWidth, a.dwHeight,
                       a.ddsCaps.dwCaps, (void *)src, b.dwWidth, b.dwHeight, b.ddsCaps.dwCaps, flags, dr ? "part" : "whole", sr ? "part" : "whole");
        }
    }
    tex_stale(s);
    return real_SurfBlt(s, dr, src, sr, flags, fx);
}
static HRESULT WINAPI my_SurfBltFast(IDirectDrawSurface7 *s, DWORD x, DWORD y, IDirectDrawSurface7 *src, RECT *sr, DWORD flags)
{ tex_stale_by(s, 2); return real_SurfBltFast(s, x, y, src, sr, flags); }
static ULONG WINAPI my_SurfRelease(IDirectDrawSurface7 *s)
{
    ULONG left = real_SurfRelease(s);
    if (left == 0) { /* gone for good: its slot on the card, its map and our copy of its pixels given back,
                      * its place in the table free (research 99: kept until then, six loads of the
                      * city filled all 4096 slots and every new texture was drawn white) */
        tex_entry *e = tex_find(s, 0);
        tex_stale_by(s, 4);
        if (e) {
            free(e->raw);
            if (e->maps) vkr_texture_free(e->maps);       /* (each entry's own: vkr_maps.inc) */
            if (e->texture) vkr_texture_free(e->texture); /* (the card's copy goes once no frame on its way uses it) */
            memset(e, 0, sizeof(*e)); e->key = CACHE_GONE;
            st_tex_given_back++;
        }
    }
    return left;
}
static HRESULT WINAPI my_VbLock(IDirect3DVertexBuffer7 *vb, DWORD flags, void **data, DWORD *size)
{ if (!g_own_lock) { vb_entry *e = vb_find(vb, 0); if (e) e->stale = 1; } return real_VbLock(vb, flags, data, size); }
static HRESULT WINAPI my_VbProcess(IDirect3DVertexBuffer7 *vb, DWORD op, DWORD dest, DWORD count, IDirect3DVertexBuffer7 *src, DWORD si, IDirect3DDevice7 *d, DWORD flags)
{ vb_entry *e = vb_find(vb, 0); if (e) e->stale = 1; return real_VbProcess(vb, op, dest, count, src, si, d, flags); }
static ULONG WINAPI my_VbRelease(IDirect3DVertexBuffer7 *vb)
{
    ULONG left = real_VbRelease(vb);
    if (left == 0) { vb_entry *e = vb_find(vb, 0); if (e) { free(e->data); memset(e, 0, sizeof(*e)); e->key = CACHE_GONE; st_vb_given_back++; } }
    return left;
}

static void hook_surface_vtable(IDirectDrawSurface7 *s)
{
    static void **done;
    void **vt = (void **)s->lpVtbl;
    if (vt == done) return;
    done = vt;
#define HOOK(method, mine, real) \
    hook_vtable(vt, (int)(offsetof(IDirectDrawSurface7Vtbl, method) / sizeof(void *)), mine, &real);
    HOOK(Lock, my_SurfLock, real_SurfLock)
    HOOK(Blt, my_SurfBlt, real_SurfBlt)
    HOOK(BltFast, my_SurfBltFast, real_SurfBltFast)
    HOOK(Release, my_SurfRelease, real_SurfRelease)
    HOOK(Unlock, my_SurfUnlock, real_SurfUnlock)
#undef HOOK
}

static void hook_vb_vtable(IDirect3DVertexBuffer7 *vb)
{
    static void **done;
    void **vt = (void **)vb->lpVtbl;
    if (vt == done) return;
    done = vt;
#define HOOK(method, mine, real) \
    hook_vtable(vt, (int)(offsetof(IDirect3DVertexBuffer7Vtbl, method) / sizeof(void *)), mine, &real);
    HOOK(Lock, my_VbLock, real_VbLock)
    HOOK(ProcessVertices, my_VbProcess, real_VbProcess)
    HOOK(Release, my_VbRelease, real_VbRelease)
#undef HOOK
}
