/* vkr: prototype of a renderer of our own behind the game's Direct3D calls. Off by default
 * and experimental; needs [display] Enabled=1 and Vulkan.
 *
 * While active, in a race:
 *   - the game's Direct3D state changes are passed on and also remembered here;
 *   - its draw calls are not passed on. Each is turned into a plain draw record
 *     (src/vkr/vkr.h): vertices in one layout, triangles, world matrix, material, state;
 *   - at the end of the scene the frame is drawn by our Vulkan renderer into a child
 *     window lying over the game's picture.
 * The game's own 2D output (HUD, pause menu) is underneath that window and not visible in
 * this prototype. Toggle with F10 or by creating "mm2fix.vkr" in the game folder: off
 * shows the game's own picture again.
 *
 * [vkr] Swallow=1 only drops the draw calls (no renderer): the measurement of what a
 * frame costs below the Direct3D interface. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "../vkr/vkr.h"
#include <d3d.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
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
static DWORD s_rs[256], s_tss0[40];
static IDirectDrawSurface7 *s_tex0;
static D3DMATRIX s_world, s_view, s_proj, s_texmat;
static D3DMATERIAL7 s_mat;
static D3DLIGHT7 s_light[8];
static BOOL s_light_on[8];

/* ---- the frame being captured ---- */
static vkr_vertex *f_verts; static uint32_t f_nverts, f_cap_verts;
static uint32_t *f_idx; static uint32_t f_nidx, f_cap_idx;
static vkr_draw *f_draws; static uint32_t f_ndraws, f_cap_draws;
static vkr_frame f_frame;
static int f_have_camera, f_have_lights;

/* ---- statistics, logged every few seconds ---- */
static LARGE_INTEGER g_qpf;
static LONGLONG st_capture, st_render;
static LONG st_frames, st_draws, st_skipped, st_tex_uploads, st_vb_copies, st_camera_changes, st_mismatch;
static DWORD st_last_log;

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
static HRESULT (WINAPI *real_Load)(IDirect3DDevice7 *, IDirectDrawSurface7 *, POINT *, IDirectDrawSurface7 *, RECT *, DWORD);
static HRESULT (WINAPI *real_DrawPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, WORD *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, WORD *, DWORD, DWORD);

/* ---- caches of what the game keeps in Direct3D objects ----
 * Keyed by object address. The game pools and reuses these objects, so every way their
 * contents can change marks the entry stale (Lock, Blt, Load) and the last Release drops it. */
typedef struct { void *key; uint32_t texture; int stale; } tex_entry;
typedef struct { void *key; BYTE *data; DWORD fvf, count, stride; int stale; } vb_entry;
#define NCACHE 4096 /* power of two */
static tex_entry g_texs[NCACHE];
static vb_entry g_vbs[NCACHE];
static int g_own_lock; /* our own read-only Lock must not mark anything stale */

static unsigned hash_ptr(void *p) { return (unsigned)(((ULONG_PTR)p >> 4) * 2654435761u) & (NCACHE - 1); }

static tex_entry *tex_find(void *key, int create)
{
    unsigned i = hash_ptr(key), n;
    for (n = 0; n < NCACHE; n++, i = (i + 1) & (NCACHE - 1)) {
        if (g_texs[i].key == key) return &g_texs[i];
        if (!g_texs[i].key) { if (!create) return NULL; g_texs[i].key = key; g_texs[i].stale = 1; return &g_texs[i]; }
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
static HRESULT (WINAPI *real_VbLock)(IDirect3DVertexBuffer7 *, DWORD, void **, DWORD *);
static HRESULT (WINAPI *real_VbProcess)(IDirect3DVertexBuffer7 *, DWORD, DWORD, DWORD, IDirect3DVertexBuffer7 *, DWORD, IDirect3DDevice7 *, DWORD);
static ULONG (WINAPI *real_VbRelease)(IDirect3DVertexBuffer7 *);

static void tex_stale(void *surface) { tex_entry *e = tex_find(surface, 0); if (e) e->stale = 1; }

static HRESULT WINAPI my_SurfLock(IDirectDrawSurface7 *s, RECT *r, DDSURFACEDESC2 *sd, DWORD flags, HANDLE h)
{ if (!g_own_lock) tex_stale(s); return real_SurfLock(s, r, sd, flags, h); }
static HRESULT WINAPI my_SurfBlt(IDirectDrawSurface7 *s, RECT *dr, IDirectDrawSurface7 *src, RECT *sr, DWORD flags, DDBLTFX *fx)
{ tex_stale(s); return real_SurfBlt(s, dr, src, sr, flags, fx); }
static HRESULT WINAPI my_SurfBltFast(IDirectDrawSurface7 *s, DWORD x, DWORD y, IDirectDrawSurface7 *src, RECT *sr, DWORD flags)
{ tex_stale(s); return real_SurfBltFast(s, x, y, src, sr, flags); }
static ULONG WINAPI my_SurfRelease(IDirectDrawSurface7 *s)
{
    ULONG left = real_SurfRelease(s);
    if (left == 0) { /* the address may be reused: forget what we know (the entry stays as a stale slot) */
        tex_entry *e = tex_find(s, 0);
        if (e) e->stale = 1;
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
    void *prev;
    if (vt == done) return;
    done = vt;
#define HOOK(method, mine, real) \
    prev = patch_vtable(vt, (int)(offsetof(IDirectDrawSurface7Vtbl, method) / sizeof(void *)), mine); \
    if (prev) *(void **)&real = prev;
    HOOK(Lock, my_SurfLock, real_SurfLock)
    HOOK(Blt, my_SurfBlt, real_SurfBlt)
    HOOK(BltFast, my_SurfBltFast, real_SurfBltFast)
    HOOK(Release, my_SurfRelease, real_SurfRelease)
#undef HOOK
}

static void hook_vb_vtable(IDirect3DVertexBuffer7 *vb)
{
    static void **done;
    void **vt = (void **)vb->lpVtbl;
    void *prev;
    if (vt == done) return;
    done = vt;
#define HOOK(method, mine, real) \
    prev = patch_vtable(vt, (int)(offsetof(IDirect3DVertexBuffer7Vtbl, method) / sizeof(void *)), mine); \
    if (prev) *(void **)&real = prev;
    HOOK(Lock, my_VbLock, real_VbLock)
    HOOK(ProcessVertices, my_VbProcess, real_VbProcess)
    HOOK(Release, my_VbRelease, real_VbRelease)
#undef HOOK
}

/* The texture's top level as 8-bit r, g, b, a, handed to the renderer. */
static uint32_t texture_for(IDirectDrawSurface7 *s)
{
    tex_entry *e;
    DDSURFACEDESC2 sd;
    if (!s) return 0;
    hook_surface_vtable(s);
    e = tex_find(s, 1);
    if (!e) return 0;
    if (!e->stale) return e->texture;
    memset(&sd, 0, sizeof(sd));
    sd.dwSize = sizeof(sd);
    g_own_lock = 1;
    if (SUCCEEDED(IDirectDrawSurface7_Lock(s, NULL, &sd, DDLOCK_READONLY | DDLOCK_WAIT, NULL))) {
        const DDPIXELFORMAT *pf = &sd.ddpfPixelFormat;
        DWORD masks[4] = { pf->dwRBitMask, pf->dwGBitMask, pf->dwBBitMask, (pf->dwFlags & DDPF_ALPHAPIXELS) ? pf->dwRGBAlphaBitMask : 0 };
        DWORD bytes = pf->dwRGBBitCount / 8, x, y;
        int shift[4], width[4], c;
        uint8_t *rgba = malloc((size_t)sd.dwWidth * sd.dwHeight * 4);
        for (c = 0; c < 4; c++) {
            shift[c] = width[c] = 0;
            if (masks[c]) {
                while (!((masks[c] >> shift[c]) & 1)) shift[c]++;
                while ((masks[c] >> (shift[c] + width[c])) & 1) width[c]++;
            }
        }
        if (rgba && (pf->dwFlags & DDPF_RGB) && (bytes == 2 || bytes == 4)) {
            for (y = 0; y < sd.dwHeight; y++) {
                const BYTE *row = (const BYTE *)sd.lpSurface + y * sd.lPitch;
                uint8_t *out = rgba + (size_t)y * sd.dwWidth * 4;
                for (x = 0; x < sd.dwWidth; x++) {
                    DWORD px = bytes == 2 ? *(const WORD *)(row + x * 2) : *(const DWORD *)(row + x * 4);
                    for (c = 0; c < 4; c++) {
                        DWORD max = (1u << width[c]) - 1;
                        out[x * 4 + c] = masks[c] ? (uint8_t)(((px & masks[c]) >> shift[c]) * 255 / max) : 255;
                    }
                }
            }
            e->texture = vkr_texture_set(e->texture, (int)sd.dwWidth, (int)sd.dwHeight, rgba);
            st_tex_uploads++;
            e->stale = e->texture == 0; /* failed: try again at the next use */
        } else {
            static int said;
            if (!said++) log_printf("vkr: texture format not handled (%lu bits, flags %lx)", pf->dwRGBBitCount, pf->dwFlags);
            e->stale = 0;
        }
        free(rgba);
        IDirectDrawSurface7_Unlock(s, NULL);
    }
    g_own_lock = 0;
    return e->texture;
}

static const BYTE *vb_contents(IDirect3DVertexBuffer7 *vb, DWORD *fvf, DWORD *stride, DWORD *count)
{
    vb_entry *e;
    hook_vb_vtable(vb);
    e = vb_find(vb, 1);
    if (!e) return NULL;
    if (e->stale) {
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
    s_tex0 = NULL;
    if (SUCCEEDED(IDirect3DDevice7_GetTexture(d, 0, &s_tex0)) && s_tex0) IDirectDrawSurface7_Release(s_tex0);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_WORLD, &s_world);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_VIEW, &s_view);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_PROJECTION, &s_proj);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_TEXTURE0, &s_texmat);
    IDirect3DDevice7_GetMaterial(d, &s_mat);
    for (i = 0; i < 8; i++) {
        s_light_on[i] = FALSE;
        memset(&s_light[i], 0, sizeof(s_light[i]));
        if (SUCCEEDED(IDirect3DDevice7_GetLightEnable(d, i, &s_light_on[i])) && s_light_on[i]) IDirect3DDevice7_GetLight(d, i, &s_light[i]);
    }
    g_state_dev = d;
}

static HRESULT WINAPI my_SetRenderState(IDirect3DDevice7 *d, D3DRENDERSTATETYPE s, DWORD v)
{ if ((DWORD)s < 256) s_rs[s] = v; return real_SetRenderState(d, s, v); }
static HRESULT WINAPI my_SetTextureStageState(IDirect3DDevice7 *d, DWORD stage, D3DTEXTURESTAGESTATETYPE s, DWORD v)
{ if (stage == 0 && (DWORD)s < 40) s_tss0[s] = v; return real_SetTextureStageState(d, stage, s, v); }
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
{ if (i < 8 && l) s_light[i] = *l; return real_SetLight(d, i, l); }
static HRESULT WINAPI my_LightEnable(IDirect3DDevice7 *d, DWORD i, BOOL on)
{ if (i < 8) s_light_on[i] = on; return real_LightEnable(d, i, on); }
static HRESULT WINAPI my_Load(IDirect3DDevice7 *d, IDirectDrawSurface7 *dst, POINT *pt, IDirectDrawSurface7 *src, RECT *r, DWORD flags)
{ tex_stale(dst); return real_Load(d, dst, pt, src, r, flags); }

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

static void capture(IDirect3DDevice7 *d, D3DPRIMITIVETYPE prim, DWORD fvf, DWORD stride, const BYTE *src, DWORD nverts, const WORD *idx, DWORD nidx)
{
    LONGLONG t0 = now_us();
    DWORD off_normal = 0, off_diffuse = 0, off_uv = 0, o = 12, n = idx ? nidx : nverts, ntri, i;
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
    if (g_verify_frames > 0) verify_state(d);
    ntri = prim == D3DPT_TRIANGLELIST ? n / 3 : (prim == D3DPT_TRIANGLESTRIP || prim == D3DPT_TRIANGLEFAN) ? (n >= 3 ? n - 2 : 0) : 0;
    if ((fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ || !ntri || !src) { st_skipped++; return; } /* lines, points, pre-transformed */
    if (has_normal) { off_normal = o; o += 12; }
    if (fvf & D3DFVF_RESERVED1) o += 4;
    if (has_diffuse) { off_diffuse = o; o += 4; }
    if (fvf & D3DFVF_SPECULAR) o += 4;
    off_uv = o;
    if (!reserve((void **)&f_verts, &f_cap_verts, f_nverts + nverts, sizeof(*f_verts)) ||
        !reserve((void **)&f_idx, &f_cap_idx, f_nidx + ntri * 3, sizeof(*f_idx)) ||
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
    if (prim == D3DPT_TRIANGLELIST) {
        for (i = 0; i < ntri * 3; i++) f_idx[f_nidx++] = V(i);
    } else if (prim == D3DPT_TRIANGLESTRIP) {
        for (i = 0; i < ntri; i++) { /* every second triangle is wound the other way */
            f_idx[f_nidx++] = V(i + (i & 1)); f_idx[f_nidx++] = V(i + 1 - (i & 1)); f_idx[f_nidx++] = V(i + 2);
        }
    } else {
        for (i = 0; i < ntri; i++) { f_idx[f_nidx++] = V(0); f_idx[f_nidx++] = V(i + 1); f_idx[f_nidx++] = V(i + 2); }
    }
#undef V

    dr = &f_draws[f_ndraws++];
    dr->first_index = first;
    dr->index_count = ntri * 3;
    dr->flags = 0;
    dr->texture = 0;
    if (s_tex0 && s_tss0[D3DTSS_COLOROP] != D3DTOP_DISABLE && has_uv) {
        dr->texture = texture_for(s_tex0);
        if (dr->texture) dr->flags |= VKR_TEXTURED;
    }
    if (s_rs[D3DRENDERSTATE_LIGHTING] && has_normal) dr->flags |= VKR_LIT;
    if (s_rs[D3DRENDERSTATE_ALPHATESTENABLE]) dr->flags |= VKR_ALPHATEST;
    if (s_rs[D3DRENDERSTATE_ALPHABLENDENABLE])
        dr->flags |= (s_rs[D3DRENDERSTATE_SRCBLEND] == D3DBLEND_ONE && s_rs[D3DRENDERSTATE_DESTBLEND] == D3DBLEND_ONE) ? VKR_BLEND_ADD : VKR_BLEND_ALPHA;
    if (!s_rs[D3DRENDERSTATE_ZENABLE]) dr->flags |= VKR_NO_ZTEST;
    if (!s_rs[D3DRENDERSTATE_ZWRITEENABLE]) dr->flags |= VKR_NO_ZWRITE;
    /* Blended and not written to the depth buffer: the game's shadows and marks, flat on the
     * road with no offset of their own. The game's 16-bit depth buffer hid that; ours is finer. */
    if (s_rs[D3DRENDERSTATE_ALPHABLENDENABLE] && !s_rs[D3DRENDERSTATE_ZWRITEENABLE] && s_rs[D3DRENDERSTATE_ZENABLE]) dr->flags |= VKR_DECAL;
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

    if (!f_have_camera) {
        DWORD fc = s_rs[D3DRENDERSTATE_FOGCOLOR];
        f_frame.fog_color[0] = ((fc >> 16) & 0xFF) / 255.0f; f_frame.fog_color[1] = ((fc >> 8) & 0xFF) / 255.0f; f_frame.fog_color[2] = (fc & 0xFF) / 255.0f;
        memcpy(&f_frame.fog_start, &s_rs[D3DRENDERSTATE_FOGSTART], 4); /* these two states hold floats */
        memcpy(&f_frame.fog_end, &s_rs[D3DRENDERSTATE_FOGEND], 4);
        memcpy(f_frame.view, &s_view, 64);
        memcpy(f_frame.proj, &s_proj, 64);
        f_have_camera = 1;
    } else if (memcmp(f_frame.view, &s_view, 64) || memcmp(f_frame.proj, &s_proj, 64)) {
        st_camera_changes++; /* not handled yet: one camera per frame */
    }
    if (!f_have_lights && (dr->flags & VKR_LIT)) {
        DWORD amb = s_rs[D3DRENDERSTATE_AMBIENT];
        f_frame.ambient[0] = ((amb >> 16) & 0xFF) / 255.0f; f_frame.ambient[1] = ((amb >> 8) & 0xFF) / 255.0f; f_frame.ambient[2] = (amb & 0xFF) / 255.0f;
        f_frame.nlights = 0;
        for (i = 0; i < 8 && f_frame.nlights < 4; i++) {
            if (!s_light_on[i] || s_light[i].dltType != D3DLIGHT_DIRECTIONAL) continue;
            memcpy(f_frame.lights[f_frame.nlights].dir, &s_light[i].dvDirection, 12);
            memcpy(f_frame.lights[f_frame.nlights].color, &s_light[i].dcvDiffuse, 12);
            f_frame.nlights++;
        }
        f_have_lights = 1;
    }
    st_draws++;
    st_capture += now_us() - t0;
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
        if (!hwnd || pw != rc.right || ph != rc.bottom || pw <= 640) want = 0;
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
        if (g_state_dev != d) read_state(d);
        f_nverts = f_nidx = f_ndraws = 0;
        f_have_camera = f_have_lights = 0;
    } else {
        show_child(0);
    }
    return real_BeginScene(d);
}

static HRESULT WINAPI my_EndScene(IDirect3DDevice7 *d)
{
    HRESULT hr = real_EndScene(d);
    if (g_active && !g_swallow_only) {
        HWND hwnd = *(HWND *)GAME_HWND_ADDR;
        RECT rc;
        if (f_ndraws && hwnd && GetClientRect(hwnd, &rc) && rc.right > 0) {
            LONGLONG t0 = now_us();
            f_frame.verts = f_verts; f_frame.nverts = f_nverts;
            f_frame.indices = f_idx; f_frame.nindices = f_nidx;
            f_frame.draws = f_draws; f_frame.ndraws = f_ndraws;
            if (vkr_render(&f_frame, rc.right, rc.bottom)) show_child(1);
            st_render += now_us() - t0;
            st_frames++;
        } else {
            show_child(0); /* nothing 3D this frame: let the game's own picture through */
        }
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
                       (double)*(float *)&s_rs[D3DRENDERSTATE_FOGSTART], (double)*(float *)&s_rs[D3DRENDERSTATE_FOGEND], (double)*(float *)&s_rs[D3DRENDERSTATE_FOGDENSITY],
                       s_rs[D3DRENDERSTATE_SHADEMODE], s_rs[D3DRENDERSTATE_SPECULARENABLE], (double)*(float *)&s_tss0[D3DTSS_MIPMAPLODBIAS]);
        }
        g_frame_no++;
    }
    if (GetTickCount() - st_last_log > 10000) {
        if (st_frames)
            log_printf("vkr: %ld frames, %ld draws per frame, capture %.2f ms, render %.2f ms per frame; uploads: %ld textures, %ld vertex buffers; "
                       "skipped draws %ld, camera changes %ld, state mismatches %ld",
                       st_frames, st_draws / st_frames, st_capture / 1000.0 / st_frames, st_render / 1000.0 / st_frames,
                       st_tex_uploads, st_vb_copies, st_skipped, st_camera_changes, st_mismatch);
        st_frames = st_draws = st_skipped = st_tex_uploads = st_vb_copies = st_camera_changes = 0;
        st_capture = st_render = 0;
        st_last_log = GetTickCount();
    }
    return hr;
}

/* Watcher thread. This module is last in the table, so its hooks are installed last and
 * called first: a swallowed draw never reaches the other modules or Direct3D. */
static void tick(void)
{
    static int key_was_down;
    IDirect3DDevice7 *dev = *(IDirect3DDevice7 **)GAME_LPD3DDEV_ADDR;
    char path[MAX_PATH];
    int down = (GetAsyncKeyState(VK_F10) & 0x8000) != 0;
    snprintf(path, sizeof(path), "%smm2fix.vkr", game_dir());
    if (DeleteFileA(path) || (down && !key_was_down)) {
        InterlockedExchange(&g_want_active, !g_want_active);
        log_printf("vkr: %s", g_want_active ? "on" : "off (the game's own picture)");
    }
    key_was_down = down;
    if (dev && dev != g_dev) {
        void **vt = (void **)dev->lpVtbl;
        void *prev;
        g_dev = dev;
#define HOOK(method, mine, real) \
    prev = patch_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, method) / sizeof(void *)), mine); \
    if (prev) *(void **)&real = prev;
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
        HOOK(DrawPrimitive, my_DrawPrimitive, real_DrawPrimitive)
        HOOK(DrawIndexedPrimitive, my_DrawIndexedPrimitive, real_DrawIndexedPrimitive)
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
    QueryPerformanceFrequency(&g_qpf);
    if (!g_swallow_only && !cfg_int("display", "Enabled", 0)) {
        log_printf("vkr: needs [display] Enabled=1; staying off");
        g_failed = 1;
    }
    log_printf("vkr: experimental renderer %s%s (F10 or the file mm2fix.vkr toggles)", g_want_active ? "on" : "off",
               g_swallow_only ? ", swallow only" : "");
}

const mm2_module mod_vkr = { "vkr", 0, init, tick };
