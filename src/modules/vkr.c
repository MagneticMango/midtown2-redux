/* vkr: prototype of a renderer of our own behind the game's Direct3D calls. Off by default
 * and experimental; needs [display] Enabled=1 and Vulkan.
 *
 * While active, in a race:
 *   - the game's Direct3D state changes are passed on and also remembered here;
 *   - its draw calls are not passed on. Each is turned into a plain draw record
 *     (src/vkr/vkr.h): vertices in one layout, triangles, world matrix, material, state;
 *   - at the end of the scene the frame is drawn by our Vulkan renderer into a child
 *     window lying over the game's picture.
 * The game's own 2D output (HUD, pause menu, messages) still lands on its render surface.
 * That surface is filled with a key colour instead of the 3D picture; when the game
 * presents it, everything that is not the key colour is laid over our picture. Toggle with F10 or by creating "mm2fix.vkr" in the game folder: off
 * shows the game's own picture again.
 *
 * [vkr] Swallow=1 only drops the draw calls (no renderer): the measurement of what a
 * frame costs below the Direct3D interface. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "../vkr/vkr.h"
#include "vkr_menu.h"
#include "vkr_ground.h"
#include "vkr_texmaps.h"
#include "../mapgen/mapgen.h"
#include <d3d.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int g_swallow_only, g_verify_frames;
static vkr_options g_options;
static int g_report_at, g_frame_no; /* [vkr] Report=N: at frame N log every distinct state combination with its draw count */
static struct { DWORD v[14]; int n; } g_report[64];
static int g_nreport;
static volatile LONG g_want_active; /* set by the watcher thread, read at BeginScene */
static int g_active;                /* latched for the current scene */
static int g_failed;                /* the renderer could not start: stay off */
static IDirect3DDevice7 *g_dev;     /* device whose vtable is hooked */
static IDirect3DDevice7 *g_state_dev; /* device the remembered state belongs to */
static HWND g_child;

/* ---- remembered Direct3D state ---- */
static DWORD s_rs[256], s_tss0[40], s_tss1[40];
static IDirectDrawSurface7 *s_tex0;
static D3DMATRIX s_world, s_view, s_proj, s_texmat;
static D3DMATERIAL7 s_mat;
static D3DLIGHT7 s_light[8];
static BOOL s_light_on[8];
static int s_lights_changed; /* lights or ambient changed since the frame's lights were taken */

/* ---- the frame being captured ---- */
static vkr_vertex *f_verts; static uint32_t f_nverts, f_cap_verts;
static uint32_t *f_idx; static uint32_t f_nidx, f_cap_idx;
static vkr_draw *f_draws; static uint32_t f_ndraws, f_cap_draws;
static vkr_frame f_frame;
static vkr_lightset f_sets[VKR_MAX_LIGHTSETS]; static uint32_t f_nsets, f_cur_set; /* the light sets of the frame; the one in force */
static LONG st_sets_full;
static LONG st_kind[VKR_KIND_COUNT]; /* draws by what they belong to (module scene) */
static int g_show_kinds;
static int g_modern; static float g_exposure = 1.0f, g_glow_gain = 1.5f;
static int g_shadows = 1; static float g_shadow_strength = 1.0f, g_shadow_distance = 120.0f;
static int g_keep_casters = 1, g_test_rename;
static int g_lights = 1; static float g_light_strength = 1.0f; /* [vkr] Lights, LightStrength: the modern mode's lamps */
/* Which light a glow texture of the game's belongs to (by the game's name for it). */
enum { GLOW_NONE, GLOW_LAMP /* s_yel_glow: street lamps, and the amber of signals */, GLOW_SIGNAL /* walk signs: s_red_glow_..., s_grn_glow_... */, GLOW_HEAD /* lt_glow */, GLOW_TAIL /* fxltglowred */,
       GLOW_LAMP_WHITE /* fxltglow, s_fxltglow, s_ltglow, glowcircle: lamps with white light */, GLOW_SIG_RED /* s_red_glow */, GLOW_SIG_GRN /* s_grn_glow */ };
#define MAX_FRAME_GLOWS 1024
static struct { uint32_t draw; int cls; } f_glows[MAX_FRAME_GLOWS]; static uint32_t f_nglows; /* the frame's glow draws of a known class */
static int g_report_glows; /* [vkr] ReportGlows=n: list the glows of n statistics frames (diagnostic) */
static int g_refl = 1, g_refl_show, g_game_shine; static float g_refl_strength = 0.3f;
static int g_ao = 1, g_ao_show; static float g_ao_strength = 1.0f, g_ao_radius = 1.2f, g_ao_distance = 150.0f;
static LONG st_lines;
static vkr_pass f_passes[VKR_MAX_PASSES]; static uint32_t f_npasses;
static D3DVIEWPORT7 f_pass_vp;   /* the viewport the current pass was opened with */
static int f_clear_depth, f_clear_color; static D3DCOLOR f_clear_argb; /* clears since the last draw */
static int g_pic_w, g_pic_h;     /* size of the picture, for viewport rectangles */
static int f_new_scene; /* the lists still hold the previous frame; cleared at the first draw of a scene */
/* The game's picture is filled with the key colour only while we have a frame of our own to
 * show under it. Without one (the loading picture before a race: a scene with 2D content
 * and no draws) the game's picture is what is shown, and the key colour filled the screen
 * around the loading picture (seen by the owner: bright pink). */
static int f_keyed;
static int g_test_key_always; /* [vkr] TestKeyAlways=1: as it was before (to show the fault) */
void vkr_forget_frame(void) { f_nverts = f_nidx = f_ndraws = 0; f_nglows = 0; f_npasses = 0; f_nsets = 0; f_keyed = 0; }

/* ---- the game's 2D layer, read back from its render surface ---- */
#define KEY_ARGB 0xFFFF00FFu /* magenta: the render surface is filled with it where nothing 2D is drawn */
#define BAND 16              /* rows examined and uploaded together */
static uint8_t *g_ov; static int g_ov_w, g_ov_h;
static LONGLONG st_overlay;

/* ---- statistics, logged every few seconds ---- */
static LARGE_INTEGER g_qpf;
static LONGLONG st_capture, st_render;
static LONGLONG mx_tex, mx_vb, mx_capture_frame, mx_overlay, mx_render, cur_capture; /* worst single cases, microseconds */
static LONG st_frames, st_draws, st_skipped, st_tex_uploads, st_vb_copies, st_camera_changes, st_mismatch;
static DWORD st_last_log;

static float as_float(DWORD v) { float f; memcpy(&f, &v, 4); return f; } /* some render states hold floats */
static LONGLONG now_us(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * 1000000 / g_qpf.QuadPart; }

static HRESULT (WINAPI *real_BeginScene)(IDirect3DDevice7 *);
static HRESULT (WINAPI *real_EndScene)(IDirect3DDevice7 *);
static HRESULT (WINAPI *real_SetRenderState)(IDirect3DDevice7 *, D3DRENDERSTATETYPE, DWORD);
static HRESULT (WINAPI *real_SetTextureStageState)(IDirect3DDevice7 *, DWORD, D3DTEXTURESTAGESTATETYPE, DWORD);
static HRESULT (WINAPI *real_SetTexture)(IDirect3DDevice7 *, DWORD, IDirectDrawSurface7 *);
static HRESULT (WINAPI *real_SetTransform)(IDirect3DDevice7 *, D3DTRANSFORMSTATETYPE, D3DMATRIX *);
static HRESULT (WINAPI *real_MultiplyTransform)(IDirect3DDevice7 *, D3DTRANSFORMSTATETYPE, D3DMATRIX *);
static HRESULT (WINAPI *real_SetMaterial)(IDirect3DDevice7 *, D3DMATERIAL7 *);
static HRESULT (WINAPI *real_SetLight)(IDirect3DDevice7 *, DWORD, D3DLIGHT7 *);
static HRESULT (WINAPI *real_LightEnable)(IDirect3DDevice7 *, DWORD, BOOL);
static HRESULT (WINAPI *real_SetViewport)(IDirect3DDevice7 *, D3DVIEWPORT7 *);
static D3DVIEWPORT7 s_viewport; static LONG st_viewports, st_zclears;
static HRESULT (WINAPI *real_Clear)(IDirect3DDevice7 *, DWORD, D3DRECT *, DWORD, D3DCOLOR, D3DVALUE, DWORD);
static HRESULT (WINAPI *real_Load)(IDirect3DDevice7 *, IDirectDrawSurface7 *, POINT *, IDirectDrawSurface7 *, RECT *, DWORD);
static HRESULT (WINAPI *real_DrawPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, WORD *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, WORD *, DWORD, DWORD);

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
    uint32_t maps; int maps_state; /* the surface-detail map: its texture; 0 = not looked for, 1 = none, 2 = loaded, 3 = there, to be loaded */ /* (a number made of the name, only to tell a change by; 0 = none) */
} tex_entry;
typedef struct { void *key; BYTE *data; DWORD fvf, count, stride; int stale; } vb_entry;
#define NCACHE 16384 /* power of two */
static tex_entry g_texs[NCACHE];
static vb_entry g_vbs[NCACHE];
static int g_own_lock; /* our own read-only Lock must not mark anything stale */

static unsigned hash_ptr(void *p) { return (unsigned)(((ULONG_PTR)p >> 4) * 2654435761u) & (NCACHE - 1); }

static long st_tex_named, st_tex_unnamed, st_tex_renamed; /* textures the game's name was found for, and given up on */
static tex_entry *tex_find(void *key, int create)
{
    unsigned i = hash_ptr(key), n;
    for (n = 0; n < NCACHE; n++, i = (i + 1) & (NCACHE - 1)) {
        if (g_texs[i].key == key) return &g_texs[i];
        if (!g_texs[i].key) {
            if (!create) return NULL;
            g_texs[i].key = key; g_texs[i].stale = 1;
            g_texs[i].named = g_texs[i].name_tries = 0; g_texs[i].material = VKR_MAT_NONE; g_texs[i].name = 0;
            return &g_texs[i];
        }
    }
    return NULL;
}

static vb_entry *vb_find(void *key, int create)
{
    unsigned i = hash_ptr(key), n;
    for (n = 0; n < NCACHE; n++, i = (i + 1) & (NCACHE - 1)) {
        if (g_vbs[i].key == key) return &g_vbs[i];
        if (!g_vbs[i].key) { if (!create) return NULL; g_vbs[i].key = key; g_vbs[i].stale = 1; return &g_vbs[i]; }
    }
    return NULL;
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
    if (left == 0) { /* the address may be reused: forget what we know (the entry stays as a stale slot) */
        tex_entry *e = tex_find(s, 0);
        tex_stale_by(s, 4);
        if (e) { free(e->raw); e->raw = NULL; e->raw_cap = 0; e->last_src = NULL; }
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
    if (left == 0) { vb_entry *e = vb_find(vb, 0); if (e) e->stale = 1; }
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

/* ---- surface detail: a map per texture, made beforehand (tools/detailmaps.py) ----
 * mm2fix-maps/<the game's name>.pam in the game folder: r, g = which way the surface
 * faces, b = height, a = glass. Looked for when the texture gets its name. */
static float g_relief = 0.05f;
static float g_ground_detail = 0.5f; /* [vkr] GroundDetail, percent */
static float g_joints = 0.02f, g_tyre_wear = 1.0f, g_puddles = 1.0f, g_grass_depth = 0.5f, g_wind = 1.0f, g_plant_detail = 1.0f; /* [vkr] Joints (cm), TyreWear, Puddles, GrassDepth, Wind, PlantDetail (percent) */
static long st_ground_maps, st_maps_changed; /* (changed: a surface that had a map got another picture) */
static int g_ground_on = 1; /* [vkr] Ground, the menu, the file mm2fix.ground: all of the ground's detail (grain, joints, tracks, grass) */
static int g_plants_on = 1; /* [vkr] Plants, the menu: wind in palms and trees, detail on trunks and leaves */
static void plant_extents(void);
static int g_plain; /* F8: the original look for the moment, whatever is switched on */
static void menu_over(void);
static int g_fps; /* frames shown in the last full second: the menu says it */
static int g_detail = 1; static float g_detail_strength = 1.0f; /* [vkr] Detail, DetailStrength */
static long st_maps_loaded, st_maps_missing;
static int g_make_maps = 1; /* [vkr] MakeMaps: make the maps from the game's own texture archive at the first start */
/* Two places, in this order: mm2fix-maps (maps somebody made or corrected: never touched by
 * us) and mm2fix-cache\maps (those we make ourselves, src/mapgen). 1 if the texture has one. */
static long st_maps_none;
static int maps_path(char *path, size_t n, const char *name)
{
    snprintf(path, n, "%smm2fix-maps\\%.60s.pam", game_dir(), name);
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return 1;
    /* a file <name>.none there says: no map for this texture, not ours either (a hand correction) */
    snprintf(path, n, "%smm2fix-maps\\%.60s.none", game_dir(), name);
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) { st_maps_none++; return 0; }
    snprintf(path, n, "%smm2fix-cache\\maps\\%.60s.pam", game_dir(), name);
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

static void mapgen_say(const char *text) { log_printf("%s", text); }

/* The textures' maps (window glass, the ground's joints and tracks) are in use from the
 * moment something needs them: the modern look with window glass or ground detail on.
 * As shipped both are off, and the player switches them on in the menu while playing;
 * the maps are then made (once, a second or so) and every texture met so far is asked
 * again, so that it gets its map. (Until research 63 a map was decided only when a
 * texture was first named, and only with Detail on at that moment: switched on later,
 * neither windows nor joints ever came.) */
static int g_maps_live;
static int maps_wanted(void) { return g_modern && (g_detail || g_ground_on); }

/* Before any texture is asked for its map. */
static void make_maps(void)
{
    char ar[MAX_PATH], dir[MAX_PATH], masks[MAX_PATH];
    mapgen_result r;
    DWORD t0 = GetTickCount();
    if (!g_make_maps) return;
    snprintf(ar, sizeof(ar), "%smm2tex.ar", game_dir());
    snprintf(dir, sizeof(dir), "%smm2fix-cache", game_dir());
    CreateDirectoryA(dir, NULL);
    snprintf(dir, sizeof(dir), "%smm2fix-cache\\maps", game_dir());
    CreateDirectoryA(dir, NULL);
    snprintf(masks, sizeof(masks), "%smm2fix-masks.bin", game_dir());
    if (mapgen_fresh(ar, dir, '\\', masks)) { log_printf("vkr: surface-detail maps: those made earlier are kept (mm2fix-cache\\maps)"); return; }
    if (mapgen_run(ar, dir, '\\', masks, mapgen_say, &r)) log_printf("vkr: surface-detail maps made from the game's textures in %lu ms", GetTickCount() - t0);
}

static uint32_t load_maps(const char *name)
{
    char path[MAX_PATH], head[128];
    HANDLE f;
    DWORD got = 0, w = 0, h = 0, depth = 0, at = 0;
    uint8_t *px;
    uint32_t t = 0;
    char *end;
    if (!maps_path(path, sizeof(path), name)) return 0;
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (ReadFile(f, head, sizeof(head) - 1, &got, NULL) && got > 20) {
        head[got] = 0;
        end = strstr(head, "ENDHDR\n");
        if (end && sscanf(head, "P7\nWIDTH %lu\nHEIGHT %lu\nDEPTH %lu", &w, &h, &depth) == 3 && depth == 4 && w >= 1 && h >= 1 && w <= 2048 && h <= 2048) {
            at = (DWORD)(end + 7 - head);
            px = malloc((size_t)w * h * 4);
            if (px) {
                SetFilePointer(f, (LONG)at, NULL, FILE_BEGIN);
                if (ReadFile(f, px, w * h * 4, &got, NULL) && got == w * h * 4) t = vkr_texture_set(0, (int)w, (int)h, px);
                free(px);
            }
        }
    }
    CloseHandle(f);
    return t;
}

/* Diagnostic ([vkr] DumpTextures=1): every texture the renderer gets is also written to
 * mm2fix-tex/<the game's name>-<number made of its pixels>.pam in the game folder (r, g, b,
 * a; a format ImageMagick reads). For looking at what the surface-detail maps are to be
 * made from. The files are game content: they stay under work/. */
static int g_dump_textures;
static void dump_texture(tex_entry *e, const uint8_t *rgba, DWORD w, DWORD h)
{
    const char *name = scene_texture_name(e->key, e->last_src, (unsigned long)g_frame_no);
    char path[MAX_PATH], header[96];
    uint32_t id = 2166136261u;
    DWORD i, n = w * h * 4, done;
    HANDLE f;
    static int made, count;
    if (!name || !*name) return;
    for (i = 0; i < n; i++) id = (id ^ rgba[i]) * 16777619u;
    if (!made) { made = 1; snprintf(path, sizeof(path), "%smm2fix-tex", game_dir()); CreateDirectoryA(path, NULL); }
    snprintf(path, sizeof(path), "%smm2fix-tex\\%.60s-%08lx.pam", game_dir(), name, (unsigned long)id);
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return;
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    i = (DWORD)snprintf(header, sizeof(header), "P7\nWIDTH %lu\nHEIGHT %lu\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", (unsigned long)w, (unsigned long)h);
    WriteFile(f, header, i, &done, NULL);
    WriteFile(f, rgba, n, &done, NULL);
    CloseHandle(f);
    if (++count % 200 == 1) log_printf("vkr: textures written to mm2fix-tex: %d so far", count);
}

/* The texture's top level as 8-bit r, g, b, a, handed to the renderer. */
/* Pixels in a DirectDraw RGB format -> 8-bit r, g, b, a, handed to the renderer. */
static void upload_pixels(tex_entry *e, const BYTE *pixels, DWORD pitch, DWORD w, DWORD h, const DDPIXELFORMAT *pf)
{
    DWORD masks[4] = { pf->dwRBitMask, pf->dwGBitMask, pf->dwBBitMask, (pf->dwFlags & DDPF_ALPHAPIXELS) ? pf->dwRGBAlphaBitMask : 0 };
    DWORD bytes = pf->dwRGBBitCount / 8, x, y;
    int shift[4], width[4], c;
    uint8_t *rgba = malloc((size_t)w * h * 4);
    for (c = 0; c < 4; c++) {
        shift[c] = width[c] = 0;
        if (masks[c]) {
            while (!((masks[c] >> shift[c]) & 1)) shift[c]++;
            while ((masks[c] >> (shift[c] + width[c])) & 1) width[c]++;
        }
    }
    if (rgba && (pf->dwFlags & DDPF_RGB) && (bytes == 2 || bytes == 4)) {
        for (y = 0; y < h; y++) {
            const BYTE *row = pixels + y * pitch;
            uint8_t *out = rgba + (size_t)y * w * 4;
            for (x = 0; x < w; x++) {
                DWORD px = bytes == 2 ? *(const WORD *)(row + x * 2) : *(const DWORD *)(row + x * 4);
                for (c = 0; c < 4; c++) {
                    DWORD max = (1u << width[c]) - 1;
                    out[x * 4 + c] = masks[c] ? (uint8_t)(((px & masks[c]) >> shift[c]) * 255 / max) : 255;
                }
            }
        }
        if (g_dump_textures) dump_texture(e, rgba, w, h);
        e->texture = vkr_texture_set(e->texture, (int)w, (int)h, rgba);
        if (e->texture && e->maps_state == 3) { /* its map: loaded once, tied to the texture while that is new */
            const char *name = scene_texture_name(e->key, e->last_src, (unsigned long)g_frame_no);
            if (!e->maps && name && e->ground_map) { /* road or pavement: joints and wheel tracks, found in the picture itself */
                int mw = 0, mh = 0;
                char what[64];
                uint8_t *m = ground_map(rgba, (int)w, (int)h, name, &mw, &mh, what, sizeof(what));
                static int told;
                if (m) { e->maps = vkr_texture_set(0, mw, mh, m); free(m); st_ground_maps++; }
                if (told < 40) { told++; log_printf("vkr: ground map for %s (%lux%lu): %s", name, (unsigned long)w, (unsigned long)h, m ? what : "nothing found"); }
            } else
            if (!e->maps && name) e->maps = load_maps(name);
            if (e->maps && vkr_texture_maps(e->texture, e->maps)) { e->maps_state = 2; st_maps_loaded++; }
            else if (!e->maps) e->maps_state = 1;
            /* else: the texture was not new (its pixels were replaced in place): made again at its next use, below */
            else { vkr_texture_free(e->texture); e->texture = 0; }
        }
        st_tex_uploads++;
        e->stale = e->texture == 0; /* failed: try again at the next use */
    } else {
        static int said;
        if (!said++) log_printf("vkr: texture format not handled (%lu bits, flags %lx)", pf->dwRGBBitCount, pf->dwFlags);
        e->stale = 0;
    }
    free(rgba);
}

/* The renderer's texture for a Direct3D texture, brought up to date if the game changed it. */
static uint32_t texture_for(IDirectDrawSurface7 *s)
{
    tex_entry *e;
    DDSURFACEDESC2 sd;
    LONGLONG t_tex;
    if (!s) return 0;
    hook_surface_vtable(s);
    e = tex_find(s, 1);
    if (!e) return 0;
    if (g_test_rename && e->name_frame != (unsigned long)g_frame_no) { e->named = 0; e->name_tries = 0; } /* test aid: ask every frame */
    if (!e->named && e->name_tries < 6 && e->name_frame != (unsigned long)g_frame_no) {
        /* Ask for the game's name, once a frame for a few frames (it may not be listed yet).
         * Water is told by it: s_ocean..., s_water, s_pond... (fountains and ponds), s_thames...
         * (London): the four families of 30 numbered pictures named s_ in the texture archive. */
        const char *name = scene_texture_name(s, e->last_src, (unsigned long)g_frame_no);
        e->name_frame = (unsigned long)g_frame_no;
        e->name_tries++;
        if (name) {
            int water = !_strnicmp(name, "s_ocean", 7) || !_strnicmp(name, "s_water", 7) || !_strnicmp(name, "s_thames", 8) || !_strnicmp(name, "s_pond", 6);
            /* the buildings' see-through panes (the game's textures s_glass, s_glass_light, glass_light: mostly half transparent) */
            int glass = !_strnicmp(name, "s_glass", 7) || !_stricmp(name, "glass_light");
            /* roads, pavements, grass: the game's names r<digit>..., r_..., rinter, rfwy, rxwalk, swalk, s_asphalt, s_concrt, s_grass */
            int ground = (name[0] == 'r' || name[0] == 'R') && ((name[1] >= '0' && name[1] <= '9') || name[1] == '_' || !_strnicmp(name, "rinter", 6) || !_strnicmp(name, "rfwy", 4) || !_strnicmp(name, "rxwalk", 6));
            ground = ground || !_strnicmp(name, "swalk", 5) || !_strnicmp(name, "s_asphalt", 9) || !_strnicmp(name, "s_concrt", 8) || !_strnicmp(name, "s_grass", 7);
            /* palms and trees: palm..., tree..., p_tree... */
            int plant = !_strnicmp(name, "palm", 4) || !_strnicmp(name, "tree", 4) || !_strnicmp(name, "p_tree", 6);
            e->named = 1;
            uint32_t id = 2166136261u; const char *q;
            for (q = name; *q; q++) id = (id ^ (unsigned char)*q) * 16777619u;
            if (!id) id = 1;
            if (!e->name) st_tex_named++;
            else if (e->name != id) {
                static int told;
                st_tex_renamed++;
                if (told < 6) { told++; log_printf("vkr: a surface now holds another texture of the game's: %s%s", name, water != (e->material == VKR_MAT_WATER) ? " (water or not: changed)" : ""); }
            }
            e->name = id;
            if (water && e->material != VKR_MAT_WATER) { static int said; if (said < 8) { said++; log_printf("vkr: water texture: %s", name); } }
            if (glass && e->material != VKR_MAT_GLASS) { static int said; if (said < 4) { said++; log_printf("vkr: glass texture: %s", name); } }
            e->material = water ? VKR_MAT_WATER : glass ? VKR_MAT_GLASS : ground ? VKR_MAT_GROUND : plant ? (!_strnicmp(name, "palm", 4) ? VKR_MAT_PALM : VKR_MAT_PLANT) : VKR_MAT_NONE;
            if (g_maps_live) { /* its surface-detail map: decided once per picture (vkr_texmaps.h), anew when the surface holds another */
                char path[MAX_PATH];
                int from_file = maps_path(path, sizeof(path), name);
                int what = texmaps_on_name(e->maps_state, e->maps_name, id, from_file || ground);
                if (what != TEXMAPS_KEEP) {
                    if (e->maps_state >= 2) st_maps_changed++;
                    if (e->maps) { vkr_texture_free(e->maps); e->maps = 0; } /* the map of the picture before */
                    e->maps_name = id;
                    e->ground_map = !from_file && ground;
                    if (what == TEXMAPS_NONE) { e->maps_state = 1; st_maps_missing++; }
                    else { /* made again: with its map, or without the one it carries */
                        e->maps_state = what == TEXMAPS_LOAD ? 3 : 1;
                        if (e->texture) { vkr_texture_free(e->texture); e->texture = 0; }
                        e->stale = 1;
                    }
                }
            }
            e->glow = !_stricmp(name, "s_yel_glow") ? GLOW_LAMP : !_stricmp(name, "s_red_glow") ? GLOW_SIG_RED : !_stricmp(name, "s_grn_glow") ? GLOW_SIG_GRN :
                      !_strnicmp(name, "s_red_glow", 10) || !_strnicmp(name, "s_grn_glow", 10) ? GLOW_SIGNAL :
                      !_stricmp(name, "lt_glow") ? GLOW_HEAD : !_strnicmp(name, "fxltglowred", 11) ? GLOW_TAIL :
                      !_stricmp(name, "fxltglow") || !_stricmp(name, "s_fxltglow") || !_stricmp(name, "s_ltglow") || !_stricmp(name, "glowcircle") ? GLOW_LAMP_WHITE : GLOW_NONE;
        } else if (e->name_tries == 6) { if (!e->name) st_tex_unnamed++; e->material = VKR_MAT_NONE; e->glow = GLOW_NONE; e->name = 0; }
    }
    if (!e->stale) return e->texture;
    t_tex = now_us();
    if (e->have_raw) {
        upload_pixels(e, e->raw, e->raw_pitch, e->raw_w, e->raw_h, &e->raw_pf);
    } else {
        /* Slow path: read the texture itself, which may mean fetching it from video memory. */
        memset(&sd, 0, sizeof(sd));
        sd.dwSize = sizeof(sd);
        g_own_lock = 1;
        if (SUCCEEDED(IDirectDrawSurface7_Lock(s, NULL, &sd, DDLOCK_READONLY | DDLOCK_WAIT, NULL))) {
            upload_pixels(e, sd.lpSurface, (DWORD)sd.lPitch, sd.dwWidth, sd.dwHeight, &sd.ddpfPixelFormat);
            IDirectDrawSurface7_Unlock(s, NULL);
        }
        g_own_lock = 0;
        st_slow_reads++;
        st_why[e->last_src ? 7 : 6]++;
    }
    t_tex = now_us() - t_tex;
    if (t_tex > mx_tex) mx_tex = t_tex;
    return e->texture;
}

/* The game loads a texture: Load(destination in video memory, source in system memory).
 * Keep a copy of the source's top level; it is what the destination now shows. */
static void remember_load(IDirectDrawSurface7 *dst, POINT *pt, IDirectDrawSurface7 *src, RECT *r)
{
    tex_entry *e = tex_find(dst, 1);
    DDSURFACEDESC2 sd, dd;
    LONGLONG t0 = now_us();
    int ok = 0;
    if (!e) return;
    st_by_cause[3]++;
    e->stale = 1;
    e->named = 0; e->name_tries = 0;
    memset(&dd, 0, sizeof(dd)); dd.dwSize = sizeof(dd);
    memset(&sd, 0, sizeof(sd)); sd.dwSize = sizeof(sd);
    if (!src) st_why[0]++;
    else if (FAILED(IDirectDrawSurface7_GetSurfaceDesc(dst, &dd))) st_why[2]++;
    else {
        g_own_lock = 1;
        if (SUCCEEDED(IDirectDrawSurface7_Lock(src, NULL, &sd, DDLOCK_READONLY | DDLOCK_WAIT, NULL))) {
            LONG x0 = r ? r->left : 0, y0 = r ? r->top : 0, x1 = r ? r->right : (LONG)sd.dwWidth, y1 = r ? r->bottom : (LONG)sd.dwHeight;
            LONG dx = pt ? pt->x : 0, dy = pt ? pt->y : 0, y;
            DWORD bytes = sd.ddpfPixelFormat.dwRGBBitCount / 8;
            int whole = dx == 0 && dy == 0 && x0 == 0 && y0 == 0 && x1 == (LONG)dd.dwWidth && y1 == (LONG)dd.dwHeight &&
                        sd.dwWidth == dd.dwWidth && sd.dwHeight == dd.dwHeight;
            if (whole) {
                keep_pixels(e, sd.lpSurface, sd.dwWidth, sd.dwHeight, (DWORD)sd.lPitch, &sd.ddpfPixelFormat);
                ok = e->have_raw;
                st_why[5]++;
            } else if (e->have_raw && bytes && e->raw_pf.dwRGBBitCount == sd.ddpfPixelFormat.dwRGBBitCount && e->raw_w == dd.dwWidth && e->raw_h == dd.dwHeight &&
                       x0 >= 0 && y0 >= 0 && x1 <= (LONG)sd.dwWidth && y1 <= (LONG)sd.dwHeight && dx >= 0 && dy >= 0 &&
                       dx + (x1 - x0) <= (LONG)e->raw_w && dy + (y1 - y0) <= (LONG)e->raw_h) {
                /* part of the texture replaced: patch our copy the same way */
                for (y = 0; y < y1 - y0; y++)
                    memcpy(e->raw + (size_t)(dy + y) * e->raw_pitch + (size_t)dx * bytes,
                           (const BYTE *)sd.lpSurface + (size_t)(y0 + y) * sd.lPitch + (size_t)x0 * bytes, (size_t)(x1 - x0) * bytes);
                ok = 1;
                st_why[1]++;
            } else {
                static int said;
                if (said < 4) { said++; log_printf("vkr: Load not followed: source %lux%lu, destination %lux%lu, rect %ld,%ld-%ld,%ld to %ld,%ld, have copy %d", sd.dwWidth, sd.dwHeight, dd.dwWidth, dd.dwHeight, x0, y0, x1, y1, dx, dy, e->have_raw); }
                st_why[4]++;
            }
            IDirectDrawSurface7_Unlock(src, NULL);
        } else {
            st_why[3]++;
        }
        g_own_lock = 0;
    }
    if (!ok) e->have_raw = 0; /* not followed: read the texture itself when it is used */
    if (e->last_src == src) st_same_src++;
    e->last_src = src;
    st_load_time += now_us() - t0;
}

static const BYTE *vb_contents(IDirect3DVertexBuffer7 *vb, DWORD *fvf, DWORD *stride, DWORD *count)
{
    vb_entry *e;
    hook_vb_vtable(vb);
    e = vb_find(vb, 1);
    if (!e) return NULL;
    if (e->stale) {
        LONGLONG t_vb = now_us();
        D3DVERTEXBUFFERDESC desc;
        void *data = NULL;
        DWORD size = 0, s = 0;
        memset(&desc, 0, sizeof(desc));
        desc.dwSize = sizeof(desc);
        if (FAILED(IDirect3DVertexBuffer7_GetVertexBufferDesc(vb, &desc))) return NULL;
        switch (desc.dwFVF & D3DFVF_POSITION_MASK) { case D3DFVF_XYZ: s = 12; break; case D3DFVF_XYZRHW: s = 16; break; default: return NULL; }
        if (desc.dwFVF & D3DFVF_NORMAL) s += 12;
        if (desc.dwFVF & D3DFVF_RESERVED1) s += 4;
        if (desc.dwFVF & D3DFVF_DIFFUSE) s += 4;
        if (desc.dwFVF & D3DFVF_SPECULAR) s += 4;
        s += 8 * ((desc.dwFVF & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT);
        g_own_lock = 1;
        if (SUCCEEDED(IDirect3DVertexBuffer7_Lock(vb, DDLOCK_READONLY | DDLOCK_WAIT, &data, &size)) && data) {
            BYTE *copy = realloc(e->data, (size_t)desc.dwNumVertices * s);
            if (copy) {
                memcpy(copy, data, (size_t)desc.dwNumVertices * s);
                e->data = copy; e->fvf = desc.dwFVF; e->stride = s; e->count = desc.dwNumVertices; e->stale = 0;
                st_vb_copies++;
            }
            IDirect3DVertexBuffer7_Unlock(vb);
        }
        g_own_lock = 0;
        t_vb = now_us() - t_vb;
        if (t_vb > mx_vb) mx_vb = t_vb;
        if (e->stale) return NULL;
    }
    *fvf = e->fvf; *stride = e->stride; *count = e->count;
    return e->data;
}

/* ---- state ---- */
static void read_state(IDirect3DDevice7 *d)
{
    DWORD i;
    for (i = 0; i < 256; i++) { s_rs[i] = 0; IDirect3DDevice7_GetRenderState(d, (D3DRENDERSTATETYPE)i, &s_rs[i]); }
    for (i = 0; i < 40; i++) { s_tss0[i] = 0; IDirect3DDevice7_GetTextureStageState(d, 0, (D3DTEXTURESTAGESTATETYPE)i, &s_tss0[i]); }
    for (i = 0; i < 40; i++) { s_tss1[i] = 0; IDirect3DDevice7_GetTextureStageState(d, 1, (D3DTEXTURESTAGESTATETYPE)i, &s_tss1[i]); }
    s_tex0 = NULL;
    if (SUCCEEDED(IDirect3DDevice7_GetTexture(d, 0, &s_tex0)) && s_tex0) IDirectDrawSurface7_Release(s_tex0);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_WORLD, &s_world);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_VIEW, &s_view);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_PROJECTION, &s_proj);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_TEXTURE0, &s_texmat);
    IDirect3DDevice7_GetMaterial(d, &s_mat);
    IDirect3DDevice7_GetViewport(d, &s_viewport);
    for (i = 0; i < 8; i++) {
        s_light_on[i] = FALSE;
        memset(&s_light[i], 0, sizeof(s_light[i]));
        if (SUCCEEDED(IDirect3DDevice7_GetLightEnable(d, i, &s_light_on[i])) && s_light_on[i]) IDirect3DDevice7_GetLight(d, i, &s_light[i]);
    }
    g_state_dev = d;
}

static HRESULT WINAPI my_SetRenderState(IDirect3DDevice7 *d, D3DRENDERSTATETYPE s, DWORD v)
{ if ((DWORD)s < 256) { if (s == D3DRENDERSTATE_AMBIENT && s_rs[s] != v) s_lights_changed = 1; s_rs[s] = v; } return real_SetRenderState(d, s, v); }
static HRESULT WINAPI my_SetTextureStageState(IDirect3DDevice7 *d, DWORD stage, D3DTEXTURESTAGESTATETYPE s, DWORD v)
{ if (stage == 0 && (DWORD)s < 40) s_tss0[s] = v; if (stage == 1 && (DWORD)s < 40) s_tss1[s] = v; return real_SetTextureStageState(d, stage, s, v); }
static HRESULT WINAPI my_SetTexture(IDirect3DDevice7 *d, DWORD stage, IDirectDrawSurface7 *t)
{ if (stage == 0) s_tex0 = t; return real_SetTexture(d, stage, t); }
static D3DMATRIX *matrix_slot(D3DTRANSFORMSTATETYPE which)
{ return which == D3DTRANSFORMSTATE_WORLD ? &s_world : which == D3DTRANSFORMSTATE_VIEW ? &s_view : which == D3DTRANSFORMSTATE_PROJECTION ? &s_proj :
         which == D3DTRANSFORMSTATE_TEXTURE0 ? &s_texmat : NULL; }
static HRESULT WINAPI my_SetTransform(IDirect3DDevice7 *d, D3DTRANSFORMSTATETYPE which, D3DMATRIX *m)
{ D3DMATRIX *slot = matrix_slot(which); if (slot && m) *slot = *m; return real_SetTransform(d, which, m); }
static HRESULT WINAPI my_MultiplyTransform(IDirect3DDevice7 *d, D3DTRANSFORMSTATETYPE which, D3DMATRIX *m)
{
    HRESULT hr = real_MultiplyTransform(d, which, m);
    D3DMATRIX *slot = matrix_slot(which);
    if (slot) IDirect3DDevice7_GetTransform(d, which, slot);
    return hr;
}
static HRESULT WINAPI my_SetMaterial(IDirect3DDevice7 *d, D3DMATERIAL7 *m)
{ if (m) s_mat = *m; return real_SetMaterial(d, m); }
static HRESULT WINAPI my_SetLight(IDirect3DDevice7 *d, DWORD i, D3DLIGHT7 *l)
{ if (i < 8 && l) { if (memcmp(&s_light[i], l, sizeof(*l))) s_lights_changed = 1; s_light[i] = *l; } return real_SetLight(d, i, l); }
static HRESULT WINAPI my_LightEnable(IDirect3DDevice7 *d, DWORD i, BOOL on)
{ if (i < 8) { if (!s_light_on[i] != !on) s_lights_changed = 1; s_light_on[i] = on; } return real_LightEnable(d, i, on); }
static HRESULT WINAPI my_Load(IDirect3DDevice7 *d, IDirectDrawSurface7 *dst, POINT *pt, IDirectDrawSurface7 *src, RECT *r, DWORD flags)
{
    HRESULT hr = real_Load(d, dst, pt, src, r, flags);
    if (dst) { hook_surface_vtable(dst); remember_load(dst, pt, src, r); }
    return hr;
}

/* [vkr] Verify: compare what we remembered with what Direct3D reports, for a few frames. */
static void verify_state(IDirect3DDevice7 *d)
{
    static const D3DRENDERSTATETYPE check[] = { D3DRENDERSTATE_ZENABLE, D3DRENDERSTATE_ZWRITEENABLE, D3DRENDERSTATE_ALPHABLENDENABLE,
        D3DRENDERSTATE_SRCBLEND, D3DRENDERSTATE_DESTBLEND, D3DRENDERSTATE_ALPHATESTENABLE, D3DRENDERSTATE_ALPHAREF, D3DRENDERSTATE_LIGHTING,
        D3DRENDERSTATE_CULLMODE, D3DRENDERSTATE_AMBIENT };
    IDirectDrawSurface7 *t = NULL;
    D3DMATRIX m;
    D3DMATERIAL7 mat;
    DWORD v, i;
    int bad = 0;
    for (i = 0; i < sizeof(check) / sizeof(check[0]); i++) { v = 0; IDirect3DDevice7_GetRenderState(d, check[i], &v); bad += v != s_rs[check[i]]; }
    v = 0; IDirect3DDevice7_GetTextureStageState(d, 0, D3DTSS_COLOROP, &v); bad += v != s_tss0[D3DTSS_COLOROP];
    if (SUCCEEDED(IDirect3DDevice7_GetTexture(d, 0, &t)) && t) IDirectDrawSurface7_Release(t);
    bad += t != s_tex0;
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_WORLD, &m); bad += memcmp(&m, &s_world, sizeof(m)) != 0;
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_VIEW, &m); bad += memcmp(&m, &s_view, sizeof(m)) != 0;
    IDirect3DDevice7_GetMaterial(d, &mat); bad += memcmp(&mat, &s_mat, sizeof(mat)) != 0;
    st_mismatch += bad;
}

/* ---- capture ---- */
static int reserve(void **p, uint32_t *cap, uint32_t need, size_t item)
{
    void *q;
    uint32_t n = *cap ? *cap : 4096;
    if (need <= *cap) return 1;
    while (n < need) n *= 2;
    q = realloc(*p, (size_t)n * item);
    if (!q) return 0;
    *p = q; *cap = n;
    return 1;
}

/* Walls drawn twice. The game draws a building front and then, in the same plane, a strip
 * that fills the gap down to sloping ground, often with the same texture mapped
 * differently. With "less or equal" and its coarse depth buffer the later draw won. Our
 * depth buffer is fine enough to tell the two apart by rounding noise, so they flicker.
 * Each later opaque draw in a plane already drawn in this frame is therefore brought
 * nearer by a small depth bias that grows at flat angles. F8 switches this off and on. */
#define NPLANES 4096
#define NBOXES 8192
#define MAX_LAYER 7
static struct { float n[3], d; uint16_t first_box, next; } g_planes[NPLANES];
static struct { float lo[3], hi[3]; uint16_t next; uint8_t layer; } g_boxes[NBOXES]; /* pieces drawn in a plane */
static uint16_t g_plane_head[1024]; static uint32_t g_nplanes, g_nboxes;
static int g_layer_walls = 1; static LONG st_layered;

/* The layer for an opaque piece: one above the highest earlier piece in its plane that it
 * really overlaps, 0 if it overlaps none (pieces merely stacked or side by side). */
static int wall_layer(const vkr_vertex *a, const vkr_vertex *b, const vkr_vertex *c, const vkr_vertex *verts, uint32_t nverts)
{
    float u[3] = { b->pos[0] - a->pos[0], b->pos[1] - a->pos[1], b->pos[2] - a->pos[2] }, v[3] = { c->pos[0] - a->pos[0], c->pos[1] - a->pos[1], c->pos[2] - a->pos[2] };
    float n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
    float len = (float)sqrt((double)(n[0] * n[0] + n[1] * n[1] + n[2] * n[2])), dist, lo[3], hi[3];
    int cell, k, layer = 0, plane = 0, axis;
    uint32_t q;
    uint16_t i;
    if (len < 1e-4f || !nverts) return 0;
    n[0] /= len; n[1] /= len; n[2] /= len;
    if (n[1] > 0.5f || n[1] < -0.5f) return 0; /* walls only: ground pieces share planes all the time */
    if (n[0] < -1e-3f || (n[0] <= 1e-3f && n[2] < 0)) { n[0] = -n[0]; n[1] = -n[1]; n[2] = -n[2]; } /* either winding */
    dist = n[0] * a->pos[0] + n[1] * a->pos[1] + n[2] * a->pos[2];
    for (axis = 0; axis < 3; axis++) lo[axis] = hi[axis] = verts[0].pos[axis];
    for (q = 1; q < nverts; q++)
        for (axis = 0; axis < 3; axis++) {
            if (verts[q].pos[axis] < lo[axis]) lo[axis] = verts[q].pos[axis];
            if (verts[q].pos[axis] > hi[axis]) hi[axis] = verts[q].pos[axis];
        }
    cell = (int)floor((double)dist);
    for (k = -1; k <= 1 && !plane; k++)
        for (i = g_plane_head[(uint32_t)((cell + k) * 2654435761u) >> 22]; i; i = g_planes[i].next) {
            float dot = n[0] * g_planes[i].n[0] + n[1] * g_planes[i].n[1] + n[2] * g_planes[i].n[2], dd = dist - g_planes[i].d;
            if (dot > 0.99995f && dd < 0.03f && dd > -0.03f) { plane = i; break; }
        }
    if (!plane) {
        uint32_t h = (uint32_t)(cell * 2654435761u) >> 22;
        if (g_nplanes + 1 >= NPLANES) return 0;
        plane = (int)++g_nplanes;
        g_planes[plane].n[0] = n[0]; g_planes[plane].n[1] = n[1]; g_planes[plane].n[2] = n[2]; g_planes[plane].d = dist;
        g_planes[plane].first_box = 0; g_planes[plane].next = g_plane_head[h]; g_plane_head[h] = (uint16_t)plane;
    }
    for (i = g_planes[plane].first_box; i; i = g_boxes[i].next) {
        int wide = 0;
        for (axis = 0; axis < 3; axis++) {
            float ext = (hi[axis] < g_boxes[i].hi[axis] ? hi[axis] : g_boxes[i].hi[axis]) - (lo[axis] > g_boxes[i].lo[axis] ? lo[axis] : g_boxes[i].lo[axis]);
            if (ext < -0.01f) { wide = -1; break; }
            if (ext > 0.02f) wide++;
        }
        if (wide >= 2 && g_boxes[i].layer >= layer) layer = g_boxes[i].layer + 1; /* overlaps over an area, not just along an edge */
    }
    if (layer > MAX_LAYER) layer = MAX_LAYER;
    if (g_nboxes + 1 < NBOXES) {
        i = (uint16_t)++g_nboxes;
        memcpy(g_boxes[i].lo, lo, sizeof(lo)); memcpy(g_boxes[i].hi, hi, sizeof(hi));
        g_boxes[i].layer = (uint8_t)layer; g_boxes[i].next = g_planes[plane].first_box; g_planes[plane].first_box = i;
    }
    return layer;
}

/* Which layer an opaque wall piece got, by its first triangle's corner positions: what the
 * game blends over that piece afterwards (its shadow pass) has exactly the same corners
 * and must sit exactly on it, neither in front of a later piece nor behind its own. */
#define NPIECES 8192 /* power of two */
static struct { uint32_t h1, h2, stamp; uint8_t layer; } g_pieces[NPIECES];
static uint32_t g_piece_stamp = 1;

static void piece_key(const vkr_vertex *a, const vkr_vertex *b, const vkr_vertex *c, uint32_t *h1, uint32_t *h2)
{
    uint32_t w[9], x = 2166136261u, y = 0x9E3779B9u;
    int i;
    memcpy(w, a->pos, 12); memcpy(w + 3, b->pos, 12); memcpy(w + 6, c->pos, 12);
    for (i = 0; i < 9; i++) { x = (x ^ w[i]) * 16777619u; y = (y + w[i]) * 2246822519u; y ^= y >> 15; }
    *h1 = x; *h2 = y | 1;
}

static void piece_put(const vkr_vertex *a, const vkr_vertex *b, const vkr_vertex *c, int layer)
{
    uint32_t h1, h2, i, n;
    piece_key(a, b, c, &h1, &h2);
    for (i = h1 & (NPIECES - 1), n = 0; n < 16; i = (i + 1) & (NPIECES - 1), n++)
        if (g_pieces[i].stamp != g_piece_stamp || (g_pieces[i].h1 == h1 && g_pieces[i].h2 == h2)) {
            g_pieces[i].h1 = h1; g_pieces[i].h2 = h2; g_pieces[i].stamp = g_piece_stamp; g_pieces[i].layer = (uint8_t)layer;
            return;
        }
}

static int piece_get(const vkr_vertex *a, const vkr_vertex *b, const vkr_vertex *c)
{
    uint32_t h1, h2, i, n;
    piece_key(a, b, c, &h1, &h2);
    for (i = h1 & (NPIECES - 1), n = 0; n < 16 && g_pieces[i].stamp == g_piece_stamp; i = (i + 1) & (NPIECES - 1), n++)
        if (g_pieces[i].h1 == h1 && g_pieces[i].h2 == h2) return g_pieces[i].layer;
    return 0;
}

/* ---- what the shaders do not reproduce ----
 * The renderer knows one way of drawing: texture times colour, alpha or additive blending,
 * "less or equal" depth, linear vertex fog, directional lights, material colours. Every
 * state combination outside that is logged once and counted, so a condition the game only
 * uses at night or in rain shows up in the log instead of as a subtly wrong picture. */
enum { U_BLEND = 1, U_ZFUNC = 2, U_ALPHAFUNC = 4, U_COLOROP = 8, U_ALPHAOP = 16, U_STAGE1 = 32, U_FOG = 64, U_SPECULAR = 128,
       U_LIGHTS = 256, U_VERTEXCOLOUR = 512, U_TEXGEN = 1024 };
static struct { DWORD why, v[12]; LONG n; } g_unhandled[48];
static int g_nunhandled; static LONG st_unhandled;

static int is_tex_times_colour(DWORD op, DWORD a1, DWORD a2)
{
    a1 &= D3DTA_SELECTMASK; a2 &= D3DTA_SELECTMASK;
    return op == D3DTOP_MODULATE && ((a1 == D3DTA_TEXTURE && (a2 == D3DTA_DIFFUSE || a2 == D3DTA_CURRENT)) ||
                                     (a2 == D3DTA_TEXTURE && (a1 == D3DTA_DIFFUSE || a1 == D3DTA_CURRENT)));
}

static void check_state(DWORD fvf, int textured)
{
    DWORD why = 0, v[12], i;
    int blend = s_rs[D3DRENDERSTATE_ALPHABLENDENABLE] != 0, lit = s_rs[D3DRENDERSTATE_LIGHTING] != 0, k;
    DWORD sb = s_rs[D3DRENDERSTATE_SRCBLEND], db = s_rs[D3DRENDERSTATE_DESTBLEND], tci = s_tss0[D3DTSS_TEXCOORDINDEX] & 0xFFFF0000u, lights = 0;
    if (blend && !((sb == D3DBLEND_SRCALPHA && db == D3DBLEND_INVSRCALPHA) || (sb == D3DBLEND_ONE && db == D3DBLEND_ONE))) why |= U_BLEND;
    if (s_rs[D3DRENDERSTATE_ZENABLE] && s_rs[D3DRENDERSTATE_ZFUNC] != D3DCMP_LESSEQUAL) why |= U_ZFUNC;
    if (s_rs[D3DRENDERSTATE_ALPHATESTENABLE] && s_rs[D3DRENDERSTATE_ALPHAFUNC] != D3DCMP_GREATER) why |= U_ALPHAFUNC;
    if (textured) {
        if (!is_tex_times_colour(s_tss0[D3DTSS_COLOROP], s_tss0[D3DTSS_COLORARG1], s_tss0[D3DTSS_COLORARG2])) why |= U_COLOROP;
        if ((blend || s_rs[D3DRENDERSTATE_ALPHATESTENABLE]) && !is_tex_times_colour(s_tss0[D3DTSS_ALPHAOP], s_tss0[D3DTSS_ALPHAARG1], s_tss0[D3DTSS_ALPHAARG2])) why |= U_ALPHAOP;
        if (tci && tci != D3DTSS_TCI_CAMERASPACENORMAL) why |= U_TEXGEN;
        if (!tci && (s_tss0[D3DTSS_TEXTURETRANSFORMFLAGS] & 0xFF) != D3DTTFF_DISABLE) why |= U_TEXGEN;
    }
    if (s_tss1[D3DTSS_COLOROP] != D3DTOP_DISABLE) why |= U_STAGE1;
    if (s_rs[D3DRENDERSTATE_FOGENABLE] &&
        !(s_rs[D3DRENDERSTATE_FOGTABLEMODE] == D3DFOG_NONE && s_rs[D3DRENDERSTATE_FOGVERTEXMODE] == D3DFOG_LINEAR)) why |= U_FOG;
    if (s_rs[D3DRENDERSTATE_SPECULARENABLE]) why |= U_SPECULAR;
    if (lit) {
        int n = 0;
        for (i = 0; i < 8; i++) if (s_light_on[i]) { lights |= (s_light[i].dltType & 0xF) << (4 * i); n++; if (s_light[i].dltType != D3DLIGHT_DIRECTIONAL) why |= U_LIGHTS; }
        if (n > 4) why |= U_LIGHTS;
        for (i = 0; i < 8; i++) if (s_light_on[i] && (s_light[i].dcvAmbient.r != 0.0f || s_light[i].dcvAmbient.g != 0.0f || s_light[i].dcvAmbient.b != 0.0f)) why |= U_LIGHTS;
        /* handled: the diffuse colour taken from the vertex (source 1) or the material (0); ambient and emissive from the material */
        if (s_rs[D3DRENDERSTATE_COLORVERTEX] && (s_rs[D3DRENDERSTATE_AMBIENTMATERIALSOURCE] != D3DMCS_MATERIAL || s_rs[D3DRENDERSTATE_EMISSIVEMATERIALSOURCE] != D3DMCS_MATERIAL ||
                                                 s_rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE] > D3DMCS_COLOR1)) why |= U_VERTEXCOLOUR;
    }
    if (!why) return;
    st_unhandled++;
    v[0] = blend ? sb | (db << 8) : 0; v[1] = s_rs[D3DRENDERSTATE_ZFUNC]; v[2] = s_rs[D3DRENDERSTATE_ALPHAFUNC];
    v[3] = s_tss0[D3DTSS_COLOROP] | (s_tss0[D3DTSS_COLORARG1] << 8) | (s_tss0[D3DTSS_COLORARG2] << 16);
    v[4] = s_tss0[D3DTSS_ALPHAOP] | (s_tss0[D3DTSS_ALPHAARG1] << 8) | (s_tss0[D3DTSS_ALPHAARG2] << 16);
    v[5] = s_tss1[D3DTSS_COLOROP]; v[6] = s_rs[D3DRENDERSTATE_FOGTABLEMODE] | (s_rs[D3DRENDERSTATE_FOGVERTEXMODE] << 8);
    v[7] = lights; v[8] = fvf; v[9] = tci | (s_tss0[D3DTSS_TEXTURETRANSFORMFLAGS] & 0xFF); v[10] = (DWORD)textured; v[11] = s_rs[D3DRENDERSTATE_SPECULARENABLE];
    for (k = 0; k < g_nunhandled; k++) if (g_unhandled[k].why == why && !memcmp(g_unhandled[k].v, v, sizeof(v))) { g_unhandled[k].n++; return; }
    if (g_nunhandled == 48) return;
    g_unhandled[k].why = why; memcpy(g_unhandled[k].v, v, sizeof(v)); g_unhandled[k].n = 1; g_nunhandled++;
    log_printf("vkr: STATE NOT REPRODUCED (%s%s%s%s%s%s%s%s%s%s%s): blend src %lu dest %lu, depth func %lu, alpha func %lu, colour op %lu args %lx %lx, alpha op %lu args %lx %lx, "
               "stage 1 op %lu, fog table %lu vertex %lu, light types %lx, vertex format %lx, texture coordinates %lx, textured %lu, specular %lu, draw %lu of the frame",
               (why & U_BLEND) ? "blend " : "", (why & U_ZFUNC) ? "depth-func " : "", (why & U_ALPHAFUNC) ? "alpha-func " : "", (why & U_COLOROP) ? "colour-op " : "",
               (why & U_ALPHAOP) ? "alpha-op " : "", (why & U_STAGE1) ? "second-texture " : "", (why & U_FOG) ? "fog-mode " : "", (why & U_SPECULAR) ? "specular " : "",
               (why & U_LIGHTS) ? "lights " : "", (why & U_VERTEXCOLOUR) ? "material-colour-sources " : "", (why & U_TEXGEN) ? "texture-coordinates " : "",
               sb, db, v[1], v[2], s_tss0[D3DTSS_COLOROP], s_tss0[D3DTSS_COLORARG1], s_tss0[D3DTSS_COLORARG2], s_tss0[D3DTSS_ALPHAOP], s_tss0[D3DTSS_ALPHAARG1], s_tss0[D3DTSS_ALPHAARG2],
               v[5], s_rs[D3DRENDERSTATE_FOGTABLEMODE], s_rs[D3DRENDERSTATE_FOGVERTEXMODE], lights, fvf, v[9], v[10], v[11], (unsigned long)f_ndraws);
    log_printf("vkr:   colour from vertices %lu, sources diffuse %lu ambient %lu emissive %lu specular %lu; material diffuse %.2f %.2f %.2f %.2f ambient %.2f %.2f %.2f emissive %.2f %.2f %.2f; ambient light %06lx; world offset %.1f %.1f %.1f",
               s_rs[D3DRENDERSTATE_COLORVERTEX], s_rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE], s_rs[D3DRENDERSTATE_AMBIENTMATERIALSOURCE], s_rs[D3DRENDERSTATE_EMISSIVEMATERIALSOURCE], s_rs[D3DRENDERSTATE_SPECULARMATERIALSOURCE],
               (double)s_mat.diffuse.r, (double)s_mat.diffuse.g, (double)s_mat.diffuse.b, (double)s_mat.diffuse.a, (double)s_mat.ambient.r, (double)s_mat.ambient.g, (double)s_mat.ambient.b,
               (double)s_mat.emissive.r, (double)s_mat.emissive.g, (double)s_mat.emissive.b, s_rs[D3DRENDERSTATE_AMBIENT] & 0xFFFFFF, (double)s_world._41, (double)s_world._42, (double)s_world._43);
}

static int is_identity(const D3DMATRIX *m)
{
    static const float id[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    return !memcmp(m, id, sizeof(id));
}

static void capture(IDirect3DDevice7 *d, D3DPRIMITIVETYPE prim, DWORD fvf, DWORD stride, const BYTE *src, DWORD nverts, const WORD *idx, DWORD nidx)
{
    LONGLONG t0 = now_us();
    DWORD off_normal = 0, off_diffuse = 0, off_uv = 0, o = 12, n = idx ? nidx : nverts, ntri, nlines, nindex, i;
    uint32_t base = f_nverts, first = f_nidx;
    vkr_draw *dr;
    vkr_vertex *out;
    int has_normal = (fvf & D3DFVF_NORMAL) != 0, has_diffuse = (fvf & D3DFVF_DIFFUSE) != 0, has_uv = (fvf & D3DFVF_TEXCOUNT_MASK) != 0;
    if (g_report_at && g_frame_no == g_report_at) {
        DWORD v[14] = { s_rs[D3DRENDERSTATE_ZENABLE], s_rs[D3DRENDERSTATE_ZWRITEENABLE], s_rs[D3DRENDERSTATE_ZFUNC], s_rs[D3DRENDERSTATE_ZBIAS],
            s_rs[D3DRENDERSTATE_ALPHABLENDENABLE], s_rs[D3DRENDERSTATE_ALPHATESTENABLE], s_rs[D3DRENDERSTATE_ALPHAFUNC], s_rs[D3DRENDERSTATE_ALPHAREF],
            s_rs[D3DRENDERSTATE_FOGENABLE], s_rs[D3DRENDERSTATE_LIGHTING], s_tss0[D3DTSS_COLOROP], s_tss0[D3DTSS_ALPHAOP],
            s_tss0[D3DTSS_MAGFILTER] | (s_tss0[D3DTSS_MINFILTER] << 4) | (s_tss0[D3DTSS_MIPFILTER] << 8), s_tex0 != NULL };
        int k;
        for (k = 0; k < g_nreport && memcmp(g_report[k].v, v, sizeof(v)); k++) {}
        if (k < 64) { if (k == g_nreport) { memcpy(g_report[k].v, v, sizeof(v)); g_report[k].n = 0; g_nreport++; } g_report[k].n++; }
    }
    if (f_new_scene) { /* first draw of a scene: drop the previous frame */
        f_nverts = f_nidx = f_ndraws = 0; f_nglows = 0; f_npasses = 0; f_nsets = 0; s_lights_changed = 1; f_new_scene = 0;
        g_nplanes = 0; g_nboxes = 0; memset(g_plane_head, 0, sizeof(g_plane_head));
        g_piece_stamp++;
        base = first = 0;
    }
    if (g_verify_frames > 0) verify_state(d);
    ntri = prim == D3DPT_TRIANGLELIST ? n / 3 : (prim == D3DPT_TRIANGLESTRIP || prim == D3DPT_TRIANGLEFAN) ? (n >= 3 ? n - 2 : 0) : 0;
    nlines = prim == D3DPT_LINELIST ? n / 2 : prim == D3DPT_LINESTRIP ? (n >= 2 ? n - 1 : 0) : 0; /* the game's sparks */
    nindex = ntri ? ntri * 3 : nlines * 2;
    if ((fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ || !nindex || !src) { /* points, pre-transformed */
        static int said;
        if (said < 6) {
            said++;
            log_printf("vkr: draw not handled: primitive type %d, vertex format %lx, %lu vertices, %lu indices", (int)prim, fvf, nverts, nidx);
            if (src && (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZ && nverts >= 4) { /* what is it? where, how long, what colour, drawn how */
                const float *p0 = (const float *)src, *p1 = (const float *)(src + stride), *p2 = (const float *)(src + 2 * stride), *p3 = (const float *)(src + 3 * stride);
                DWORD col = 0; float cam[3], fwd[2];
                if (fvf & D3DFVF_DIFFUSE) memcpy(&col, src + 12 + ((fvf & D3DFVF_NORMAL) ? 12 : 0) + ((fvf & D3DFVF_RESERVED1) ? 4 : 0), 4);
                telemetry_camera(cam, fwd);
                log_printf("vkr:   vertices %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f, colour %08lx, world offset %.1f %.1f %.1f, camera %.1f %.1f %.1f",
                           (double)p0[0], (double)p0[1], (double)p0[2], (double)p1[0], (double)p1[1], (double)p1[2], (double)p2[0], (double)p2[1], (double)p2[2], (double)p3[0], (double)p3[1], (double)p3[2],
                           col, (double)s_world._41, (double)s_world._42, (double)s_world._43, (double)cam[0], (double)cam[1], (double)cam[2]);
                log_printf("vkr:   blend %lu (%lu, %lu), depth test %lu write %lu, texture %d, lighting %lu, fog %lu, after %lu draws of the frame",
                           s_rs[D3DRENDERSTATE_ALPHABLENDENABLE], s_rs[D3DRENDERSTATE_SRCBLEND], s_rs[D3DRENDERSTATE_DESTBLEND], s_rs[D3DRENDERSTATE_ZENABLE], s_rs[D3DRENDERSTATE_ZWRITEENABLE],
                           s_tex0 != NULL, s_rs[D3DRENDERSTATE_LIGHTING], s_rs[D3DRENDERSTATE_FOGENABLE], (unsigned long)f_ndraws);
            }
        }
        st_skipped++;
        return;
    }
    if (has_normal) { off_normal = o; o += 12; }
    if (fvf & D3DFVF_RESERVED1) o += 4;
    if (has_diffuse) { off_diffuse = o; o += 4; }
    if (fvf & D3DFVF_SPECULAR) o += 4;
    off_uv = o;
    if (!reserve((void **)&f_verts, &f_cap_verts, f_nverts + nverts, sizeof(*f_verts)) ||
        !reserve((void **)&f_idx, &f_cap_idx, f_nidx + nindex, sizeof(*f_idx)) ||
        !reserve((void **)&f_draws, &f_cap_draws, f_ndraws + 1, sizeof(*f_draws))) return;

    out = f_verts + f_nverts;
    for (i = 0; i < nverts; i++, src += stride, out++) {
        memcpy(out->pos, src, 12);
        if (has_normal) memcpy(out->normal, src + off_normal, 12); else memset(out->normal, 0, 12);
        if (has_diffuse) memcpy(out->bgra, src + off_diffuse, 4); else memset(out->bgra, 255, 4);
        if (has_uv) memcpy(out->uv, src + off_uv, 8); else memset(out->uv, 0, 8);
    }
    /* The game's shine on vehicles: texture coordinates made from the normal in camera
     * space, run through the texture matrix (two results). Done here, so the renderer
     * only ever sees plain coordinates. */
    if (has_normal && (s_tss0[D3DTSS_TEXCOORDINDEX] & 0xFFFF0000u) == D3DTSS_TCI_CAMERASPACENORMAL) {
        const float *w = &s_world._11, *v = &s_view._11, *t = &s_texmat._11;
        int transform = (s_tss0[D3DTSS_TEXTURETRANSFORMFLAGS] & 0xFF) != D3DTTFF_DISABLE;
        out = f_verts + f_nverts;
        for (i = 0; i < nverts; i++, out++) {
            const float *n = out->normal;
            float nw[3], nc[3];
            int k;
            for (k = 0; k < 3; k++) nw[k] = n[0] * w[0 + k] + n[1] * w[4 + k] + n[2] * w[8 + k];
            for (k = 0; k < 3; k++) nc[k] = nw[0] * v[0 + k] + nw[1] * v[4 + k] + nw[2] * v[8 + k];
            if (transform) {
                out->uv[0] = nc[0] * t[0] + nc[1] * t[4] + nc[2] * t[8] + t[12];
                out->uv[1] = nc[0] * t[1] + nc[1] * t[5] + nc[2] * t[9] + t[13];
            } else {
                out->uv[0] = nc[0]; out->uv[1] = nc[1];
            }
        }
        has_uv = 1;
    }
    f_nverts += nverts;
#define V(k) (base + (idx ? idx[k] : (k)))
    if (prim == D3DPT_LINELIST) {
        for (i = 0; i < nlines * 2; i++) f_idx[f_nidx++] = V(i);
    } else if (prim == D3DPT_LINESTRIP) {
        for (i = 0; i < nlines; i++) { f_idx[f_nidx++] = V(i); f_idx[f_nidx++] = V(i + 1); }
    } else if (prim == D3DPT_TRIANGLELIST) {
        for (i = 0; i < ntri * 3; i++) f_idx[f_nidx++] = V(i);
    } else if (prim == D3DPT_TRIANGLESTRIP) {
        for (i = 0; i < ntri; i++) { /* every second triangle is wound the other way */
            f_idx[f_nidx++] = V(i + (i & 1)); f_idx[f_nidx++] = V(i + 1 - (i & 1)); f_idx[f_nidx++] = V(i + 2);
        }
    } else {
        for (i = 0; i < ntri; i++) { f_idx[f_nidx++] = V(0); f_idx[f_nidx++] = V(i + 1); f_idx[f_nidx++] = V(i + 2); }
    }
#undef V

    check_state(fvf, s_tex0 && s_tss0[D3DTSS_COLOROP] != D3DTOP_DISABLE && has_uv);
    dr = &f_draws[f_ndraws++];
    dr->first_index = first;
    dr->index_count = nindex;
    dr->flags = ntri ? 0 : VKR_LINES;
    dr->layer = 0;
    if (!ntri) st_lines++;
    dr->texture = 0;
    if (s_tex0 && s_tss0[D3DTSS_COLOROP] != D3DTOP_DISABLE && has_uv) {
        dr->texture = texture_for(s_tex0);
        if (dr->texture) dr->flags |= VKR_TEXTURED;
    }
    dr->lights = 0;
    scene_current(&dr->kind, &dr->object);
    {
        tex_entry *te = s_tex0 && dr->texture ? tex_find(s_tex0, 0) : NULL;
        dr->material = te && te->material ? te->material : scene_detailed_car() ? VKR_MAT_LACQUER : VKR_MAT_NONE;
        if (dr->material == VKR_MAT_PLANT || dr->material == VKR_MAT_PALM) dr->flags |= VKR_PLANT;
        if (dr->kind == VKR_KIND_GLOW && te && te->glow && f_nglows < MAX_FRAME_GLOWS) { f_glows[f_nglows].draw = (uint32_t)(dr - f_draws); f_glows[f_nglows].cls = te->glow; f_nglows++; }
        if (dr->kind == VKR_KIND_GLOW && te && te->named && !te->glow && !te->glow_told && g_lights) {
            /* a glow whose texture is not one of the lights we know: named once, so that it can be added */
            static int told;
            const char *name = told < 24 ? scene_texture_name(s_tex0, te->last_src, (unsigned long)g_frame_no) : NULL;
            te->glow_told = 1;
            if (name) { told++; log_printf("vkr: night lights: a glow with a texture that is no light of ours yet: %s", name); }
        }
    }
    if (dr->kind < VKR_KIND_COUNT) st_kind[dr->kind]++;
    if (s_rs[D3DRENDERSTATE_LIGHTING]) {
        dr->flags |= VKR_LIT;
        if (has_diffuse && s_rs[D3DRENDERSTATE_COLORVERTEX] && s_rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE] == D3DMCS_COLOR1) dr->flags |= VKR_VERTEX_DIFFUSE;
        if (s_lights_changed || !f_nsets) { /* the lights in force now: an earlier set of this frame, or a new one */
            vkr_lightset ls;
            DWORD amb = s_rs[D3DRENDERSTATE_AMBIENT];
            uint32_t k;
            memset(&ls, 0, sizeof(ls));
            ls.ambient[0] = ((amb >> 16) & 0xFF) / 255.0f; ls.ambient[1] = ((amb >> 8) & 0xFF) / 255.0f; ls.ambient[2] = (amb & 0xFF) / 255.0f;
            for (i = 0; i < 8 && ls.nlights < 4; i++) {
                if (!s_light_on[i] || s_light[i].dltType != D3DLIGHT_DIRECTIONAL) continue;
                memcpy(ls.lights[ls.nlights].dir, &s_light[i].dvDirection, 12);
                memcpy(ls.lights[ls.nlights].color, &s_light[i].dcvDiffuse, 12);
                ls.nlights++;
            }
            for (k = 0; k < f_nsets && memcmp(&f_sets[k], &ls, sizeof(ls)); k++) {}
            if (k == f_nsets) {
                if (f_nsets < VKR_MAX_LIGHTSETS) f_sets[f_nsets++] = ls; else { k = f_nsets - 1; st_sets_full++; }
            }
            f_cur_set = k;
            s_lights_changed = 0;
        }
        dr->lights = f_cur_set;
    }
    if (s_rs[D3DRENDERSTATE_ALPHATESTENABLE]) dr->flags |= VKR_ALPHATEST;
    if (s_rs[D3DRENDERSTATE_ALPHABLENDENABLE])
        dr->flags |= (s_rs[D3DRENDERSTATE_SRCBLEND] == D3DBLEND_ONE && s_rs[D3DRENDERSTATE_DESTBLEND] == D3DBLEND_ONE) ? VKR_BLEND_ADD : VKR_BLEND_ALPHA;
    if (!s_rs[D3DRENDERSTATE_ZENABLE]) dr->flags |= VKR_NO_ZTEST;
    if (!s_rs[D3DRENDERSTATE_ZWRITEENABLE]) dr->flags |= VKR_NO_ZWRITE;
    /* the viewport's depth range: the game changes it within a frame to layer what lies on other surfaces */
    dr->depth_min = s_viewport.dvMinZ; dr->depth_max = s_viewport.dvMaxZ;
    if (g_layer_walls && !(dr->flags & (VKR_NO_ZTEST | VKR_LINES)) && is_identity(&s_world)) {
        const vkr_vertex *a = &f_verts[f_idx[first]], *b = &f_verts[f_idx[first + 1]], *c = &f_verts[f_idx[first + 2]];
        int layer;
        if (dr->flags & (VKR_BLEND_ALPHA | VKR_BLEND_ADD | VKR_NO_ZWRITE)) {
            layer = piece_get(a, b, c);
        } else {
            layer = wall_layer(a, b, c, &f_verts[base], f_nverts - base);
            piece_put(a, b, c, layer);
        }
        if (layer) { dr->layer = (uint32_t)layer; st_layered++; }
    }
    if (s_rs[D3DRENDERSTATE_FOGENABLE]) dr->flags |= VKR_FOG;
    if (s_rs[D3DRENDERSTATE_CULLMODE] == D3DCULL_CW) dr->flags |= VKR_CULL_CW;
    if (s_rs[D3DRENDERSTATE_CULLMODE] == D3DCULL_CCW) dr->flags |= VKR_CULL_CCW;
    if (s_tss0[D3DTSS_ADDRESSU] == D3DTADDRESS_CLAMP) dr->flags |= VKR_CLAMP_U;
    if (s_tss0[D3DTSS_ADDRESSV] == D3DTADDRESS_CLAMP) dr->flags |= VKR_CLAMP_V;
    memcpy(dr->world, &s_world, 64);
    memcpy(dr->diffuse, &s_mat.diffuse, 16);
    memcpy(dr->ambient, &s_mat.ambient, 12);
    memcpy(dr->emissive, &s_mat.emissive, 12);
    dr->alpha_ref = (float)(s_rs[D3DRENDERSTATE_ALPHAREF] & 0xFF) / 255.0f;

    if (g_report_at && g_frame_no == g_report_at && (dr->depth_min != 0.0f || dr->layer))
        log_printf("vkr:   draw %lu: depth range from %g, layer %lu, primitive %d, format %lx, %lu vertices, texture %d, flags %lx, first vertex %.1f %.1f %.1f", (unsigned long)f_ndraws - 1, (double)dr->depth_min, (unsigned long)dr->layer,
                   (int)prim, fvf, nverts, dr->texture != 0, (unsigned long)dr->flags, (double)f_verts[f_idx[first]].pos[0], (double)f_verts[f_idx[first]].pos[1], (double)f_verts[f_idx[first]].pos[2]);
    /* A new pass when the camera or its rectangle changes, or something was cleared: the
     * game draws the map as a second view under the road view. */
    {
        vkr_pass *p = f_npasses ? &f_passes[f_npasses - 1] : NULL;
        int changed = !p || f_clear_depth || f_clear_color || memcmp(p->view, &s_view, 64) || memcmp(p->proj, &s_proj, 64) ||
                      s_viewport.dwX != f_pass_vp.dwX || s_viewport.dwY != f_pass_vp.dwY || s_viewport.dwWidth != f_pass_vp.dwWidth || s_viewport.dwHeight != f_pass_vp.dwHeight;
        if (changed && f_npasses < VKR_MAX_PASSES) {
            DWORD fc = s_rs[D3DRENDERSTATE_FOGCOLOR];
            float W = g_pic_w > 0 ? (float)g_pic_w : 1.0f, H = g_pic_h > 0 ? (float)g_pic_h : 1.0f;
            p = &f_passes[f_npasses++];
            memcpy(p->view, &s_view, 64);
            memcpy(p->proj, &s_proj, 64);
            f_pass_vp = s_viewport;
            p->x = 0; p->y = 0; p->w = 1; p->h = 1;
            if (s_viewport.dwWidth && s_viewport.dwHeight && g_pic_w > 0) {
                p->x = (float)s_viewport.dwX / W; p->y = (float)s_viewport.dwY / H;
                p->w = (float)s_viewport.dwWidth / W; p->h = (float)s_viewport.dwHeight / H;
            }
            p->fog_color[0] = ((fc >> 16) & 0xFF) / 255.0f; p->fog_color[1] = ((fc >> 8) & 0xFF) / 255.0f; p->fog_color[2] = (fc & 0xFF) / 255.0f;
            memcpy(&p->fog_start, &s_rs[D3DRENDERSTATE_FOGSTART], 4); /* these two states hold floats */
            memcpy(&p->fog_end, &s_rs[D3DRENDERSTATE_FOGEND], 4);
            p->clear_depth = f_clear_depth; p->clear_color = f_clear_color;
            p->color[0] = ((f_clear_argb >> 16) & 0xFF) / 255.0f; p->color[1] = ((f_clear_argb >> 8) & 0xFF) / 255.0f; p->color[2] = (f_clear_argb & 0xFF) / 255.0f;
            if (f_npasses > 1) st_camera_changes++;
            if (g_report_at && g_frame_no == g_report_at)
                log_printf("vkr:   pass %lu from draw %lu: rectangle %lux%lu at %lu,%lu, clears depth %d colour %d (%06lx)", (unsigned long)f_npasses - 1, (unsigned long)f_ndraws - 1,
                           s_viewport.dwWidth, s_viewport.dwHeight, s_viewport.dwX, s_viewport.dwY, f_clear_depth, f_clear_color, f_clear_argb & 0xFFFFFF);
        } else if (changed) {
            static int said;
            if (!said) { said = 1; log_printf("vkr: more than %d views in a frame, the rest is drawn with the last one", VKR_MAX_PASSES); }
        }
        f_clear_depth = f_clear_color = 0;
        dr->pass = f_npasses - 1;
    }
    st_draws++;
    st_capture += now_us() - t0;
    cur_capture += now_us() - t0;
}

static DWORD fvf_stride(DWORD fvf)
{
    DWORD s = (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW ? 16 : 12;
    if (fvf & D3DFVF_NORMAL) s += 12;
    if (fvf & D3DFVF_RESERVED1) s += 4;
    if (fvf & D3DFVF_DIFFUSE) s += 4;
    if (fvf & D3DFVF_SPECULAR) s += 4;
    return s + 8 * ((fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT);
}

static void capture_vb(IDirect3DDevice7 *d, D3DPRIMITIVETYPE prim, IDirect3DVertexBuffer7 *vb, DWORD start, DWORD nverts, const WORD *idx, DWORD nidx)
{
    DWORD fvf = 0, stride = 0, count = 0;
    const BYTE *data = vb ? vb_contents(vb, &fvf, &stride, &count) : NULL;
    if (!data || start + nverts > count) { st_skipped++; return; }
    capture(d, prim, fvf, stride, data + start * stride, nverts, idx, nidx);
}

static HRESULT WINAPI my_DrawPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, DWORD fl)
{
    if (!g_active) return real_DrawPrimitive(d, p, fvf, v, n, fl);
    if (!g_swallow_only) capture(d, p, fvf, fvf_stride(fvf), v, n, NULL, 0);
    return D3D_OK;
}
static HRESULT WINAPI my_DrawIndexedPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{
    if (!g_active) return real_DrawIndexedPrimitive(d, p, fvf, v, n, ix, ni, fl);
    if (!g_swallow_only) capture(d, p, fvf, fvf_stride(fvf), v, n, ix, ni);
    return D3D_OK;
}
/* Strided draws: each vertex component comes from its own array. The game draws nearby
 * pedestrians this way. Gather them into the ordinary interleaved layout and capture that. */
static HRESULT (WINAPI *real_DrawPrimitiveStrided)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveStrided)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA *, DWORD, WORD *, DWORD, DWORD);
static LONG st_strided;

static void capture_strided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, const D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, const WORD *ix, DWORD ni)
{
    static BYTE *buf; static DWORD cap;
    DWORD stride, i, t, ntex = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    /* only what the game uses: untransformed positions, no blend weights */
    fvf &= ~(DWORD)D3DFVF_RESERVED1;
    stride = fvf_stride(fvf);
    if (!v || !n || (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ || !v->position.lpvData) { st_skipped++; return; }
    if (n * stride > cap) { BYTE *q = realloc(buf, n * stride + 4096); if (!q) { st_skipped++; return; } buf = q; cap = n * stride + 4096; }
    for (i = 0; i < n; i++) {
        BYTE *o = buf + i * stride;
        memcpy(o, (const BYTE *)v->position.lpvData + i * v->position.dwStride, 12); o += 12;
        if (fvf & D3DFVF_NORMAL) { if (v->normal.lpvData) memcpy(o, (const BYTE *)v->normal.lpvData + i * v->normal.dwStride, 12); else memset(o, 0, 12); o += 12; }
        if (fvf & D3DFVF_DIFFUSE) { if (v->diffuse.lpvData) memcpy(o, (const BYTE *)v->diffuse.lpvData + i * v->diffuse.dwStride, 4); else memset(o, 0xFF, 4); o += 4; }
        if (fvf & D3DFVF_SPECULAR) { if (v->specular.lpvData) memcpy(o, (const BYTE *)v->specular.lpvData + i * v->specular.dwStride, 4); else memset(o, 0, 4); o += 4; }
        for (t = 0; t < ntex; t++) { if (v->textureCoords[t].lpvData) memcpy(o, (const BYTE *)v->textureCoords[t].lpvData + i * v->textureCoords[t].dwStride, 8); else memset(o, 0, 8); o += 8; }
    }
    st_strided++;
    capture(d, p, fvf, stride, buf, n, ix, ni);
}

static HRESULT WINAPI my_DrawPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, DWORD fl)
{
    if (!g_active) return real_DrawPrimitiveStrided(d, p, fvf, v, n, fl);
    if (!g_swallow_only) capture_strided(d, p, fvf, v, n, NULL, 0);
    return D3D_OK;
}
static HRESULT WINAPI my_DrawIndexedPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{
    if (!g_active) return real_DrawIndexedPrimitiveStrided(d, p, fvf, v, n, ix, ni, fl);
    if (!g_swallow_only) capture_strided(d, p, fvf, v, n, ix, ni);
    return D3D_OK;
}
static HRESULT WINAPI my_DrawPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, DWORD fl)
{
    if (!g_active) return real_DrawPrimitiveVB(d, p, vb, s, n, fl);
    if (!g_swallow_only) capture_vb(d, p, vb, s, n, NULL, 0);
    return D3D_OK;
}
static HRESULT WINAPI my_DrawIndexedPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{
    if (!g_active) return real_DrawIndexedPrimitiveVB(d, p, vb, s, n, ix, ni, fl);
    if (!g_swallow_only) capture_vb(d, p, vb, s, n, ix, ni);
    return D3D_OK;
}

/* ---- the window our picture goes to: a child over the game's picture, invisible to input ---- */
static LRESULT CALLBACK child_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void log_adapter(const char *fmt, ...)
{
    char buf[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    log_printf("%s", buf);
}

static int ensure_window(HWND parent, const RECT *client)
{
    if (!g_child) {
        WNDCLASSA wc;
        HINSTANCE inst = GetModuleHandleA(NULL);
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = child_proc;
        wc.hInstance = inst;
        wc.lpszClassName = "mm2fix_vkr";
        RegisterClassA(&wc);
        SetWindowLongA(parent, GWL_STYLE, GetWindowLongA(parent, GWL_STYLE) | WS_CLIPCHILDREN);
        g_child = CreateWindowExA(WS_EX_NOACTIVATE, "mm2fix_vkr", "", WS_CHILD | WS_DISABLED, 0, 0, client->right, client->bottom, parent, NULL, inst, NULL);
        if (!g_child) { log_printf("vkr: could not create the output window (error %lu)", GetLastError()); return 0; }
        if (maps_wanted()) { make_maps(); g_maps_live = 1; }
        if (!vkr_start(inst, g_child, &g_options, log_adapter)) { DestroyWindow(g_child); g_child = NULL; return 0; }
        log_printf("vkr: output window %p over game window %p, %ldx%ld", (void *)g_child, (void *)parent, client->right, client->bottom);
    } else {
        RECT have;
        GetClientRect(g_child, &have);
        if (have.right != client->right || have.bottom != client->bottom)
            SetWindowPos(g_child, HWND_TOP, 0, 0, client->right, client->bottom, SWP_NOACTIVATE);
    }
    return 1;
}

static void show_child(int show)
{
    if (g_child && (IsWindowVisible(g_child) != 0) != (show != 0)) ShowWindow(g_child, show ? SW_SHOWNA : SW_HIDE);
}

static HRESULT WINAPI my_SetViewport(IDirect3DDevice7 *d, D3DVIEWPORT7 *vp)
{
    if (vp) {
        if (g_report_at && g_frame_no == g_report_at)
            log_printf("vkr:   viewport set after %lu draws: %lux%lu at %lu,%lu depth %g..%g", (unsigned long)f_ndraws, vp->dwWidth, vp->dwHeight, vp->dwX, vp->dwY, (double)vp->dvMinZ, (double)vp->dvMaxZ);
        if (memcmp(&s_viewport, vp, sizeof(*vp))) st_viewports++;
        s_viewport = *vp;
    }
    return real_SetViewport(d, vp);
}

/* While our renderer is on, the game must not paint over the key colour. */
static HRESULT WINAPI my_Clear(IDirect3DDevice7 *d, DWORD count, D3DRECT *rects, DWORD flags, D3DCOLOR color, D3DVALUE z, DWORD stencil)
{
    if (g_active && (flags & D3DCLEAR_ZBUFFER)) {
        st_zclears++;
        if (g_report_at && g_frame_no == g_report_at) log_printf("vkr:   depth cleared after %lu draws (%lu rects)", (unsigned long)f_ndraws, count);
    }
    if (g_active && !g_swallow_only) {
        /* remembered for the pass the next draw opens; applied to that pass's rectangle */
        if (flags & D3DCLEAR_ZBUFFER) f_clear_depth = 1;
        if (flags & D3DCLEAR_TARGET) { f_clear_color = 1; f_clear_argb = color; }
        if (f_keyed) flags &= ~D3DCLEAR_TARGET; /* (without a frame of ours the game's own picture is shown: its clear stays) */
        if (!flags) return D3D_OK;
    }
    return real_Clear(d, count, rects, flags, color, z, stencil);
}

/* Read the game's render surface and collect what is not the key colour into g_ov, in
 * bands of rows; bands without content are skipped altogether. */
static void read_overlay(IDirectDrawSurface7 *rend)
{
    DDSURFACEDESC2 sd;
    f_frame.overlay = NULL;
    f_frame.overlay_nruns = 0;
    memset(&sd, 0, sizeof(sd));
    sd.dwSize = sizeof(sd);
    g_own_lock = 1;
    if (SUCCEEDED(IDirectDrawSurface7_Lock(rend, NULL, &sd, DDLOCK_READONLY | DDLOCK_WAIT, NULL))) {
        const DDPIXELFORMAT *pf = &sd.ddpfPixelFormat;
        int w = (int)sd.dwWidth, h = (int)sd.dwHeight, bytes = (int)pf->dwRGBBitCount / 8, y, c;
        DWORD masks[3] = { pf->dwRBitMask, pf->dwGBitMask, pf->dwBBitMask };
        DWORD key = pf->dwRBitMask | pf->dwBBitMask; /* magenta in this format */
        int shift[3], width[3], run_open = 0;
        for (c = 0; c < 3; c++) {
            shift[c] = width[c] = 0;
            while (masks[c] && !((masks[c] >> shift[c]) & 1)) shift[c]++;
            while ((masks[c] >> (shift[c] + width[c])) & 1) width[c]++;
        }
        if (g_ov_w != w || g_ov_h != h) { free(g_ov); g_ov = malloc((size_t)w * h * 4); g_ov_w = w; g_ov_h = h; }
        if (g_ov && (bytes == 2 || bytes == 4) && masks[0] && masks[1] && masks[2]) {
            for (y = 0; y < h; y += BAND) {
                int y1 = y + BAND < h ? y + BAND : h, yy, x, any = 0;
                for (yy = y; yy < y1 && !any; yy++) {
                    const BYTE *row = (const BYTE *)sd.lpSurface + (size_t)yy * sd.lPitch;
                    DWORD diff = 0;
                    if (bytes == 2) { const WORD *p = (const WORD *)row; for (x = 0; x < w; x++) diff |= p[x] ^ key; }
                    else { const DWORD *p = (const DWORD *)row; for (x = 0; x < w; x++) diff |= (p[x] ^ key) & (masks[0] | masks[1] | masks[2]); }
                    any = diff != 0;
                }
                if (!any) { run_open = 0; continue; }
                for (yy = y; yy < y1; yy++) {
                    const BYTE *row = (const BYTE *)sd.lpSurface + (size_t)yy * sd.lPitch;
                    uint8_t *out = g_ov + (size_t)yy * w * 4;
                    for (x = 0; x < w; x++, out += 4) {
                        DWORD px = bytes == 2 ? ((const WORD *)row)[x] : (((const DWORD *)row)[x] & (masks[0] | masks[1] | masks[2]));
                        if (px == key) { out[0] = out[1] = out[2] = out[3] = 0; continue; }
                        for (c = 0; c < 3; c++) out[c] = (uint8_t)(((px & masks[c]) >> shift[c]) * 255 / ((1u << width[c]) - 1));
                        out[3] = 255;
                    }
                }
                if (run_open) f_frame.overlay_runs[f_frame.overlay_nruns - 1].y1 = y1;
                else if (f_frame.overlay_nruns < 32) {
                    f_frame.overlay_runs[f_frame.overlay_nruns].y0 = y;
                    f_frame.overlay_runs[f_frame.overlay_nruns].y1 = y1;
                    f_frame.overlay_nruns++;
                    run_open = 1;
                }
            }
            f_frame.overlay = g_ov; f_frame.overlay_w = w; f_frame.overlay_h = h;
        }
        IDirectDrawSurface7_Unlock(rend, NULL);
    }
    g_own_lock = 0;
}

/* Called when the game presents. Returns 1 if our picture was shown in its place. */
/* ---- night lights: the street lamps ----
 * The game draws a glow at every lit lamp in view and lights nothing with it. The glows
 * tell where the lamps are. The game leaves out those behind the camera (seen: none of 43
 * to 45 lamp glows per frame lay behind it), and a lamp behind the car still lights the
 * road in front of it, so each lamp is kept once seen, until another city is loaded.
 * After the picture has stopped for a while (a race being loaded: it may be day next
 * time; a pause) they stay dark until the game draws a lamp's glow again.
 * A signal's amber uses the lamps' texture: an object that also shows red or green is a
 * signal, and its entries are left out. */
#define LAMP_SLOTS 8192
#define SIGNAL_SLOTS 1024
static struct { float pos[3]; uint32_t object; int used, white, round; } g_lamps[LAMP_SLOTS];
static uint32_t g_nround;
static uint32_t g_lamp_list[LAMP_SLOTS], g_nlamps;
static uint32_t g_signals[SIGNAL_SLOTS];
static vkr_local_light g_local[VKR_MAX_LOCAL_LIGHTS];
static uint32_t g_nlocal, g_nheads, st_head_cars, st_head_nobody, st_head_single, st_head_unseen;
/* The game lights its street lamps at night only; at dusk the cars drive with headlights
 * under unlit lamps (measured: evening, any weather: 6 to 12 beams, 0 lamps). The scene is
 * much brighter then, and beams of full strength washed walls out to white. */
static int g_lamps_lit; /* several lamp glows drawn in one frame since the picture last stopped */
static float g_dusk_beams = 0.35f; /* [vkr] DuskHeadlights: the beams' strength while the lamps are not lit */
static int g_night; /* a lamp's or a headlight's glow has been drawn since the picture last stopped: it is night */
static uint32_t st_night_asked;
static int g_headlights = 1; static float g_head_strength = 1.0f; /* [vkr] Headlights, HeadlightStrength */
static int g_small_lights = 1; /* [vkr] SmallLights: signals and tail lights */
static float g_rain_rings = 0.25f; /* [vkr] RainRings: percent */
#define MAX_HEAD_CARS 96
#define MAX_HEADLIGHTS 16
#define HEADLIGHT_REACH 160.0f /* cars farther from the camera than this get no beam */
static unsigned int g_lamp_city;
static LONGLONG g_lamp_seen_us;

static int is_signal(uint32_t object)
{
    uint32_t h = (object * 2654435761u) >> 22, n;
    for (n = 0; n < SIGNAL_SLOTS && g_signals[(h + n) & (SIGNAL_SLOTS - 1)]; n++)
        if (g_signals[(h + n) & (SIGNAL_SLOTS - 1)] == object) return 1;
    return 0;
}

static void note_signal(uint32_t object)
{
    uint32_t h = (object * 2654435761u) >> 22, n;
    if (!object) return;
    for (n = 0; n < SIGNAL_SLOTS - 1; n++) {
        uint32_t *e = &g_signals[(h + n) & (SIGNAL_SLOTS - 1)];
        if (*e == object) return;
        if (!*e) { *e = object; return; }
    }
}

static void note_lamp(const float *pos, uint32_t object, int white)
{
    /* the same lamp is found again by its place (half a metre); a new one is added */
    uint32_t i;
    for (i = 0; i < g_nlamps; i++)
        if (fabsf(g_lamps[i].pos[0] - pos[0]) < 0.5f && fabsf(g_lamps[i].pos[2] - pos[2]) < 0.5f && fabsf(g_lamps[i].pos[1] - pos[1]) < 0.5f) return;
    if (g_nlamps >= LAMP_SLOTS) {
        static int said;
        if (!said) { said = 1; log_printf("vkr: night lights: the list of lamps is full (%d): lamps met from now on stay dark", LAMP_SLOTS); }
        return;
    }
    memcpy(g_lamps[g_nlamps].pos, pos, 12); g_lamps[g_nlamps].object = object; g_lamps[g_nlamps].used = 1; g_lamps[g_nlamps].white = white;
    {   /* A lantern or a head on an arm? The lamp's post is drawn under the same object
         * number: a glow straight above where the post stands is a lantern and shines all
         * round (Chinatown: 4.3 m up); one out to the side hangs from an arm and shines down. */
        uint32_t j;
        g_lamps[g_nlamps].round = 0;
        for (j = 0; j < f_ndraws && object; j++) {
            const vkr_draw *d = &f_draws[j];
            float dx, dz;
            if (d->object != object || d->kind == VKR_KIND_GLOW) continue;
            dx = pos[0] - d->world[12]; dz = pos[2] - d->world[14];
            if (dx * dx + dz * dz < 0.6f * 0.6f && pos[1] - d->world[13] > 1.0f && pos[1] - d->world[13] < 6.0f) { g_lamps[g_nlamps].round = 1; g_nround++; }
            break;
        }
    }
    g_lamp_list[g_nlamps] = g_nlamps; g_nlamps++;
    return;
}

/* The middle of one square (six indices from `first`) of a draw, in the world. */
static void square_middle(const vkr_draw *d, uint32_t first, uint32_t count, float *c)
{
    const float *m = d->world;
    uint32_t j;
    c[0] = c[1] = c[2] = 0.0f;
    for (j = 0; j < count; j++) {
        const vkr_vertex *v = &f_verts[f_idx[d->first_index + first + j]];
        c[0] += v->pos[0] * m[0] + v->pos[1] * m[4] + v->pos[2] * m[8] + m[12];
        c[1] += v->pos[0] * m[1] + v->pos[1] * m[5] + v->pos[2] * m[9] + m[13];
        c[2] += v->pos[0] * m[2] + v->pos[1] * m[6] + v->pos[2] * m[10] + m[14];
    }
    c[0] /= (float)count; c[1] /= (float)count; c[2] /= (float)count;
}

/* Something of a vehicle is drawn under this object number in the frame. */
static int is_vehicle(uint32_t object)
{
    uint32_t i;
    for (i = 0; i < f_ndraws; i++) if (f_draws[i].object == object && f_draws[i].kind == VKR_KIND_VEHICLE) return 1;
    return 0;
}

#define MAX_SMALL_LIGHTS 12
#define SMALL_LIGHT_REACH 90.0f
static struct { float d, pos[3], color[3]; } g_small[MAX_SMALL_LIGHTS + 1];
static uint32_t g_nsmall, st_small;
static void note_small(const float *pos, const float *cam, float r, float g, float b)
{
    float dist = sqrtf((pos[0] - cam[0]) * (pos[0] - cam[0]) + (pos[1] - cam[1]) * (pos[1] - cam[1]) + (pos[2] - cam[2]) * (pos[2] - cam[2]));
    uint32_t j;
    if (dist > SMALL_LIGHT_REACH || (g_nsmall == MAX_SMALL_LIGHTS && dist >= g_small[g_nsmall - 1].d)) return;
    j = g_nsmall < MAX_SMALL_LIGHTS ? g_nsmall++ : g_nsmall - 1;
    for (; j > 0 && g_small[j - 1].d > dist; j--) g_small[j] = g_small[j - 1];
    g_small[j].d = dist; memcpy(g_small[j].pos, pos, 12); g_small[j].color[0] = r; g_small[j].color[1] = g; g_small[j].color[2] = b;
}

static void collect_lights(void)
{
    uint32_t i, k, main_pass = 0, ncand = 0, single_lamps = 0;
    float cam[3], cut = 1e30f;
    struct { float d; uint32_t at; } near_[VKR_MAX_LOCAL_LIGHTS + 1];
    LONGLONG now = now_us();
    unsigned int city = scene_level_stamp();
    g_nlocal = 0;
    if (city != g_lamp_city) {
        if (g_nlamps) log_printf("vkr: night lights: %lu lamps forgotten (another city)", (unsigned long)g_nlamps);
        memset(g_lamps, 0, sizeof(g_lamps)); memset(g_signals, 0, sizeof(g_signals)); g_nlamps = 0; g_nround = 0;
        g_night = g_lamps_lit = 0; scene_forget_cars();
        g_lamp_city = city;
    } else if (now - g_lamp_seen_us > 1500000 && g_night) {
        g_night = g_lamps_lit = 0; /* it may be day now: dark until a lamp's or a headlight's glow is drawn again */
        st_night_asked++;
    }
    g_lamp_seen_us = now;
    if (!g_modern || g_plain || !g_lights) return;
    for (i = 0; i < f_nglows; i++) /* the signals first, so that one showing amber and red in the same frame is known */
        if ((f_glows[i].cls == GLOW_SIGNAL || f_glows[i].cls == GLOW_SIG_RED || f_glows[i].cls == GLOW_SIG_GRN) && f_glows[i].draw < f_ndraws && f_draws[f_glows[i].draw].kind == VKR_KIND_GLOW)
            note_signal(f_draws[f_glows[i].draw].object);
    for (i = 0; i < f_nglows; i++) {
        const vkr_draw *d;
        int white = f_glows[i].cls == GLOW_LAMP_WHITE;
        if (f_glows[i].draw >= f_ndraws) continue;
        d = &f_draws[f_glows[i].draw];
        if (d->kind != VKR_KIND_GLOW) continue;
        if ((f_glows[i].cls != GLOW_LAMP && !white) || is_signal(d->object)) continue;
        if (white && (!d->object || is_vehicle(d->object))) continue; /* (the white glow is also a car's: only what stands still is a lamp) */
        for (k = 0; k + 6 <= d->index_count; k += 6) { /* one square per lamp; a draw may hold several */
            float c[3];
            square_middle(d, k, 6, c);
            note_lamp(c, d->object, white);
            if (d->index_count == 6) single_lamps++;
        }
    }
    /* Night is told by the glows the game draws only then: headlights (below), or several
     * lamps in one frame (a signal's amber, drawn by day as well, comes two to a draw). */
    if (single_lamps >= 4) g_night = g_lamps_lit = 1;
    {   /* the road view, as the renderer picks it: the one with the most draws that does not look straight down (the map does) */
        uint32_t per[VKR_MAX_PASSES], most = 0;
        memset(per, 0, sizeof(per));
        for (i = 0; i < f_ndraws; i++) if (f_draws[i].pass < VKR_MAX_PASSES) per[f_draws[i].pass]++;
        for (i = 0; i < f_npasses; i++) if (per[i] > most && fabsf(f_passes[i].view[6]) < 0.95f) { most = per[i]; main_pass = i; }
    }
    {
        const float *m = f_passes[main_pass < f_npasses ? main_pass : 0].view;
        for (k = 0; k < 3; k++) cam[k] = -(m[12] * m[k * 4] + m[13] * m[k * 4 + 1] + m[14] * m[k * 4 + 2]);
    }
    /* Headlights: the game draws a glow at each of a car's two lamps (a square that shrinks
     * to nothing seen from behind, but is drawn). One beam per car, from between them,
     * along the line from the middle of the car's body (drawn under the same object
     * number) to the lamps. The nearest cars only. */
    g_nheads = 0;
    if (g_headlights) {
        struct { uint32_t object; float lamp[2][3]; int n; float body[3]; int nbody; } cars[MAX_HEAD_CARS];
        struct { float d; float pos[3], dir[3]; } best[MAX_HEADLIGHTS];
        uint32_t ncars = 0, nbest = 0, c;
        for (i = 0; i < f_nglows; i++) {
            const vkr_draw *d;
            const float *m;
            float p[3] = { 0, 0, 0 };
            uint32_t j;
            if (f_glows[i].cls != GLOW_HEAD || f_glows[i].draw >= f_ndraws) continue;
            d = &f_draws[f_glows[i].draw];
            if (d->kind != VKR_KIND_GLOW || !d->object || d->index_count < 6) continue;
            m = d->world;
            for (j = 0; j < 6; j++) {
                const vkr_vertex *v = &f_verts[f_idx[d->first_index + j]];
                p[0] += v->pos[0] * m[0] + v->pos[1] * m[4] + v->pos[2] * m[8] + m[12];
                p[1] += v->pos[0] * m[1] + v->pos[1] * m[5] + v->pos[2] * m[9] + m[13];
                p[2] += v->pos[0] * m[2] + v->pos[1] * m[6] + v->pos[2] * m[10] + m[14];
            }
            for (c = 0; c < ncars && cars[c].object != d->object; c++) ;
            if (c == ncars) { if (ncars == MAX_HEAD_CARS) continue; memset(&cars[c], 0, sizeof(cars[c])); cars[c].object = d->object; ncars++; }
            if (cars[c].n < 2) { cars[c].lamp[cars[c].n][0] = p[0] / 6.0f; cars[c].lamp[cars[c].n][1] = p[1] / 6.0f; cars[c].lamp[cars[c].n][2] = p[2] / 6.0f; }
            cars[c].n++;
        }
        /* where each of those cars is: the mean of where its parts are drawn (body, wheels) */
        for (i = 0; i < f_ndraws && ncars; i++) {
            const vkr_draw *d = &f_draws[i];
            if (d->kind != VKR_KIND_VEHICLE || !d->object) continue;
            for (c = 0; c < ncars && cars[c].object != d->object; c++) ;
            if (c == ncars) continue;
            cars[c].body[0] += d->world[12]; cars[c].body[1] += d->world[13]; cars[c].body[2] += d->world[14]; cars[c].nbody++;
        }
        st_head_cars = ncars; st_head_nobody = st_head_single = 0;
        for (c = 0; c < ncars; c++) {
            float mid[3], ax, az, fx, fz, len, dist;
            uint32_t j;
            if (!cars[c].nbody) { st_head_nobody++; continue; }
            if (cars[c].n < 2) { st_head_single++; continue; }
            /* the beam runs across the line between the two lamps, away from the car's middle */
            for (k = 0; k < 3; k++) mid[k] = (cars[c].lamp[0][k] + cars[c].lamp[1][k]) * 0.5f;
            ax = cars[c].lamp[1][0] - cars[c].lamp[0][0]; az = cars[c].lamp[1][2] - cars[c].lamp[0][2];
            len = sqrtf(ax * ax + az * az);
            if (len < 0.2f || len > 4.0f) { st_head_single++; continue; }
            fx = -az / len; fz = ax / len;
            if (fx * (mid[0] - cars[c].body[0] / (float)cars[c].nbody) + fz * (mid[2] - cars[c].body[2] / (float)cars[c].nbody) < 0.0f) { fx = -fx; fz = -fz; }
            dist = sqrtf((mid[0] - cam[0]) * (mid[0] - cam[0]) + (mid[1] - cam[1]) * (mid[1] - cam[1]) + (mid[2] - cam[2]) * (mid[2] - cam[2]));
            if (dist > HEADLIGHT_REACH || (nbest == MAX_HEADLIGHTS && dist >= best[nbest - 1].d)) continue;
            j = nbest < MAX_HEADLIGHTS ? nbest++ : nbest - 1;
            for (; j > 0 && best[j - 1].d > dist; j--) best[j] = best[j - 1];
            best[j].d = dist; memcpy(best[j].pos, mid, 12); best[j].dir[0] = fx; best[j].dir[1] = -0.10f; best[j].dir[2] = fz;
        }
        /* Cars of the player's class that are not drawn now (the player's own, seen from its
         * bumper; one behind the camera): their beams from where the game has them, while
         * it is night (headlight glows have been seen since the race was loaded). */
        if (ncars) g_night = 1;
        st_head_unseen = 0;
        if (g_night) {
            float pl[8][12];
            int np = scene_car_placements(pl, 8), q;
            for (q = 0; q < np; q++) {
                float fx = -pl[q][6], fz = -pl[q][8], len = sqrtf(fx * fx + fz * fz), mid[3], dist;
                uint32_t j;
                int have = 0;
                if (len < 0.3f) continue; /* standing on its nose */
                fx /= len; fz /= len;
                mid[0] = pl[q][9] + fx * 1.8f; mid[1] = pl[q][10] + 0.6f; mid[2] = pl[q][11] + fz * 1.8f;
                for (j = 0; j < nbest; j++)
                    if (fabsf(best[j].pos[0] - mid[0]) < 3.5f && fabsf(best[j].pos[1] - mid[1]) < 3.5f && fabsf(best[j].pos[2] - mid[2]) < 3.5f) have = 1;
                if (have) continue; /* drawn: its beam is there already */
                dist = sqrtf((mid[0] - cam[0]) * (mid[0] - cam[0]) + (mid[1] - cam[1]) * (mid[1] - cam[1]) + (mid[2] - cam[2]) * (mid[2] - cam[2]));
                if (dist > HEADLIGHT_REACH || (nbest == MAX_HEADLIGHTS && dist >= best[nbest - 1].d)) continue;
                j = nbest < MAX_HEADLIGHTS ? nbest++ : nbest - 1;
                for (; j > 0 && best[j - 1].d > dist; j--) best[j] = best[j - 1];
                best[j].d = dist; memcpy(best[j].pos, mid, 12); best[j].dir[0] = fx; best[j].dir[1] = -0.10f; best[j].dir[2] = fz;
                st_head_unseen++;
            }
        }
        for (i = 0; i < nbest; i++) {
            vkr_local_light *l = &g_local[g_nlocal++];
            float fade = (HEADLIGHT_REACH - best[i].d) / (0.25f * HEADLIGHT_REACH), n = sqrtf(1.0f + 0.10f * 0.10f);
            if (fade > 1.0f) fade = 1.0f;
            l->dir[0] = best[i].dir[0] / n; l->dir[1] = best[i].dir[1] / n; l->dir[2] = best[i].dir[2] / n; l->cone = 0.72f;
            l->pos[0] = best[i].pos[0] + l->dir[0] * 0.3f; l->pos[1] = best[i].pos[1]; l->pos[2] = best[i].pos[2] + l->dir[2] * 0.3f;
            l->range = 80.0f; l->size = 20.0f; l->soft = 1.0f;
            fade *= g_head_strength * (g_lamps_lit ? 1.0f : g_dusk_beams);
            l->color[0] = 16.0f * fade; l->color[1] = 15.2f * fade; l->color[2] = 13.4f * fade; /* brightness set by eye (research 50) */
        }
        g_nheads = nbest;
    }
    /* Small coloured lights: each lit head of a signal (red, green, its amber), and each
     * car's tail lights (one light for the pair). The nearest dozen. */
    g_nsmall = 0;
    if (g_small_lights && g_night) {
        for (i = 0; i < f_nglows; i++) {
            const vkr_draw *d;
            float c[3];
            int cls = f_glows[i].cls;
            if (f_glows[i].draw >= f_ndraws) continue;
            d = &f_draws[f_glows[i].draw];
            if (d->kind != VKR_KIND_GLOW || d->index_count < 6) continue;
            if (cls == GLOW_TAIL) { square_middle(d, 0, d->index_count - d->index_count % 6, c); note_small(c, cam, 5.0f, 0.35f, 0.2f); continue; }
            if (cls != GLOW_SIG_RED && cls != GLOW_SIG_GRN && !(cls == GLOW_LAMP && is_signal(d->object))) continue;
            for (k = 0; k + 6 <= d->index_count; k += 6) {
                square_middle(d, k, 6, c);
                if (cls == GLOW_SIG_RED) note_small(c, cam, 7.0f, 0.5f, 0.3f);
                else if (cls == GLOW_SIG_GRN) note_small(c, cam, 0.5f, 6.0f, 2.2f);
                else note_small(c, cam, 6.5f, 3.8f, 0.5f);
            }
        }
        for (i = 0; i < g_nsmall && g_nlocal < VKR_MAX_LOCAL_LIGHTS; i++) {
            vkr_local_light *l = &g_local[g_nlocal++];
            float fade = (SMALL_LIGHT_REACH - g_small[i].d) / (0.25f * SMALL_LIGHT_REACH) * (g_lamps_lit ? 1.0f : g_dusk_beams);
            if (fade > 1.0f) fade = 1.0f;
            memcpy(l->pos, g_small[i].pos, 12);
            l->range = 14.0f; l->size = 3.5f; l->soft = 0.5f;
            l->color[0] = g_small[i].color[0] * fade; l->color[1] = g_small[i].color[1] * fade; l->color[2] = g_small[i].color[2] * fade;
            l->dir[0] = 0.0f; l->dir[1] = -1.0f; l->dir[2] = 0.0f; l->cone = -1.0f; /* all round */
        }
    }
    st_small = g_nsmall;
    /* The lamps: the nearest ones; those about to drop out of the list fade first, so that none goes out at once. */
    {
        uint32_t room = VKR_MAX_LOCAL_LIGHTS - g_nlocal;
        for (i = 0; i < g_nlamps; i++) {
            uint32_t at = g_lamp_list[i], j;
            float dx = g_lamps[at].pos[0] - cam[0], dy = g_lamps[at].pos[1] - cam[1], dz = g_lamps[at].pos[2] - cam[2], dist = sqrtf(dx * dx + dy * dy + dz * dz);
            if (is_signal(g_lamps[at].object)) continue;
            if (ncand == room + 1 && dist >= near_[ncand - 1].d) continue;
            j = ncand < room + 1 ? ncand++ : ncand - 1;
            for (; j > 0 && near_[j - 1].d > dist; j--) near_[j] = near_[j - 1];
            near_[j].d = dist; near_[j].at = at;
        }
        if (ncand == room + 1) { cut = near_[room].d; ncand = room; }
        if (!g_lamps_lit) ncand = 0;
    }
    for (i = 0; i < ncand; i++) {
        vkr_local_light *l = &g_local[g_nlocal++];
        float fade = cut < 1e29f ? (cut - near_[i].d) / (0.2f * cut) : 1.0f;
        if (fade > 1.0f) fade = 1.0f;
        if (fade < 0.0f) fade = 0.0f;
        memcpy(l->pos, g_lamps[near_[i].at].pos, 12);
        l->pos[1] -= 0.4f; /* just under the lamp's head */
        l->range = 45.0f; l->size = 10.0f; l->soft = 0.0f;
        if (g_lamps[near_[i].at].white) { l->color[0] = 13.0f * fade; l->color[1] = 12.3f * fade; l->color[2] = 10.6f * fade; } /* a white lamp */
        else { l->color[0] = 17.0f * fade; l->color[1] = 12.0f * fade; l->color[2] = 6.2f * fade; } /* sodium light, as the game's glow shows it; brightness set by eye (research 50) */
        l->dir[0] = 0.0f; l->dir[1] = -1.0f; l->dir[2] = 0.0f; l->cone = -0.05f; /* downwards and to the sides, nothing upwards */
        if (g_lamps[near_[i].at].round) { /* a lantern: all round, from its middle, a smaller light */
            l->cone = -1.0f; l->pos[1] += 0.4f; l->range = 30.0f; l->size = 7.0f;
            l->color[0] *= 0.8f; l->color[1] *= 0.8f; l->color[2] *= 0.8f;
        }
    }
}

static int present_frame(IDirectDrawSurface7 *rend)
{
    HWND hwnd = *(HWND *)GAME_HWND_ADDR;
    RECT rc;
    LONGLONG t0, t1;
    int shown;
    if (!g_active || g_swallow_only || !g_child || !f_ndraws || !hwnd || !GetClientRect(hwnd, &rc) || rc.right <= 0) {
        show_child(0);
        return 0;
    }
    t0 = now_us();
    {   /* frames in each full second, for the menu */
        static LONGLONG since; static int n;
        n++;
        if (!since) since = t0;
        if (t0 - since >= 1000000) { g_fps = (int)((LONGLONG)n * 1000000 / (t0 - since)); n = 0; since = t0; }
    }
    read_overlay(rend);
    menu_over();
    t1 = now_us();
    f_frame.verts = f_verts; f_frame.nverts = f_nverts;
    f_frame.indices = f_idx; f_frame.nindices = f_nidx;
    f_frame.draws = f_draws; f_frame.ndraws = f_ndraws;
    f_frame.passes = f_passes; f_frame.npasses = f_npasses;
    f_frame.lightsets = f_sets; f_frame.nlightsets = f_nsets;
    collect_lights();
    f_frame.local_lights = g_local; f_frame.nlocal_lights = g_nlocal; f_frame.local_strength = g_lights ? g_light_strength : 0.0f;
    f_frame.show_kinds = g_show_kinds;
    f_frame.modern = g_modern && !g_plain; f_frame.exposure = g_exposure; f_frame.glow_gain = g_glow_gain;
    f_frame.ao_strength = g_ao ? g_ao_strength : 0.0f; f_frame.ao_radius = g_ao_radius; f_frame.ao_distance = g_ao_distance; f_frame.ao_show = g_ao_show;
    f_frame.reflections = g_refl ? g_refl_strength : 0.0f; f_frame.refl_show = g_refl_show; f_frame.hide_shine = !g_game_shine; f_frame.keep_casters = g_keep_casters; f_frame.city = scene_level_stamp();
    {   /* Seconds since our first frame, starting anew every four hours of play: a float then
         * still tells milliseconds apart. (It used to be the clock's time within the hour:
         * rain rings and wind jumped at every full hour, whenever one had started playing.) */
        static LONGLONG first;
        LONGLONG now = now_us();
        if (!first) first = now;
        f_frame.time = (float)(((now - first) / 1000) % 14400000) / 1000.0f;
    }
    f_frame.wetness = scene_weather() == 3 ? 1.0f : 0.0f; /* the game's weather: raining */
    f_frame.rain_rings = g_rain_rings;
    if (!g_maps_live && maps_wanted()) { /* switched on while playing: from here on textures get their maps */
        unsigned i;
        make_maps();
        g_maps_live = 1;
        for (i = 0; i < NCACHE; i++) if (g_texs[i].key) { g_texs[i].named = 0; g_texs[i].name_tries = 0; } /* asked again at their next use */
        log_printf("vkr: surface-detail maps in use from now on (window glass or ground detail was switched on)");
    }
    f_frame.detail = g_detail ? g_detail_strength : 0.0f;
    f_frame.relief = g_relief;
    f_frame.ground_detail = g_ground_detail;
    f_frame.render_w = g_pic_w; f_frame.render_h = g_pic_h;
    if (!g_ground_on) f_frame.ground_detail = 0.0f;
    f_frame.joints = g_ground_on ? g_joints : 0.0f; f_frame.tyre_wear = g_ground_on ? g_tyre_wear : 0.0f; f_frame.puddles = g_ground_on ? g_puddles : 0.0f; f_frame.grass_depth = g_ground_on ? g_grass_depth : 0.0f;
    scene_want_survey(g_modern && g_shadows && !g_plain);
    f_frame.wind = g_plants_on ? g_wind : 0.0f; f_frame.plant_detail = g_plants_on ? g_plant_detail : 0.0f;
    {   /* The sun: the brightest light travelling downward in the first light set that has
         * lights. The game lights with three (seen at noon: the sun and two weaker fill
         * lights; at night one of them shines upward). How strong its shadows are follows
         * the weather: under a closed sky there is no sun to cast them. */
        static const float by_weather[4] = { 1.0f, 0.45f, 0.25f, 0.0f }; /* clear, cloudy, foggy, raining */
        uint32_t k; int b, best = -1, weather = scene_weather();
        static int said;
        f_frame.shadow_strength = 0.0f;
        f_frame.shadow_distance = g_shadow_distance;
        for (k = 0; k < f_nsets && !f_sets[k].nlights; k++) {}
        if (g_modern && g_shadows && weather < 0 && !said) { said = 1; log_printf("vkr: no sun shadows: they need module scene ([scene] Enabled=1)"); }
        if (g_shadows && k < f_nsets && weather >= 0) {
            const vkr_light *l = f_sets[k].lights;
            for (b = 0; b < f_sets[k].nlights; b++)
                if (l[b].dir[1] < -0.05f && (best < 0 || l[b].color[0] + l[b].color[1] + l[b].color[2] > l[best].color[0] + l[best].color[1] + l[best].color[2])) best = b;
            if (best >= 0) {
                memcpy(f_frame.sun_dir, l[best].dir, 12);
                f_frame.shadow_strength = g_shadow_strength * by_weather[weather];
            }
        }
    }
    plant_extents();
    shown = vkr_render(&f_frame, rc.right, rc.bottom);
    {   /* say when the sun's shadows start or stop being drawn */
        static int was = -1;
        int on, view, casters;
        vkr_shadow_info(&on, &view, &casters);
        if (shown && on != was) {
            was = on;
            log_printf("vkr: sun shadows %s: weather %d, view %d of %lu, %d draws cast, strength %.2f, reach %.0f, sunlight travels %.2f %.2f %.2f", on ? "drawn" : "not drawn", scene_weather(), view, (unsigned long)f_npasses, casters,
                       (double)f_frame.shadow_strength, (double)f_frame.shadow_distance, (double)f_frame.sun_dir[0], (double)f_frame.sun_dir[1], (double)f_frame.sun_dir[2]);
        }
    }
    if (shown) show_child(1);
    st_overlay += t1 - t0;
    st_render += now_us() - t1;
    if (t1 - t0 > mx_overlay) mx_overlay = t1 - t0;
    if (now_us() - t1 > mx_render) mx_render = now_us() - t1;
    if (cur_capture > mx_capture_frame) mx_capture_frame = cur_capture;
    cur_capture = 0;
    st_frames++;
    return shown;
}

static HRESULT WINAPI my_BeginScene(IDirect3DDevice7 *d)
{
    POINT pt = { 0, 0 };
    int pw = 0, ph = 0, want = g_want_active && !g_failed;
    /* Only in a race, where the picture has the window's size. Menus are 640x480 and 2D. */
    if (want && !g_swallow_only) {
        HWND hwnd = *(HWND *)GAME_HWND_ADDR;
        RECT rc = { 0, 0, 0, 0 };
        display_window_to_picture(&pt, &pw, &ph);
        if (hwnd) GetClientRect(hwnd, &rc);
        /* (the picture is the window's size, or the size set in [display] Width/Height: then ours is worked out at that size and stretched) */
        if (!hwnd || rc.right <= 0 || pw <= 640 || ph <= 0 || pw > rc.right || ph > rc.bottom) want = 0;
    }
    if (want && !g_swallow_only) {
        /* The renderer must exist before the first draw is captured: textures go to it as they are met. */
        HWND hwnd = *(HWND *)GAME_HWND_ADDR;
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (!ensure_window(hwnd, &rc)) {
            g_failed = 1;
            want = 0;
            log_printf("vkr: renderer not available, the game draws by itself");
        }
    }
    g_active = want;
    if (g_active) {
        g_pic_w = pw; g_pic_h = ph;
        if (g_state_dev != d) read_state(d);
        f_new_scene = 1; /* keep the last frame until this scene brings draws: a paused game draws none */
        /* our picture replaces the 3D one: the render surface only carries the 2D layer, on the key colour */
        f_keyed = f_ndraws > 0 || g_test_key_always; /* a frame of ours to show: the last one, kept while the game draws nothing (a pause) */
        if (f_keyed) {   /* Direct3D clears the current viewport only, and with the large map that is the
             * upper half at this point: the lower half kept the last frames' 2D layer (the
             * speed digits piled up). So: the whole surface, then the game's viewport again. */
            D3DVIEWPORT7 was, whole = { 0, 0, pw, ph, 0.0f, 1.0f };
            int got = SUCCEEDED(IDirect3DDevice7_GetViewport(d, &was));
            if (got) real_SetViewport(d, &whole);
            real_Clear(d, 0, NULL, D3DCLEAR_TARGET, KEY_ARGB, 1.0f, 0);
            if (got) real_SetViewport(d, &was);
        }
    } else {
        show_child(0);
    }
    return real_BeginScene(d);
}

static HRESULT WINAPI my_EndScene(IDirect3DDevice7 *d)
{
    HRESULT hr = real_EndScene(d);
    if (g_active && !g_swallow_only) {
        if (g_verify_frames > 0) g_verify_frames--;
        if (g_report_at && g_frame_no == g_report_at) {
            int k;
            log_printf("vkr: state report, frame %d: draws | zenable zwrite zfunc zbias | blend atest afunc aref | fog lighting | colorop alphaop | filters mag/min/mip | texture", g_frame_no);
            for (k = 0; k < g_nreport; k++) {
                const DWORD *v = g_report[k].v;
                log_printf("vkr:   %5d | %lu %lu %lu %lu | %lu %lu %lu %lu | %lu %lu | %lu %lu | %lx | %lu", g_report[k].n, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13]);
            }
            log_printf("vkr:   fog: color %08lx mode table %lu vertex %lu start %g end %g density %g, shademode %lu, specular %lu, mipmap lod bias %g, zbuffer bits unknown",
                       s_rs[D3DRENDERSTATE_FOGCOLOR], s_rs[D3DRENDERSTATE_FOGTABLEMODE], s_rs[D3DRENDERSTATE_FOGVERTEXMODE],
                       (double)as_float(s_rs[D3DRENDERSTATE_FOGSTART]), (double)as_float(s_rs[D3DRENDERSTATE_FOGEND]), (double)as_float(s_rs[D3DRENDERSTATE_FOGDENSITY]),
                       s_rs[D3DRENDERSTATE_SHADEMODE], s_rs[D3DRENDERSTATE_SPECULARENABLE], (double)as_float(s_tss0[D3DTSS_MIPMAPLODBIAS]));
        }
        g_frame_no++;
    }
    if (GetTickCount() - st_last_log > 10000) {
        log_printf("vkr: textures written by the game and copied %ld; loads: no source %ld, part patched %ld, no description %ld, source lock failed %ld, not followed %ld, whole copied %ld; read back: never loaded %ld, loaded %ld",
                   st_written, st_why[0], st_why[1], st_why[2], st_why[3], st_why[4], st_why[5], st_why[6], st_why[7]);
        memset(st_why, 0, sizeof(st_why));
        st_written = 0;
        if (st_frames)
            log_printf("vkr: %ld frames, %ld draws per frame, capture %.2f ms, 2D layer %.2f ms, render %.2f ms per frame; uploads: %ld textures, %ld vertex buffers; "
                       "skipped draws %ld, line draws %ld, strided draws %ld, walls layered %ld, extra views %ld, viewport changes %ld, depth clears %ld, state mismatches %ld, draws in a state not reproduced %ld, light sets in the last frame %lu (over the limit %ld); textures changed by Lock %ld, Blt %ld, BltFast %ld, Load %ld (same source again %ld, copies %.2f ms per frame), Release %ld, read back %ld; worst: capture of a frame %.1f ms, one texture %.1f, one vertex buffer %.1f, 2D layer %.1f, render %.1f",
                       st_frames, st_draws / st_frames, st_capture / 1000.0 / st_frames, st_overlay / 1000.0 / st_frames, st_render / 1000.0 / st_frames,
                       st_tex_uploads, st_vb_copies, st_skipped, st_lines, st_strided, st_layered, st_camera_changes, st_viewports, st_zclears, st_mismatch, st_unhandled, (unsigned long)f_nsets, st_sets_full,
                       st_by_cause[0], st_by_cause[1], st_by_cause[2], st_by_cause[3], st_same_src, st_load_time / 1000.0 / st_frames, st_by_cause[4], st_slow_reads,
                       mx_capture_frame / 1000.0, mx_tex / 1000.0, mx_vb / 1000.0, mx_overlay / 1000.0, mx_render / 1000.0);
        if (st_frames) {
            {
                int on, view, casters;
                vkr_shadow_info(&on, &view, &casters);
                log_printf("vkr: sun shadows %s, view %d of %lu, %d draws cast, sunlight travels %.2f %.2f %.2f; ambient occlusion %s; reflections %s, sky map %s, %d draws of the game's shine left out; textures with the game's name %ld, without %ld, surfaces that changed texture %ld", on ? "drawn" : "not drawn", view, (unsigned long)f_npasses, casters,
                           (double)f_frame.sun_dir[0], (double)f_frame.sun_dir[1], (double)f_frame.sun_dir[2], vkr_ao_drawn() ? "drawn" : "not drawn", vkr_refl_drawn() ? "drawn" : "not drawn", vkr_env_drawn() ? "drawn" : "not drawn", vkr_shine_hidden(), st_tex_named, st_tex_unnamed, st_tex_renamed);
                {
                    int pieces, verts, drawn;
                    vkr_keep_info(&pieces, &verts, &drawn);
                    int blocks, blocks_ever;
                    scene_pages_info(&blocks, &blocks_ever);
                    {
                        long walks, nodes, refused;
                        scene_walk_info(&walks, &nodes, &refused);
                        log_printf("vkr: the game's texture list walked %ld times, %ld objects read, %ld reads refused", walks, nodes, refused);
                    }
                    log_printf("vkr: shadow casters kept: %d pieces of the city (%d vertices), %d of them drawn in place of what the game left out; the game drew %d blocks of the city in the last frame, %d different ones so far, %d more drawn once out of sight", pieces, verts, drawn, blocks, blocks_ever, scene_survey_count());
                }
            }
            if (g_report_glows > 0) {
                /* diagnostic for the night lights: every glow the game drew in this frame */
                uint32_t i, shown = 0, total = 0;
                g_report_glows--;
                for (i = 0; i < f_ndraws; i++) {
                    const vkr_draw *d = &f_draws[i];
                    float c[3] = { 0, 0, 0 }, col[4] = { 0, 0, 0, 0 }, ext = 0, nrm[3] = { 0, 0, 0 };
                    uint32_t k, n = 0, t;
                    const char *name = NULL;
                    if (d->kind != VKR_KIND_GLOW || !d->index_count) continue;
                    total++;
                    if (shown >= 400) continue;
                    for (k = 0; k < d->index_count; k++) {
                        const vkr_vertex *v = &f_verts[f_idx[d->first_index + k]];
                        const float *m = d->world;
                        c[0] += v->pos[0] * m[0] + v->pos[1] * m[4] + v->pos[2] * m[8] + m[12];
                        c[1] += v->pos[0] * m[1] + v->pos[1] * m[5] + v->pos[2] * m[9] + m[13];
                        c[2] += v->pos[0] * m[2] + v->pos[1] * m[6] + v->pos[2] * m[10] + m[14];
                        col[0] += v->bgra[2]; col[1] += v->bgra[1]; col[2] += v->bgra[0]; col[3] += v->bgra[3];
                        n++;
                    }
                    c[0] /= n; c[1] /= n; c[2] /= n;
                    for (k = 0; k < d->index_count; k++) {
                        const vkr_vertex *v = &f_verts[f_idx[d->first_index + k]];
                        const float *m = d->world;
                        float x = v->pos[0] * m[0] + v->pos[1] * m[4] + v->pos[2] * m[8] + m[12] - c[0], y = v->pos[0] * m[1] + v->pos[1] * m[5] + v->pos[2] * m[9] + m[13] - c[1],
                              z = v->pos[0] * m[2] + v->pos[1] * m[6] + v->pos[2] * m[10] + m[14] - c[2], r = sqrtf(x * x + y * y + z * z);
                        if (r > ext) ext = r;
                    }
                    if (d->index_count >= 3) { /* the first triangle's facing */
                        const vkr_vertex *a = &f_verts[f_idx[d->first_index]], *b = &f_verts[f_idx[d->first_index + 1]], *e = &f_verts[f_idx[d->first_index + 2]];
                        float u[3] = { b->pos[0] - a->pos[0], b->pos[1] - a->pos[1], b->pos[2] - a->pos[2] }, w[3] = { e->pos[0] - a->pos[0], e->pos[1] - a->pos[1], e->pos[2] - a->pos[2] };
                        float l;
                        nrm[0] = u[1] * w[2] - u[2] * w[1]; nrm[1] = u[2] * w[0] - u[0] * w[2]; nrm[2] = u[0] * w[1] - u[1] * w[0];
                        l = sqrtf(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
                        if (l > 0) { nrm[0] /= l; nrm[1] /= l; nrm[2] /= l; }
                    }
                    for (t = 0; t < NCACHE && !name; t++)
                        if (g_texs[t].key && g_texs[t].texture == d->texture && d->texture) name = scene_texture_name(g_texs[t].key, g_texs[t].last_src, (unsigned long)g_frame_no);
                    {
                        /* a vehicle's body drawn under the same object number: its heading */
                        uint32_t j; int body = 0; float hx = 0, hz = 0, bx = 0, bz = 0;
                        for (j = 0; j < f_ndraws && !body; j++)
                            if (f_draws[j].object == d->object && d->object && f_draws[j].kind == VKR_KIND_VEHICLE) { body = 1; hx = f_draws[j].world[8]; hz = f_draws[j].world[10]; bx = f_draws[j].world[12]; bz = f_draws[j].world[14]; }
                        if (body) log_printf("vkr:   glow %lu's object has a vehicle body at %.1f %.1f, its z axis %.2f %.2f", (unsigned long)i, (double)bx, (double)bz, (double)hx, (double)hz);
                    }
                    log_printf("vkr: glow %lu: object %lu, %lu indices, at %.1f %.1f %.1f, reach %.2f, facing %.2f %.2f %.2f, colour %.0f %.0f %.0f alpha %.0f, texture %s, flags %lx, pass %lu",
                               (unsigned long)i, (unsigned long)d->object, (unsigned long)d->index_count, (double)c[0], (double)c[1], (double)c[2], (double)ext,
                               (double)nrm[0], (double)nrm[1], (double)nrm[2], (double)(col[0] / n), (double)(col[1] / n), (double)(col[2] / n), (double)(col[3] / n),
                               name ? name : "(no name)", (unsigned long)d->flags, (unsigned long)d->pass);
                    shown++;
                }
                {
                    const float *m = f_passes[0].view;
                    log_printf("vkr: glows in this frame: %lu (%lu listed); camera at %.1f %.1f %.1f looking along %.2f %.2f %.2f", (unsigned long)total, (unsigned long)shown,
                               (double)-(m[12] * m[0] + m[13] * m[1] + m[14] * m[2]), (double)-(m[12] * m[4] + m[13] * m[5] + m[14] * m[6]), (double)-(m[12] * m[8] + m[13] * m[9] + m[14] * m[10]),
                               (double)m[2], (double)m[6], (double)m[10]);
                }
            }
            { unsigned nb, res, use; vkr_texture_memory(&nb, &res, &use); log_printf("vkr: texture memory: %u blocks, %u MB reserved, %u MB in use", nb, res >> 10, use >> 10); }
            if (g_modern) log_printf("vkr: surface detail %s: %ld textures drawn with a map, %ld without one (%ld times a map was refused by a .none note, %ld times a surface with a map got another picture)", g_detail ? "on" : "off", st_maps_loaded, st_maps_missing, st_maps_none, st_maps_changed);
            if (g_modern) log_printf("vkr: night lights %s: %lu lamps known, %d lit in the last frame, %lu of them headlights (cars with headlight glows %lu, of them without a body drawn %lu, with one lamp %lu; beams of cars not drawn %lu); the picture stopped %lu times; street lamps %s (%lu of those known are lanterns); signals and tail lights %lu", g_lights ? "on" : "off", (unsigned long)g_nlamps, vkr_local_drawn(), (unsigned long)g_nheads, (unsigned long)st_head_cars, (unsigned long)st_head_nobody, (unsigned long)st_head_single, (unsigned long)st_head_unseen, (unsigned long)st_night_asked, g_lamps_lit ? "lit" : "not lit", (unsigned long)g_nround, (unsigned long)st_small);
            log_printf("vkr: draws per frame by kind: not known %ld, sky %ld, ground and buildings %ld, standing objects %ld, vehicles %ld, pedestrians %ld, props %ld, "
                       "other moving objects %ld, the game's shadows %ld, glows %ld, effects %ld",
                       st_kind[0] / st_frames, st_kind[1] / st_frames, st_kind[2] / st_frames, st_kind[3] / st_frames, st_kind[4] / st_frames, st_kind[5] / st_frames,
                       st_kind[6] / st_frames, st_kind[7] / st_frames, st_kind[8] / st_frames, st_kind[9] / st_frames, st_kind[10] / st_frames);
        }
        memset(st_kind, 0, sizeof(st_kind));
        st_viewports = st_zclears = 0; st_unhandled = 0; st_sets_full = 0; st_layered = 0; st_strided = 0; st_lines = 0;
        st_frames = st_draws = st_skipped = st_tex_uploads = st_vb_copies = st_camera_changes = 0;
        st_capture = st_render = st_overlay = 0;
        memset(st_by_cause, 0, sizeof(st_by_cause));
        st_slow_reads = st_same_src = 0; st_load_time = 0;
        mx_tex = mx_vb = mx_capture_frame = mx_overlay = mx_render = 0;
        st_last_log = GetTickCount();
    }
    return hr;
}

/* Trees for the wind: the game draws a tree in several pieces (trunk, crown, leaves) about
 * the tree's own middle. All pieces placed at the same spot are one tree; its lowest point
 * and its height go into the pieces' world matrices (see VKR_PLANT). Modern mode only: the
 * original shaders take the matrix as it is. */
static void plant_extents(void)
{
    static struct { float at[3], lo, hi; } trees[256];
    static float lo_of[4096], hi_of[4096]; static uint32_t draw_of[4096];
    int ntrees = 0, nplants = 0, i, t;
    uint32_t k, j;
    if (!f_frame.modern) return;
    for (k = 0; k < f_ndraws && nplants < 4096; k++) {
        const vkr_draw *d = &f_draws[k];
        float lo = 1e9f, hi = -1e9f;
        if (!(d->flags & VKR_PLANT)) continue;
        for (j = 0; j < d->index_count; j++) { float y = f_verts[f_idx[d->first_index + j]].pos[1]; if (y < lo) lo = y; if (y > hi) hi = y; }
        if (lo > hi) continue;
        draw_of[nplants] = k; lo_of[nplants] = lo; hi_of[nplants] = hi; nplants++;
        for (t = 0; t < ntrees; t++) if (!memcmp(trees[t].at, &d->world[12], 12)) break;
        if (t == ntrees) { if (ntrees == 256) continue; memcpy(trees[t].at, &d->world[12], 12); trees[t].lo = lo; trees[t].hi = hi; ntrees++; }
        if (lo < trees[t].lo) trees[t].lo = lo;
        if (hi > trees[t].hi) trees[t].hi = hi;
    }
    for (i = 0; i < nplants; i++) {
        vkr_draw *d = &f_draws[draw_of[i]];
        float lo = lo_of[i], hi = hi_of[i];
        for (t = 0; t < ntrees; t++) if (!memcmp(trees[t].at, &d->world[12], 12)) { lo = trees[t].lo; hi = trees[t].hi; break; }
        d->plant_foot = lo; d->plant_height = hi - lo;
        /* A trunk is a prism of a few flat sides: its corners get the mean direction of the
         * sides meeting there, so that light runs round it smoothly. */
        if (!(d->flags & VKR_ALPHATEST) && d->index_count <= 600 && d->index_count % 3 == 0) {
            static float sum[600][3];
            uint32_t a, b;
            memset(sum, 0, sizeof(float) * 3 * d->index_count);
            for (a = 0; a + 2 < d->index_count; a += 3) {
                const float *p0 = f_verts[f_idx[d->first_index + a]].pos, *p1 = f_verts[f_idx[d->first_index + a + 1]].pos, *p2 = f_verts[f_idx[d->first_index + a + 2]].pos;
                float e1[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] }, e2[3] = { p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2] };
                float fn[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
                const float *old = f_verts[f_idx[d->first_index + a]].normal;
                if (fn[0] * old[0] + fn[1] * old[1] + fn[2] * old[2] < 0.0f) { fn[0] = -fn[0]; fn[1] = -fn[1]; fn[2] = -fn[2]; } /* the way the game's own normal points */
                for (b = 0; b < d->index_count; b++) { /* every corner at one of this side's three places */
                    const float *q = f_verts[f_idx[d->first_index + b]].pos;
                    if (!memcmp(q, p0, 12) || !memcmp(q, p1, 12) || !memcmp(q, p2, 12)) { sum[b][0] += fn[0]; sum[b][1] += fn[1]; sum[b][2] += fn[2]; }
                }
            }
            for (b = 0; b < d->index_count; b++) {
                float len = (float)sqrt(sum[b][0] * sum[b][0] + sum[b][1] * sum[b][1] + sum[b][2] * sum[b][2]);
                float *nrm = f_verts[f_idx[d->first_index + b]].normal;
                if (len > 1e-9f && (nrm[0] != 0.0f || nrm[1] != 0.0f || nrm[2] != 0.0f)) { nrm[0] = sum[b][0] / len; nrm[1] = sum[b][1] / len; nrm[2] = sum[b][2] / len; }
            }
        }
    }
}

/* ---- the settings menu (F9; vkr_menu.c) ---- */
static menu_item g_menu[] = {
    { "MODERN LOOK", MENU_SWITCH, &g_modern, "Modern", 0, 0 },
    { "EXPOSURE", MENU_PERCENT, &g_exposure, "Exposure", 5, 300 },
    { "LIGHT AND SHADE", MENU_HEADING, NULL, NULL, 0, 0 },
    { "SUN SHADOWS", MENU_SWITCH, &g_shadows, "Shadows", 0, 0 },
    { "SHADOW STRENGTH", MENU_PERCENT, &g_shadow_strength, "ShadowStrength", 10, 100 },
    { "AMBIENT OCCLUSION", MENU_SWITCH, &g_ao, "AmbientOcclusion", 0, 0 },
    { "OCCLUSION STRENGTH", MENU_PERCENT, &g_ao_strength, "AoStrength", 10, 200 },
    { "NIGHT LIGHTS", MENU_SWITCH, &g_lights, "Lights", 0, 0 },
    { "LAMP STRENGTH", MENU_PERCENT, &g_light_strength, "LightStrength", 10, 300 },
    { "HEADLIGHT BEAMS", MENU_SWITCH, &g_headlights, "Headlights", 0, 0 },
    { "HEADLIGHT STRENGTH", MENU_PERCENT, &g_head_strength, "HeadlightStrength", 10, 300 },
    { "REFLECTIONS", MENU_HEADING, NULL, NULL, 0, 0 },
    { "REFLECTIONS", MENU_SWITCH, &g_refl, "Reflections", 0, 0 },
    { "REFLECTION STRENGTH", MENU_PERCENT, &g_refl_strength, "ReflectionStrength", 10, 200 },
    { "RAIN RINGS", MENU_PERCENT, &g_rain_rings, "RainRings", 25, 200 },
    { "PUDDLES IN TRACKS AND JOINTS", MENU_PERCENT, &g_puddles, "Puddles", 25, 100 },
    { "SURFACES", MENU_HEADING, NULL, NULL, 0, 0 },
    { "WINDOW GLASS FROM MAPS", MENU_SWITCH, &g_detail, "Detail", 0, 0 },
    { "WINDOW RELIEF", MENU_CM, &g_relief, "Relief", 5, 60 },
    { "GROUND", MENU_HEADING, NULL, NULL, 0, 0 },
    { "GROUND DETAIL", MENU_SWITCH, &g_ground_on, "Ground", 0, 0 },
    { "GROUND GRAIN", MENU_PERCENT, &g_ground_detail, "GroundDetail", 10, 200 },
    { "PAVEMENT JOINTS", MENU_CM, &g_joints, "Joints", 1, 6 },
    { "TYRE WEAR ON ROADS", MENU_PERCENT, &g_tyre_wear, "TyreWear", 10, 200 },
    { "GRASS BLADES", MENU_PERCENT, &g_grass_depth, "GrassDepth", 25, 200 },
    { "PLANTS", MENU_HEADING, NULL, NULL, 0, 0 },
    { "WIND AND PLANT DETAIL", MENU_SWITCH, &g_plants_on, "Plants", 0, 0 },
    { "WIND IN PALMS AND TREES", MENU_PERCENT, &g_wind, "Wind", 10, 300 },
    { "TRUNK AND LEAF DETAIL", MENU_PERCENT, &g_plant_detail, "PlantDetail", 10, 200 },
    { "SETTINGS", MENU_HEADING, NULL, NULL, 0, 0 },
    { "SAVE AS DEFAULT", MENU_SAVE, NULL, NULL, 0, 0 },
};
#define N_MENU ((int)(sizeof(g_menu) / sizeof(g_menu[0])))

/* The panel goes into the picture of the game's 2D layer. read_overlay leaves rows without
 * content as they were (they are not sent): with the menu open they are cleared and the
 * whole picture is sent. */
static void menu_over(void)
{
    int nb, b, i;
    static unsigned char has[512];
    if (!menu_open() || !g_ov || g_ov_w <= 0 || g_ov_h <= 0) return;
    nb = (g_ov_h + BAND - 1) / BAND;
    if (nb > (int)sizeof(has)) return;
    memset(has, 0, sizeof(has));
    if (f_frame.overlay)
        for (i = 0; i < f_frame.overlay_nruns; i++)
            for (b = f_frame.overlay_runs[i].y0 / BAND; b * BAND < f_frame.overlay_runs[i].y1 && b < nb; b++) has[b] = 1;
    for (b = 0; b < nb; b++)
        if (!has[b]) {
            int y0 = b * BAND, y1 = y0 + BAND < g_ov_h ? y0 + BAND : g_ov_h;
            memset(g_ov + (size_t)y0 * g_ov_w * 4, 0, (size_t)(y1 - y0) * g_ov_w * 4);
        }
    {   /* the mouse: where it is in the game's window, in the 2D layer's pixels */
        HWND hwnd = *(HWND *)GAME_HWND_ADDR;
        POINT pt; RECT rc;
        int mx = -1, my = -1;
        if (hwnd && GetForegroundWindow() == hwnd && GetCursorPos(&pt) && ScreenToClient(hwnd, &pt) && GetClientRect(hwnd, &rc) && rc.right > 0 && rc.bottom > 0 &&
            pt.x >= 0 && pt.y >= 0 && pt.x < rc.right && pt.y < rc.bottom) { mx = (int)((long long)pt.x * g_ov_w / rc.right); my = (int)((long long)pt.y * g_ov_h / rc.bottom); }
        menu_mouse(g_menu, N_MENU, g_ov_w, g_ov_h, mx, my, (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0, (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
    }
    {
        char status[32];
        snprintf(status, sizeof(status), "%d FRAMES PER SECOND", g_fps);
        menu_draw(g_ov, g_ov_w, g_ov_h, g_menu, N_MENU, g_plain ? "F8: EFFECTS ARE OFF FOR THE MOMENT" : NULL, g_fps > 0 ? status : NULL);
    }
    f_frame.overlay = g_ov; f_frame.overlay_w = g_ov_w; f_frame.overlay_h = g_ov_h;
    f_frame.overlay_nruns = 1; f_frame.overlay_runs[0].y0 = 0; f_frame.overlay_runs[0].y1 = g_ov_h;
}

/* Watcher thread. This module is last in the table, so its hooks are installed last and
 * called first: a swallowed draw never reaches the other modules or Direct3D. */
static void tick(void)
{
    static int key_was_down;
    IDirect3DDevice7 *dev = *(IDirect3DDevice7 **)GAME_LPD3DDEV_ADDR;
    char path[MAX_PATH];
    int down = game_has_focus() && (GetAsyncKeyState(VK_F10) & 0x8000) != 0; /* (keys only while the game has the keyboard) */
    {
        /* Keys: F10 our renderer or the game's, F9 the menu, F8 all effects off for the
         * moment (the original look; the settings stay). Everything else is in the menu;
         * the files mm2fix.<name> still switch single parts (scripts/ctl.sh). */
        static int f8_was;
        int f8 = game_has_focus() && (GetAsyncKeyState(VK_F8) & 0x8001) != 0; /* (the low bit: pressed and let go between two looks) */
        char plain[MAX_PATH];
        snprintf(plain, sizeof(plain), "%smm2fix.plain", game_dir());
        if ((f8 && !f8_was) || DeleteFileA(plain)) { g_plain = !g_plain; log_printf("vkr: effects %s", g_plain ? "off for the moment (F8)" : "back on"); }
        f8_was = f8;
        menu_tick(g_menu, N_MENU);
        {
            char kinds[MAX_PATH];
            snprintf(kinds, sizeof(kinds), "%smm2fix.kinds", game_dir());
            if (DeleteFileA(kinds)) { g_show_kinds = !g_show_kinds; log_printf("vkr: tint by kind %s", g_show_kinds ? "on" : "off"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.modern", game_dir());
            if (DeleteFileA(file)) { g_modern = !g_modern; log_printf("vkr: %s", g_modern ? "modern mode (linear light, tone curve)" : "original look"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.ground", game_dir());
            if (DeleteFileA(file)) { g_ground_on = !g_ground_on; log_printf("vkr: ground detail (grain, joints, wheel tracks, grass) %s (modern mode only)", g_ground_on ? "on" : "off"); }
            snprintf(file, sizeof(file), "%smm2fix.relief", game_dir());
            if (DeleteFileA(file)) { static float kept = 0.2f; float t = g_relief; g_relief = kept; kept = t; log_printf("vkr: relief %s (modern mode only)", g_relief > 0.0f ? "on" : "off"); }
            snprintf(file, sizeof(file), "%smm2fix.layerwalls", game_dir()); /* (for the depth experiment, research 64) */
            if (DeleteFileA(file)) { g_layer_walls = !g_layer_walls; log_printf("vkr: walls in one plane are %s", g_layer_walls ? "layered" : "left as the game draws them"); }
            snprintf(file, sizeof(file), "%smm2fix.detail", game_dir());
            if (DeleteFileA(file)) { g_detail = !g_detail; log_printf("vkr: surface detail %s (modern mode only)", g_detail ? "on" : "off"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.lights", game_dir());
            if (DeleteFileA(file)) { g_lights = !g_lights; log_printf("vkr: night lights %s (modern mode only)", g_lights ? "on" : "off"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.reflections", game_dir());
            if (DeleteFileA(file)) { g_refl = !g_refl; log_printf("vkr: reflections %s (modern mode only)", g_refl ? "on" : "off"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.ao", game_dir());
            if (DeleteFileA(file)) { g_ao = !g_ao; log_printf("vkr: ambient occlusion %s (modern mode only)", g_ao ? "on" : "off"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.shadows", game_dir());
            if (DeleteFileA(file)) { g_shadows = !g_shadows; log_printf("vkr: sun shadows %s (modern mode only)", g_shadows ? "on" : "off"); }
        }
    }
    snprintf(path, sizeof(path), "%smm2fix.vkr", game_dir());
    if (DeleteFileA(path) || (down && !key_was_down)) {
        InterlockedExchange(&g_want_active, !g_want_active);
        log_printf("vkr: %s", g_want_active ? "on" : "off (the game's own picture)");
    }
    key_was_down = down;
    {   /* follow texture writes from the start: every DirectDraw surface shares the render surface's vtable */
        IDirectDrawSurface7 *rend = *(IDirectDrawSurface7 **)GAME_LPDSREND_ADDR;
        if (rend) hook_surface_vtable(rend);
    }
    if (dev && dev != g_dev) {
        void **vt = com_vtable(dev);
        if (vt) g_dev = dev; /* (a vtable that could not be read: try again at the next tick) */
#define HOOK(method, mine, real) \
    hook_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, method) / sizeof(void *)), mine, &real);
        HOOK(BeginScene, my_BeginScene, real_BeginScene)
        HOOK(EndScene, my_EndScene, real_EndScene)
        HOOK(SetRenderState, my_SetRenderState, real_SetRenderState)
        HOOK(SetTextureStageState, my_SetTextureStageState, real_SetTextureStageState)
        HOOK(SetTexture, my_SetTexture, real_SetTexture)
        HOOK(SetTransform, my_SetTransform, real_SetTransform)
        HOOK(MultiplyTransform, my_MultiplyTransform, real_MultiplyTransform)
        HOOK(SetMaterial, my_SetMaterial, real_SetMaterial)
        HOOK(SetLight, my_SetLight, real_SetLight)
        HOOK(LightEnable, my_LightEnable, real_LightEnable)
        HOOK(Load, my_Load, real_Load)
        HOOK(Clear, my_Clear, real_Clear)
        HOOK(SetViewport, my_SetViewport, real_SetViewport)
        HOOK(DrawPrimitive, my_DrawPrimitive, real_DrawPrimitive)
        HOOK(DrawIndexedPrimitive, my_DrawIndexedPrimitive, real_DrawIndexedPrimitive)
        HOOK(DrawPrimitiveStrided, my_DrawPrimitiveStrided, real_DrawPrimitiveStrided)
        HOOK(DrawIndexedPrimitiveStrided, my_DrawIndexedPrimitiveStrided, real_DrawIndexedPrimitiveStrided)
        HOOK(DrawPrimitiveVB, my_DrawPrimitiveVB, real_DrawPrimitiveVB)
        HOOK(DrawIndexedPrimitiveVB, my_DrawIndexedPrimitiveVB, real_DrawIndexedPrimitiveVB)
#undef HOOK
        g_state_dev = NULL; /* a new device starts from its own defaults: read them at the next scene */
        log_printf("vkr: hooked Direct3D device %p", (void *)dev);
    }
}

static void init(void)
{
    g_swallow_only = cfg_int("vkr", "Swallow", 0);
    g_verify_frames = cfg_int("vkr", "Verify", 0);
    g_report_at = cfg_int("vkr", "Report", 0);
    g_options.msaa = cfg_int("vkr", "Msaa", 4);
    g_options.anisotropy = cfg_int("vkr", "Anisotropy", 16);
    g_want_active = cfg_int("vkr", "Active", 1);
    g_layer_walls = cfg_int("vkr", "LayerWalls", 1);
    g_show_kinds = cfg_int("vkr", "ShowKinds", 0);
    g_modern = cfg_int("vkr", "Modern", 0);
    g_lights = cfg_int("vkr", "Lights", 1);                          /* in the modern mode: lamps light what is near them */
    g_light_strength = (float)cfg_int("vkr", "LightStrength", 100) / 100.0f; /* percent */
    g_head_strength = (float)cfg_int("vkr", "HeadlightStrength", 100) / 100.0f; /* percent */
    g_dusk_beams = (float)cfg_int("vkr", "DuskHeadlights", 35) / 100.0f;      /* percent of the night strength while the street lamps are not lit */
    g_rain_rings = (float)cfg_int("vkr", "RainRings", 25) / 100.0f; /* in rain: drops' rings on puddles and water; 0 = none */
    g_detail = cfg_int("vkr", "Detail", 1);                          /* in the modern mode: the textures' surface-detail maps (mm2fix-maps), where there are any */
    g_detail_strength = (float)cfg_int("vkr", "DetailStrength", 100) / 100.0f;
    g_make_maps = cfg_int("vkr", "MakeMaps", 1);
    g_joints = (float)cfg_int("vkr", "Joints", 2) / 100.0f;             /* centimetres: depth of the joints between pavement slabs; 0 = flat */
    g_tyre_wear = (float)cfg_int("vkr", "TyreWear", 100) / 100.0f;      /* percent: wheel tracks along the lanes */
    g_puddles = (float)cfg_int("vkr", "Puddles", 100) / 100.0f;         /* percent: in rain, water gathers in tracks, joints and along kerbs */
    g_grass_depth = (float)cfg_int("vkr", "GrassDepth", 50) / 100.0f;  /* percent: grass blades with height near the camera */
    g_ground_on = cfg_int("vkr", "Ground", 1);  /* all of the ground's detail: grain, joints, wheel tracks, grass blades */
    g_plants_on = cfg_int("vkr", "Plants", 1);  /* wind in palms and trees, detail on trunks and leaves */
    g_wind = (float)cfg_int("vkr", "Wind", 100) / 100.0f;               /* percent: palms and trees sway */
    g_plant_detail = (float)cfg_int("vkr", "PlantDetail", 100) / 100.0f; /* percent: made-up detail on trunks and leaves */
    g_ground_detail = (float)cfg_int("vkr", "GroundDetail", 50) / 100.0f;  /* in the modern mode: fine grain on roads, pavements and grass */
    g_relief = (float)cfg_int("vkr", "Relief", 5) / 100.0f;              /* centimetres the marked windows sit back in the wall; 0 = flat. An experiment: off (research 58) */
    g_small_lights = cfg_int("vkr", "SmallLights", 1);               /* with Lights: signals and tail lights colour what is near them */
    g_headlights = cfg_int("vkr", "Headlights", 1);                  /* with Lights: the cars' beams */
    g_refl = cfg_int("vkr", "Reflections", 1);                       /* in the modern mode */
    g_refl_strength = (float)cfg_int("vkr", "ReflectionStrength", 30) / 100.0f; /* percent */
    g_refl_show = cfg_int("vkr", "ReflShow", 0);
    g_keep_casters = cfg_int("vkr", "KeepCasters", 1);
    g_report_glows = cfg_int("vkr", "ReportGlows", 0);
    g_dump_textures = cfg_int("vkr", "DumpTextures", 0); /* diagnostic: every texture to mm2fix-tex/ */
    g_test_key_always = cfg_int("vkr", "TestKeyAlways", 0);
    vkr_test_invalid(cfg_int("vkr", "TestInvalid", 0)); /* test aid: one invalid Vulkan call, so that the validation test knows the layer listens */
    vkr_test_depth16(cfg_int("vkr", "TestDepth16", 0)); /* test aid: a 16-bit depth buffer as the game had (research 64) */
    vkr_test_fail(cfg_int("vkr", "TestFail", 0)); /* test aid: every n-th frame of the renderer fails on purpose */
    g_test_rename = cfg_int("vkr", "TestRename", 0); /* test aid: every texture's name is asked from the game in every frame */
    g_game_shine = cfg_int("vkr", "GameShine", 0);                   /* 1 = keep the game's own shine on cars beside our reflections */                     /* test view: the reflections alone */
    g_ao_show = cfg_int("vkr", "AoShow", 0);                         /* test view: the occlusion alone */
    g_ao = cfg_int("vkr", "AmbientOcclusion", 1);                    /* in the modern mode */
    g_ao_strength = (float)cfg_int("vkr", "AoStrength", 100) / 100.0f; /* percent */
    g_ao_radius = (float)cfg_int("vkr", "AoRadius", 120) / 100.0f;     /* centimetres */
    g_shadows = cfg_int("vkr", "Shadows", 1);                          /* in the modern mode */
    g_shadow_strength = (float)cfg_int("vkr", "ShadowStrength", 100) / 100.0f; /* percent */
    g_shadow_distance = (float)cfg_int("vkr", "ShadowDistance", 120);   /* metres from the camera */
    g_exposure = (float)cfg_int("vkr", "Exposure", 100) / 100.0f;   /* percent */
    g_glow_gain = (float)cfg_int("vkr", "GlowGain", 150) / 100.0f; /* percent */
    menu_load(g_menu, N_MENU); /* what the player saved in the menu wins over mm2fix.ini */
    log_printf("vkr: starts in the %s; parts switched on: shadows %d, ambient occlusion %d, reflections %d, night lights %d, window glass %d, ground detail %d",
               g_modern ? "modern look" : "original look", g_shadows, g_ao, g_refl, g_lights, g_detail, g_ground_on);
    vkr_keys_init(); /* the menu's keys stay the menu's while it is open (vkr_keys.c) */
    QueryPerformanceFrequency(&g_qpf);
    if (!g_swallow_only && !cfg_int("display", "Enabled", 0)) {
        log_printf("vkr: needs [display] Enabled=1; staying off");
        g_failed = 1;
    }
    log_printf("vkr: experimental renderer %s%s (F10 or the file mm2fix.vkr toggles)", g_want_active ? "on" : "off",
               g_swallow_only ? ", swallow only" : "");
}

const mm2_module mod_vkr = { "vkr", 0, init, tick };
