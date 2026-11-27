/* Part of module vkr (included by vkr.c, which holds what all parts share): the Direct3D state the game sets, remembered. */

/* ---- state ---- */
static D3DMATRIX g_held_view[4]; static int g_nheld;
static void hold_view(D3DMATRIX *v)
{
    const float *a = &v->_11;
    int i, k;
    if (!freeze_active()) { g_nheld = 0; return; }
    for (i = 0; i < g_nheld; i++) {
        const float *b = &g_held_view[i]._11;
        for (k = 0; k < 16 && fabsf(a[k] - b[k]) <= 2e-3f * (1.0f + fabsf(b[k])); k++) {}
        if (k == 16) { *v = g_held_view[i]; return; }
    }
    if (g_nheld < 4) g_held_view[g_nheld++] = *v;
}
static void read_state(IDirect3DDevice7 *d)
{
    DWORD i;
    for (i = 0; i < 256; i++) { s_rs[i] = 0; IDirect3DDevice7_GetRenderState(d, (D3DRENDERSTATETYPE)i, &s_rs[i]); }
    for (i = 0; i < 40; i++) { s_tss0[i] = 0; IDirect3DDevice7_GetTextureStageState(d, 0, (D3DTEXTURESTAGESTATETYPE)i, &s_tss0[i]); }
    for (i = 0; i < 40; i++) { s_tss1[i] = 0; IDirect3DDevice7_GetTextureStageState(d, 1, (D3DTEXTURESTAGESTATETYPE)i, &s_tss1[i]); }
    s_tex0 = NULL;
    if (SUCCEEDED(IDirect3DDevice7_GetTexture(d, 0, &s_tex0)) && s_tex0) IDirectDrawSurface7_Release(s_tex0);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_WORLD, &s_world);
    IDirect3DDevice7_GetTransform(d, D3DTRANSFORMSTATE_VIEW, &s_view); hold_view(&s_view);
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
/* While module freeze holds the game (research 98) its follow camera still eases towards its
 * resting place, by fractions of a millimetre: sub-pixel, but the grass blades and edges then
 * shimmer from one picture to the next. Our copy of each view keeps the one it had when the
 * freeze began, as long as the game's differs from it only that little (a camera switched
 * on purpose differs by far more); the game's own matrix is left as it is. */
static HRESULT WINAPI my_SetTransform(IDirect3DDevice7 *d, D3DTRANSFORMSTATETYPE which, D3DMATRIX *m)
{
    HRESULT hr = real_SetTransform(d, which, m);
    D3DMATRIX *slot = matrix_slot(which);
    if (slot && m) { *slot = *m; if (which == D3DTRANSFORMSTATE_VIEW) hold_view(slot); }
    return hr;
}
static HRESULT WINAPI my_MultiplyTransform(IDirect3DDevice7 *d, D3DTRANSFORMSTATETYPE which, D3DMATRIX *m)
{
    HRESULT hr = real_MultiplyTransform(d, which, m);
    D3DMATRIX *slot = matrix_slot(which);
    if (slot) { IDirect3DDevice7_GetTransform(d, which, slot); if (which == D3DTRANSFORMSTATE_VIEW) hold_view(slot); }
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
