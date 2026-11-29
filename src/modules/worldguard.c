/* worldguard: leave out the draws whose world matrix is broken (research 111).
 *
 * In a police chase the game gave a police car's wheels world matrices of NaN or 10^36 (the
 * car's body was placed as it should be); every such wheel was drawn as a sheet across the
 * picture, changing from frame to frame: heavy flicker, in our renderer and in the game's own
 * (the owner, 2026-11-29). This module follows the world matrix the game sets (SetTransform,
 * MultiplyTransform) and, while it is broken (worldguard.h), lets no draw of untransformed
 * vertices through: they would land nowhere sensible. A draw of the game's screen-space
 * vertices does not use the world matrix and goes through.
 *
 * It sits last in the module table, so its hooks are installed last and called first: neither
 * our renderer nor the trace sees a draw it leaves out. The log says how many it left out.
 * Why the game's wheels break is not known (research 111: open).
 *
 * [worldguard] Guard=0 lets the broken draws through (to see the fault); TestBreak=n (a test
 * switch, off) breaks every n-th world matrix the game sets, the way the wheels' were. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "worldguard.h"
#include <d3d.h>
#include <stddef.h>
#include <stdio.h>

static IDirect3DDevice7 *g_dev;
static int g_guard = 1, g_test_break;
static volatile LONG g_broken = 0;          /* the world matrix now set is broken */
static volatile LONG g_left_out, g_matrices_broken, g_sets;
static DWORD g_last_report;

static HRESULT (WINAPI *real_SetTransform)(IDirect3DDevice7 *, D3DTRANSFORMSTATETYPE, D3DMATRIX *);
static HRESULT (WINAPI *real_MultiplyTransform)(IDirect3DDevice7 *, D3DTRANSFORMSTATETYPE, D3DMATRIX *);
static HRESULT (WINAPI *real_DrawPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, WORD *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawPrimitiveStrided)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveStrided)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA *, DWORD, WORD *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, WORD *, DWORD, DWORD);

/* The first few broken matrices: where in the game they came from (the return addresses in
 * the exe on the stack: research 111 looks for the code that builds them) and what they hold. */
static void tell_where(const D3DMATRIX *m)
{
    static volatile LONG told;
    void *frames[24];
    char line[400];
    const float *f = (const float *)m;
    USHORT n, i;
    int at;
    if (InterlockedIncrement(&told) > 4) return;
    n = RtlCaptureStackBackTrace(1, 24, frames, NULL);
    at = snprintf(line, sizeof(line), "worldguard: a broken world matrix set from");
    for (i = 0; i < n && at > 0 && at < (int)sizeof(line) - 12; i++)
        if ((ULONG_PTR)frames[i] >= 0x401000 && (ULONG_PTR)frames[i] < GAME_TEXT_END) at += snprintf(line + at, sizeof(line) - (size_t)at, " %08lx", (unsigned long)(ULONG_PTR)frames[i]);
    log_printf("%s", line);
    log_printf("worldguard:   it held %g %g %g / %g %g %g / %g %g %g / %g %g %g", (double)f[0], (double)f[1], (double)f[2], (double)f[4], (double)f[5], (double)f[6],
               (double)f[8], (double)f[9], (double)f[10], (double)f[12], (double)f[13], (double)f[14]);
}

static void note(const D3DMATRIX *m)
{
    int bad = m && !world_sane((const float *)m);
    InterlockedExchange(&g_broken, bad);
    if (bad) { InterlockedIncrement(&g_matrices_broken); if (!g_test_break) tell_where(m); }
}

static HRESULT WINAPI my_SetTransform(IDirect3DDevice7 *d, D3DTRANSFORMSTATETYPE which, D3DMATRIX *m)
{
    if (which == D3DTRANSFORMSTATE_WORLD && m) {
        if (g_test_break > 0 && InterlockedIncrement(&g_sets) % g_test_break == 0) {
            static D3DMATRIX broken; /* (the game's thread only) */
            world_broken((const float *)m, (float *)&broken);
            m = &broken;
        }
        note(m);
    }
    return real_SetTransform(d, which, m);
}

static HRESULT WINAPI my_MultiplyTransform(IDirect3DDevice7 *d, D3DTRANSFORMSTATETYPE which, D3DMATRIX *m)
{
    HRESULT hr = real_MultiplyTransform(d, which, m);
    if (which == D3DTRANSFORMSTATE_WORLD) {
        D3DMATRIX now;
        if (SUCCEEDED(IDirect3DDevice7_GetTransform(d, which, &now))) note(&now);
    }
    return hr;
}

/* the draw is left out: untransformed vertices while the world matrix is broken */
static int leave_out(DWORD fvf)
{
    if (!g_guard || !g_broken || (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW) return 0;
    InterlockedIncrement(&g_left_out);
    return 1;
}
static DWORD vb_fvf(IDirect3DVertexBuffer7 *vb)
{
    D3DVERTEXBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    return vb && SUCCEEDED(IDirect3DVertexBuffer7_GetVertexBufferDesc(vb, &desc)) ? desc.dwFVF : 0;
}

static HRESULT WINAPI my_DrawPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, DWORD f)
{ return leave_out(fvf) ? D3D_OK : real_DrawPrimitive(d, p, fvf, v, n, f); }
static HRESULT WINAPI my_DrawIndexedPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, WORD *i, DWORD ni, DWORD f)
{ return leave_out(fvf) ? D3D_OK : real_DrawIndexedPrimitive(d, p, fvf, v, n, i, ni, f); }
static HRESULT WINAPI my_DrawPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *s, DWORD n, DWORD f)
{ return leave_out(fvf) ? D3D_OK : real_DrawPrimitiveStrided(d, p, fvf, s, n, f); }
static HRESULT WINAPI my_DrawIndexedPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *s, DWORD n, WORD *i, DWORD ni, DWORD f)
{ return leave_out(fvf) ? D3D_OK : real_DrawIndexedPrimitiveStrided(d, p, fvf, s, n, i, ni, f); }
static HRESULT WINAPI my_DrawPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, DWORD f)
{ return g_broken && leave_out(vb_fvf(vb)) ? D3D_OK : real_DrawPrimitiveVB(d, p, vb, s, n, f); }
static HRESULT WINAPI my_DrawIndexedPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, WORD *i, DWORD ni, DWORD f)
{ return g_broken && leave_out(vb_fvf(vb)) ? D3D_OK : real_DrawIndexedPrimitiveVB(d, p, vb, s, n, i, ni, f); }

static void tick(void)
{
    IDirect3DDevice7 *dev = *(IDirect3DDevice7 **)GAME_LPD3DDEV_ADDR;
    DWORD now = GetTickCount();
    if (dev && dev != g_dev) {
        void **vt = com_vtable(dev);
        if (vt) {
            g_dev = dev;
#define HOOK(method, mine, real) hook_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, method) / sizeof(void *)), mine, &real);
            HOOK(SetTransform, my_SetTransform, real_SetTransform)
            HOOK(MultiplyTransform, my_MultiplyTransform, real_MultiplyTransform)
            HOOK(DrawPrimitive, my_DrawPrimitive, real_DrawPrimitive)
            HOOK(DrawIndexedPrimitive, my_DrawIndexedPrimitive, real_DrawIndexedPrimitive)
            HOOK(DrawPrimitiveStrided, my_DrawPrimitiveStrided, real_DrawPrimitiveStrided)
            HOOK(DrawIndexedPrimitiveStrided, my_DrawIndexedPrimitiveStrided, real_DrawIndexedPrimitiveStrided)
            HOOK(DrawPrimitiveVB, my_DrawPrimitiveVB, real_DrawPrimitiveVB)
            HOOK(DrawIndexedPrimitiveVB, my_DrawIndexedPrimitiveVB, real_DrawIndexedPrimitiveVB)
#undef HOOK
        }
    }
    if (now - g_last_report >= 10000 && g_matrices_broken) {
        g_last_report = now;
        log_printf("worldguard: broken world matrices from the game so far %ld, draws left out %ld%s", (long)g_matrices_broken, (long)g_left_out,
                   g_guard ? "" : " (Guard=0: let through)");
    }
}

static void init(void)
{
    g_guard = cfg_int("worldguard", "Guard", 1);
    g_test_break = cfg_int("worldguard", "TestBreak", 0);
    if (g_test_break > 0) log_printf("worldguard: TEST SWITCH ON: every %d-th world matrix the game sets is broken on purpose", g_test_break);
    log_printf("worldguard: draws with a broken world matrix %s", g_guard ? "left out" : "let through (Guard=0)");
}

const mm2_module mod_worldguard = { "worldguard", 1, init, tick };
