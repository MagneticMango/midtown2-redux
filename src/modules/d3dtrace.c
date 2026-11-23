/* d3dtrace: on request, write one frame's draw calls with the render state each was
 * drawn under. Request a frame by creating the file "mm2fix.trace" in the game folder;
 * the file is deleted when the trace starts. A diagnostic, off unless asked for.
 *
 * A second request file, "mm2fix.dump", writes the frame's complete draw stream in binary
 * to "mm2fix.frame": every draw's vertices, indices, matrices, material, lights and the
 * main render states, plus each texture's pixels once. tools/framedump.py reads it. The
 * file is game data and stays under work/.
 *
 * Next to it goes "<name>.sites": for every draw of that frame, the values on the stack
 * that point into the game's code, nearest first. Most are return addresses, so the list
 * shows which game functions the draw came from; tools/drawsites.py sorts out the rest. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <d3d.h>
#include <stdio.h>
#include <stddef.h>

static IDirect3DDevice7 *g_dev;
static BOOL g_tracing;
static int g_draw;

/* ---- binary frame dump ---- */
static volatile LONG g_dump_request;
static char g_dump_name[64] = "mm2fix.frame";
void d3dtrace_request_dump(const char *name) { snprintf(g_dump_name, sizeof(g_dump_name), "%s", name); InterlockedExchange(&g_dump_request, 1); }
static FILE *g_dump, *g_sites;
static void *g_dumped_tex[2048];
static int g_ndumped_tex, g_dump_draws, g_dump_failed;

static HRESULT (WINAPI *real_BeginScene)(IDirect3DDevice7 *);
static HRESULT (WINAPI *real_EndScene)(IDirect3DDevice7 *);
static HRESULT (WINAPI *real_DrawPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, WORD *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawPrimitiveStrided)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveStrided)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA *, DWORD, WORD *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, WORD *, DWORD, DWORD);

static DWORD rs(IDirect3DDevice7 *d, D3DRENDERSTATETYPE s)
{
    DWORD v = 0xdeadbeef;
    IDirect3DDevice7_GetRenderState(d, s, &v);
    return v;
}

static DWORD tss(IDirect3DDevice7 *d, DWORD stage, D3DTEXTURESTAGESTATETYPE s)
{
    DWORD v = 0xdeadbeef;
    IDirect3DDevice7_GetTextureStageState(d, stage, s, &v);
    return v;
}

static void describe_texture(IDirect3DDevice7 *d, DWORD stage, char *buf, size_t len)
{
    IDirectDrawSurface7 *tex = NULL;
    DDSURFACEDESC2 sd;
    buf[0] = 0;
    if (FAILED(IDirect3DDevice7_GetTexture(d, stage, &tex)) || !tex) { snprintf(buf, len, "none"); return; }
    memset(&sd, 0, sizeof(sd));
    sd.dwSize = sizeof(sd);
    if (SUCCEEDED(IDirectDrawSurface7_GetSurfaceDesc(tex, &sd)))
        snprintf(buf, len, "%lux%lu %lubpp amask=%08lx pfflags=%lx ckey=%s", sd.dwWidth, sd.dwHeight,
                 sd.ddpfPixelFormat.dwRGBBitCount, sd.ddpfPixelFormat.dwRGBAlphaBitMask,
                 sd.ddpfPixelFormat.dwFlags, (sd.dwFlags & DDSD_CKSRCBLT) ? "yes" : "no");
    IDirectDrawSurface7_Release(tex);
}

static void trace_draw(IDirect3DDevice7 *d, const char *call, D3DPRIMITIVETYPE prim, DWORD fvf, DWORD nverts, DWORD nidx)
{
    D3DMATERIAL7 m;
    char t0[120], t1[120];
    if (!g_tracing) return;
    memset(&m, 0, sizeof(m));
    IDirect3DDevice7_GetMaterial(d, &m);
    describe_texture(d, 0, t0, sizeof(t0));
    describe_texture(d, 1, t1, sizeof(t1));
    log_printf("draw %4d %s prim=%d fvf=%lx verts=%lu idx=%lu", g_draw++, call, prim, fvf, nverts, nidx);
    if (g_draw <= 2 || g_draw == 25) { /* matrices for a body part and a wheel */
        static const D3DTRANSFORMSTATETYPE which[] = { D3DTRANSFORMSTATE_PROJECTION, D3DTRANSFORMSTATE_VIEW, D3DTRANSFORMSTATE_WORLD };
        static const char *const names[] = { "proj", "view", "world" };
        int k;
        for (k = 0; k < 3; k++) {
            D3DMATRIX t;
            memset(&t, 0, sizeof(t));
            IDirect3DDevice7_GetTransform(d, which[k], &t);
            log_printf("   %s [%g %g %g %g] [%g %g %g %g] [%g %g %g %g] [%g %g %g %g]", names[k],
                       t._11, t._12, t._13, t._14, t._21, t._22, t._23, t._24,
                       t._31, t._32, t._33, t._34, t._41, t._42, t._43, t._44);
        }
    }
    log_printf("   z: enable=%lu write=%lu func=%lu | blend: enable=%lu src=%lu dst=%lu | atest: enable=%lu ref=%lx func=%lu | ckey=%lu",
               rs(d, D3DRENDERSTATE_ZENABLE), rs(d, D3DRENDERSTATE_ZWRITEENABLE), rs(d, D3DRENDERSTATE_ZFUNC),
               rs(d, D3DRENDERSTATE_ALPHABLENDENABLE), rs(d, D3DRENDERSTATE_SRCBLEND), rs(d, D3DRENDERSTATE_DESTBLEND),
               rs(d, D3DRENDERSTATE_ALPHATESTENABLE), rs(d, D3DRENDERSTATE_ALPHAREF), rs(d, D3DRENDERSTATE_ALPHAFUNC),
               rs(d, D3DRENDERSTATE_COLORKEYENABLE));
    log_printf("   lighting=%lu colorvertex=%lu diffusesrc=%lu cull=%lu fog=%lu tfactor=%08lx | material diffuse=(%.2f %.2f %.2f a=%.2f)",
               rs(d, D3DRENDERSTATE_LIGHTING), rs(d, D3DRENDERSTATE_COLORVERTEX), rs(d, D3DRENDERSTATE_DIFFUSEMATERIALSOURCE),
               rs(d, D3DRENDERSTATE_CULLMODE), rs(d, D3DRENDERSTATE_FOGENABLE), rs(d, D3DRENDERSTATE_TEXTUREFACTOR),
               m.diffuse.r, m.diffuse.g, m.diffuse.b, m.diffuse.a);
    log_printf("   material ambient=(%.2f %.2f %.2f) emissive=(%.2f %.2f %.2f) specular=(%.2f %.2f %.2f p=%.1f) | rs ambient=%08lx specular=%lu normalize=%lu",
               m.ambient.r, m.ambient.g, m.ambient.b, m.emissive.r, m.emissive.g, m.emissive.b,
               m.specular.r, m.specular.g, m.specular.b, m.power,
               rs(d, D3DRENDERSTATE_AMBIENT), rs(d, D3DRENDERSTATE_SPECULARENABLE), rs(d, D3DRENDERSTATE_NORMALIZENORMALS));
    {
        DWORD i;
        for (i = 0; i < 8; i++) {
            BOOL on = FALSE;
            D3DLIGHT7 l;
            if (FAILED(IDirect3DDevice7_GetLightEnable(d, i, &on)) || !on) continue;
            memset(&l, 0, sizeof(l));
            IDirect3DDevice7_GetLight(d, i, &l);
            log_printf("   light %lu: type=%d diffuse=(%.2f %.2f %.2f) ambient=(%.2f %.2f %.2f) dir=(%.2f %.2f %.2f)", i, l.dltType,
                       l.dcvDiffuse.r, l.dcvDiffuse.g, l.dcvDiffuse.b, l.dcvAmbient.r, l.dcvAmbient.g, l.dcvAmbient.b,
                       l.dvDirection.x, l.dvDirection.y, l.dvDirection.z);
        }
    }
    log_printf("   stage0 texcoordindex=%lx texturetransformflags=%lx addressu=%lu addressv=%lu",
               tss(d, 0, D3DTSS_TEXCOORDINDEX), tss(d, 0, D3DTSS_TEXTURETRANSFORMFLAGS),
               tss(d, 0, D3DTSS_ADDRESSU), tss(d, 0, D3DTSS_ADDRESSV));
    log_printf("   stage0: cop=%lu ca1=%lu ca2=%lu aop=%lu aa1=%lu aa2=%lu tex=[%s]",
               tss(d, 0, D3DTSS_COLOROP), tss(d, 0, D3DTSS_COLORARG1), tss(d, 0, D3DTSS_COLORARG2),
               tss(d, 0, D3DTSS_ALPHAOP), tss(d, 0, D3DTSS_ALPHAARG1), tss(d, 0, D3DTSS_ALPHAARG2), t0);
    log_printf("   stage1: cop=%lu ca1=%lu ca2=%lu aop=%lu aa1=%lu aa2=%lu tex=[%s]",
               tss(d, 1, D3DTSS_COLOROP), tss(d, 1, D3DTSS_COLORARG1), tss(d, 1, D3DTSS_COLORARG2),
               tss(d, 1, D3DTSS_ALPHAOP), tss(d, 1, D3DTSS_ALPHAARG1), tss(d, 1, D3DTSS_ALPHAARG2), t1);
}

static DWORD fvf_size(DWORD fvf)
{
    DWORD n = 0;
    switch (fvf & D3DFVF_POSITION_MASK) {
    case D3DFVF_XYZ: n = 12; break;
    case D3DFVF_XYZRHW: n = 16; break;
    default: return 0;
    }
    if (fvf & D3DFVF_NORMAL) n += 12;
    if (fvf & D3DFVF_RESERVED1) n += 4;
    if (fvf & D3DFVF_DIFFUSE) n += 4;
    if (fvf & D3DFVF_SPECULAR) n += 4;
    n += 8 * ((fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT);
    return n;
}

static void put(const void *p, size_t n) { fwrite(p, 1, n, g_dump); }
static void put32(DWORD v) { put(&v, 4); }

/* Texture record, once per surface: "TEX ", id, width, height, bits, four masks, pixels. */
static DWORD dump_texture(IDirect3DDevice7 *d)
{
    IDirectDrawSurface7 *tex = NULL;
    DDSURFACEDESC2 sd;
    int i;
    if (FAILED(IDirect3DDevice7_GetTexture(d, 0, &tex)) || !tex) return 0;
    IDirectDrawSurface7_Release(tex); /* the device keeps its own reference */
    for (i = 0; i < g_ndumped_tex; i++)
        if (g_dumped_tex[i] == tex) return (DWORD)(ULONG_PTR)tex;
    if (g_ndumped_tex == (int)(sizeof(g_dumped_tex) / sizeof(g_dumped_tex[0]))) return 0;
    g_dumped_tex[g_ndumped_tex++] = tex;
    memset(&sd, 0, sizeof(sd));
    sd.dwSize = sizeof(sd);
    if (SUCCEEDED(IDirectDrawSurface7_Lock(tex, NULL, &sd, DDLOCK_READONLY | DDLOCK_WAIT, NULL))) {
        DWORD y, bytes = sd.ddpfPixelFormat.dwRGBBitCount / 8;
        put("TEX ", 4);
        put32((DWORD)(ULONG_PTR)tex); put32(sd.dwWidth); put32(sd.dwHeight); put32(sd.ddpfPixelFormat.dwRGBBitCount);
        put32(sd.ddpfPixelFormat.dwRBitMask); put32(sd.ddpfPixelFormat.dwGBitMask); put32(sd.ddpfPixelFormat.dwBBitMask);
        put32((sd.ddpfPixelFormat.dwFlags & DDPF_ALPHAPIXELS) ? sd.ddpfPixelFormat.dwRGBAlphaBitMask : 0);
        for (y = 0; y < sd.dwHeight; y++) put((BYTE *)sd.lpSurface + y * sd.lPitch, sd.dwWidth * bytes);
        IDirectDrawSurface7_Unlock(tex, NULL);
    } else {
        g_dump_failed++;
    }
    return (DWORD)(ULONG_PTR)tex;
}

/* Draw record: "DRAW", prim, fvf, vertex count, index count, vertex size, texture id,
 * 16 render states, world/view/projection, material (17 floats), 8 light slots of
 * (enabled, type, diffuse rgb, direction xyz), then the vertices and 16-bit indices. */
static void dump_draw(IDirect3DDevice7 *d, D3DPRIMITIVETYPE prim, DWORD fvf, const void *verts, DWORD nverts,
                      const WORD *idx, DWORD nidx)
{
    static const D3DRENDERSTATETYPE states[16] = {
        D3DRENDERSTATE_ZENABLE, D3DRENDERSTATE_ZWRITEENABLE, D3DRENDERSTATE_ALPHABLENDENABLE, D3DRENDERSTATE_SRCBLEND,
        D3DRENDERSTATE_DESTBLEND, D3DRENDERSTATE_ALPHATESTENABLE, D3DRENDERSTATE_ALPHAREF, D3DRENDERSTATE_ALPHAFUNC,
        D3DRENDERSTATE_LIGHTING, D3DRENDERSTATE_CULLMODE, D3DRENDERSTATE_FOGENABLE, D3DRENDERSTATE_COLORKEYENABLE,
        D3DRENDERSTATE_AMBIENT, D3DRENDERSTATE_COLORVERTEX, D3DRENDERSTATE_DIFFUSEMATERIALSOURCE, D3DRENDERSTATE_FOGCOLOR };
    static const D3DTRANSFORMSTATETYPE which[3] = { D3DTRANSFORMSTATE_WORLD, D3DTRANSFORMSTATE_VIEW, D3DTRANSFORMSTATE_PROJECTION };
    D3DMATERIAL7 m;
    DWORD vsize = fvf_size(fvf), texid, i;
    if (!g_dump) return;
    if (g_sites) {
        /* our caller's frame and upwards, to the top of this thread's stack */
        DWORD *sp = (DWORD *)__builtin_frame_address(0), *top = (DWORD *)((NT_TIB *)NtCurrentTeb())->StackBase;
        D3DMATRIX w;
        int found = 0;
        memset(&w, 0, sizeof(w));
        IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_WORLD, &w);
        fprintf(g_sites, "%d %lu %lu %.1f %.1f %.1f %lu %lu %lu :", g_dump_draws, nverts, nidx, (double)w._41, (double)w._42, (double)w._43,
                rs(d, D3DRENDERSTATE_ALPHABLENDENABLE), rs(d, D3DRENDERSTATE_ZWRITEENABLE), rs(d, D3DRENDERSTATE_LIGHTING));
        for (; sp < top && found < 40; sp++)
            if (*sp >= GAME_TEXT_START && *sp < GAME_TEXT_END) { fprintf(g_sites, " %lx", *sp); found++; }
        fprintf(g_sites, "\n");
    }
    if (!vsize || !verts) { g_dump_failed++; nverts = 0; nidx = 0; }
    texid = dump_texture(d);
    put("DRAW", 4);
    put32(prim); put32(fvf); put32(nverts); put32(nidx); put32(vsize); put32(texid);
    for (i = 0; i < 16; i++) put32(rs(d, states[i]));
    for (i = 0; i < 3; i++) {
        D3DMATRIX t;
        memset(&t, 0, sizeof(t));
        IDirect3DDevice7_GetTransform(d, which[i], &t);
        put(&t, 64);
    }
    memset(&m, 0, sizeof(m));
    IDirect3DDevice7_GetMaterial(d, &m);
    put(&m, 68);
    for (i = 0; i < 8; i++) {
        BOOL on = FALSE;
        D3DLIGHT7 l;
        memset(&l, 0, sizeof(l));
        if (SUCCEEDED(IDirect3DDevice7_GetLightEnable(d, i, &on)) && on) IDirect3DDevice7_GetLight(d, i, &l);
        put32(on ? 1 : 0); put32(l.dltType);
        put(&l.dcvDiffuse, 12); put(&l.dvDirection, 12);
    }
    if (nverts) put(verts, nverts * vsize);
    if (nidx) put(idx, nidx * 2);
    g_dump_draws++;
}

static void dump_draw_vb(IDirect3DDevice7 *d, D3DPRIMITIVETYPE prim, IDirect3DVertexBuffer7 *vb, DWORD start, DWORD n,
                         const WORD *idx, DWORD nidx)
{
    D3DVERTEXBUFFERDESC desc;
    void *data = NULL;
    DWORD size = 0;
    if (!g_dump) return;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (vb && SUCCEEDED(IDirect3DVertexBuffer7_GetVertexBufferDesc(vb, &desc)) &&
        SUCCEEDED(IDirect3DVertexBuffer7_Lock(vb, DDLOCK_READONLY | DDLOCK_WAIT, &data, &size)) && data) {
        dump_draw(d, prim, desc.dwFVF, (BYTE *)data + start * fvf_size(desc.dwFVF), n, idx, nidx);
        IDirect3DVertexBuffer7_Unlock(vb);
    } else {
        dump_draw(d, prim, desc.dwFVF, NULL, 0, NULL, 0);
    }
}

static DWORD vb_fvf(IDirect3DVertexBuffer7 *vb)
{
    D3DVERTEXBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    return vb && SUCCEEDED(IDirect3DVertexBuffer7_GetVertexBufferDesc(vb, &desc)) ? desc.dwFVF : 0;
}

static HRESULT WINAPI my_BeginScene(IDirect3DDevice7 *d)
{
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%smm2fix.trace", game_dir());
    if (!g_tracing && DeleteFileA(path)) {
        D3DVIEWPORT7 vp;
        g_tracing = TRUE;
        g_draw = 0;
        memset(&vp, 0, sizeof(vp));
        IDirect3DDevice7_GetViewport(d, &vp);
        log_printf("d3dtrace: frame begin, viewport %lux%lu at %lu,%lu minz=%.3f maxz=%.3f",
                   vp.dwWidth, vp.dwHeight, vp.dwX, vp.dwY, vp.dvMinZ, vp.dvMaxZ);
    }
    if (!g_dump && InterlockedExchange(&g_dump_request, 0)) {
        char out[MAX_PATH];
        D3DVIEWPORT7 vp;
        snprintf(out, sizeof(out), "%s%s", game_dir(), g_dump_name);
        g_dump = fopen(out, "wb");
        if (g_dump) {
            memset(&vp, 0, sizeof(vp));
            IDirect3DDevice7_GetViewport(d, &vp);
            g_ndumped_tex = g_dump_draws = g_dump_failed = 0;
            put("MM2FRAME", 8); put32(1); put32(vp.dwWidth); put32(vp.dwHeight);
            snprintf(out, sizeof(out), "%s%s.sites", game_dir(), g_dump_name);
            g_sites = fopen(out, "w");
        }
    }
    return real_BeginScene(d);
}

static HRESULT WINAPI my_EndScene(IDirect3DDevice7 *d)
{
    if (g_tracing) {
        log_printf("d3dtrace: frame end, %d draws", g_draw);
        g_tracing = FALSE;
    }
    if (g_dump) {
        fclose(g_dump);
        g_dump = NULL;
        if (g_sites) fclose(g_sites);
        g_sites = NULL;
        log_printf("d3dtrace: frame dumped: %d draws, %d textures, %d not readable",
                   g_dump_draws, g_ndumped_tex, g_dump_failed);
    }
    return real_EndScene(d);
}

static HRESULT WINAPI my_DrawPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, DWORD fl)
{ trace_draw(d, "DP", p, fvf, n, 0); dump_draw(d, p, fvf, v, n, NULL, 0); return real_DrawPrimitive(d, p, fvf, v, n, fl); }
static HRESULT WINAPI my_DrawIndexedPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{ trace_draw(d, "DIP", p, fvf, n, ni); dump_draw(d, p, fvf, v, n, ix, ni); return real_DrawIndexedPrimitive(d, p, fvf, v, n, ix, ni, fl); }
static HRESULT WINAPI my_DrawPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, DWORD fl)
{ trace_draw(d, "DPS", p, fvf, n, 0); dump_draw(d, p, 0, NULL, 0, NULL, 0); return real_DrawPrimitiveStrided(d, p, fvf, v, n, fl); }
static HRESULT WINAPI my_DrawIndexedPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{ trace_draw(d, "DIPS", p, fvf, n, ni); dump_draw(d, p, 0, NULL, 0, NULL, 0); return real_DrawIndexedPrimitiveStrided(d, p, fvf, v, n, ix, ni, fl); }
static HRESULT WINAPI my_DrawPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, DWORD fl)
{ trace_draw(d, "DPVB", p, vb_fvf(vb), n, 0); dump_draw_vb(d, p, vb, s, n, NULL, 0); return real_DrawPrimitiveVB(d, p, vb, s, n, fl); }
static HRESULT WINAPI my_DrawIndexedPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{ trace_draw(d, "DIPVB", p, vb_fvf(vb), n, ni); dump_draw_vb(d, p, vb, s, n, ix, ni); return real_DrawIndexedPrimitiveVB(d, p, vb, s, n, ix, ni, fl); }

/* The device does not exist at load time and is recreated on resolution changes, so the
 * watcher thread checks the game's device pointer and hooks each new vtable once. */
static void tick(void)
{
    IDirect3DDevice7 *dev = *(IDirect3DDevice7 **)GAME_LPD3DDEV_ADDR;
    void **vt;
    {
        char path[MAX_PATH];
        snprintf(path, sizeof(path), "%smm2fix.dump", game_dir());
        if (DeleteFileA(path)) d3dtrace_request_dump("mm2fix.frame");
    }
    if (!dev || dev == g_dev) return;
    vt = com_vtable(dev);
    if (!vt) return; /* (a vtable that could not be read: try again at the next tick) */
    g_dev = dev;
#define HOOK(method, mine, real) \
    hook_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, method) / sizeof(void *)), mine, &real);
    HOOK(BeginScene, my_BeginScene, real_BeginScene)
    HOOK(EndScene, my_EndScene, real_EndScene)
    HOOK(DrawPrimitive, my_DrawPrimitive, real_DrawPrimitive)
    HOOK(DrawIndexedPrimitive, my_DrawIndexedPrimitive, real_DrawIndexedPrimitive)
    HOOK(DrawPrimitiveStrided, my_DrawPrimitiveStrided, real_DrawPrimitiveStrided)
    HOOK(DrawIndexedPrimitiveStrided, my_DrawIndexedPrimitiveStrided, real_DrawIndexedPrimitiveStrided)
    HOOK(DrawPrimitiveVB, my_DrawPrimitiveVB, real_DrawPrimitiveVB)
    HOOK(DrawIndexedPrimitiveVB, my_DrawIndexedPrimitiveVB, real_DrawIndexedPrimitiveVB)
#undef HOOK
    log_printf("d3dtrace: hooked Direct3D device %p (vtable %p)", (void *)dev, (void *)vt);
}

/* Off by default since research 63: a diagnostic, and every draw call of the game passed
 * through its hooks in every player's game. [d3dtrace] Enabled=1 for scripts/ctl.sh trace
 * and dump, scripts/sites.sh and module where. */
const mm2_module mod_d3dtrace = { "d3dtrace", 0, NULL, tick };
