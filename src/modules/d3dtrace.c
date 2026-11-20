/* d3dtrace: on request, write one frame's draw calls with the render state each was
 * drawn under. Request a frame by creating the file "mm2fix.trace" in the game folder;
 * the file is deleted when the trace starts. A diagnostic, off unless asked for. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <d3d.h>
#include <stdio.h>
#include <stddef.h>

static IDirect3DDevice7 *g_dev;
static BOOL g_tracing;
static int g_draw;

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
    return real_BeginScene(d);
}

static HRESULT WINAPI my_EndScene(IDirect3DDevice7 *d)
{
    if (g_tracing) {
        log_printf("d3dtrace: frame end, %d draws", g_draw);
        g_tracing = FALSE;
    }
    return real_EndScene(d);
}

static HRESULT WINAPI my_DrawPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, DWORD fl)
{ trace_draw(d, "DP", p, fvf, n, 0); return real_DrawPrimitive(d, p, fvf, v, n, fl); }
static HRESULT WINAPI my_DrawIndexedPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{ trace_draw(d, "DIP", p, fvf, n, ni); return real_DrawIndexedPrimitive(d, p, fvf, v, n, ix, ni, fl); }
static HRESULT WINAPI my_DrawPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, DWORD fl)
{ trace_draw(d, "DPS", p, fvf, n, 0); return real_DrawPrimitiveStrided(d, p, fvf, v, n, fl); }
static HRESULT WINAPI my_DrawIndexedPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{ trace_draw(d, "DIPS", p, fvf, n, ni); return real_DrawIndexedPrimitiveStrided(d, p, fvf, v, n, ix, ni, fl); }
static HRESULT WINAPI my_DrawPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, DWORD fl)
{ trace_draw(d, "DPVB", p, vb_fvf(vb), n, 0); return real_DrawPrimitiveVB(d, p, vb, s, n, fl); }
static HRESULT WINAPI my_DrawIndexedPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{ trace_draw(d, "DIPVB", p, vb_fvf(vb), n, ni); return real_DrawIndexedPrimitiveVB(d, p, vb, s, n, ix, ni, fl); }

/* The device does not exist at load time and is recreated on resolution changes, so the
 * watcher thread checks the game's device pointer and hooks each new vtable once. */
static void tick(void)
{
    IDirect3DDevice7 *dev = *(IDirect3DDevice7 **)GAME_LPD3DDEV_ADDR;
    void **vt;
    void *prev;
    if (!dev || dev == g_dev) return;
    g_dev = dev;
    vt = (void **)dev->lpVtbl;
#define HOOK(method, mine, real) \
    prev = patch_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, method) / sizeof(void *)), mine); \
    if (prev) *(void **)&real = prev;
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

const mm2_module mod_d3dtrace = { "d3dtrace", 1, NULL, tick };
