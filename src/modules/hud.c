/* hud: scale the in-race HUD with the resolution.
 *
 * The game copies its HUD (digits, damage meter, map frame) onto the finished frame as
 * bitmaps of fixed pixel size through DirectDraw, so at 1080p and above they shrink to a
 * corner. This module intercepts those copies to the render surface and enlarges them by
 * (frame height / 480) x [hud] SizePercent, keeping each one attached to the screen edge or centre it was
 * placed against. Off by default until it has been checked on every HUD element.
 * [hud] Log=1 lists the copies of one frame when "mm2fix.trace" is requested. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <ddraw.h>
#include <stddef.h>
#include <stdio.h>

static HRESULT (WINAPI *real_Blt)(IDirectDrawSurface7 *, RECT *, IDirectDrawSurface7 *, RECT *, DWORD, DDBLTFX *);
static HRESULT (WINAPI *real_BltFast)(IDirectDrawSurface7 *, DWORD, DWORD, IDirectDrawSurface7 *, RECT *, DWORD);
static IDirectDrawSurface7 *g_hooked;
static int g_log, g_logged, g_enabled_scale, g_percent;

static int frame_size(IDirectDrawSurface7 *s, int *w, int *h)
{
    DDSURFACEDESC2 d;
    d.dwSize = sizeof(d);
    if (FAILED(IDirectDrawSurface7_GetSurfaceDesc(s, &d))) return 0;
    *w = (int)d.dwWidth;
    *h = (int)d.dwHeight;
    return 1;
}

/* Where a scaled span goes: spans in the outer thirds keep their (scaled) distance to
 * that edge, spans in the middle third keep their (scaled) distance to the middle. */
static void place(int pos, int len, int total, double s, int *out_pos, int *out_len)
{
    int nlen = (int)(len * s + 0.5), centre = pos + len / 2;
    if (centre < total / 3) *out_pos = (int)(pos * s + 0.5);
    else if (centre > total * 2 / 3) *out_pos = total - (int)((total - pos - len) * s + 0.5) - nlen;
    else *out_pos = total / 2 + (int)((pos - total / 2) * s + (pos < total / 2 ? -0.5 : 0.5)); /* a row of digits spreads from the middle */
    *out_len = nlen;
}

static HRESULT WINAPI my_BltFast(IDirectDrawSurface7 *dst, DWORD x, DWORD y, IDirectDrawSurface7 *src, RECT *sr, DWORD flags)
{
    int fw, fh;
    if (dst == *(IDirectDrawSurface7 **)GAME_LPDSREND_ADDR && src && sr && frame_size(dst, &fw, &fh)) {
        int w = sr->right - sr->left, h = sr->bottom - sr->top;
        if (g_log && g_logged < 60) {
            g_logged++;
            log_printf("hud: BltFast %dx%d at %lu,%lu flags=%lx on %dx%d", w, h, (unsigned long)x, (unsigned long)y, (unsigned long)flags, fw, fh);
        }
        /* HUD pieces sit along the screen edges. Copies wholly inside the middle of the
         * screen are the pause menu's labels (and messages): leave those where the game
         * puts them, its click areas depend on it. */
        int central = (int)x >= fw / 5 && (int)x + w <= fw * 4 / 5 && (int)y >= fh / 10 && (int)y + h <= fh * 9 / 10;
        if (g_enabled_scale && !central && fh > 480 && w > 0 && h > 0 && w < fw && h < fh) {
            double s = fh / 480.0 * g_percent / 100.0;
            if (s < 1.0) s = 1.0; /* never smaller than the game draws it */
            RECT dr;
            int nx, ny, nw, nh;
            DWORD bf = DDBLT_WAIT;
            place((int)x, w, fw, s, &nx, &nw);
            place((int)y, h, fh, s, &ny, &nh);
            SetRect(&dr, nx, ny, nx + nw, ny + nh);
            if ((flags & 3) == DDBLTFAST_SRCCOLORKEY) bf |= DDBLT_KEYSRC;
            if ((flags & 3) == DDBLTFAST_DESTCOLORKEY) bf |= DDBLT_KEYDEST;
            return real_Blt(dst, &dr, src, sr, bf, NULL);
        }
    }
    return real_BltFast(dst, x, y, src, sr, flags);
}

static HRESULT WINAPI my_Blt(IDirectDrawSurface7 *dst, RECT *dr, IDirectDrawSurface7 *src, RECT *sr, DWORD flags, DDBLTFX *fx)
{
    int fw, fh;
    if (g_log && g_logged < 60 && dst == *(IDirectDrawSurface7 **)GAME_LPDSREND_ADDR && frame_size(dst, &fw, &fh)) {
        g_logged++;
        log_printf("hud: Blt dst=%ld,%ld-%ld,%ld src=%ld,%ld-%ld,%ld flags=%lx srcsurf=%p", dr ? dr->left : -1, dr ? dr->top : -1,
                   dr ? dr->right : -1, dr ? dr->bottom : -1, sr ? sr->left : -1, sr ? sr->top : -1, sr ? sr->right : -1,
                   sr ? sr->bottom : -1, (unsigned long)flags, (void *)src);
    }
    return real_Blt(dst, dr, src, sr, flags, fx);
}

static void tick(void)
{
    IDirectDrawSurface7 *rend = *(IDirectDrawSurface7 **)GAME_LPDSREND_ADDR;
    char path[MAX_PATH];
    if (rend && rend != g_hooked) {
        void **vt = (void **)rend->lpVtbl, *prev;
        g_hooked = rend;
        prev = patch_vtable(vt, (int)(offsetof(IDirectDrawSurface7Vtbl, Blt) / sizeof(void *)), my_Blt);
        if (prev) *(void **)&real_Blt = prev;
        prev = patch_vtable(vt, (int)(offsetof(IDirectDrawSurface7Vtbl, BltFast) / sizeof(void *)), my_BltFast);
        if (prev) *(void **)&real_BltFast = prev;
    }
    /* a new log window each time a file "mm2fix.hudlog" appears */
    snprintf(path, sizeof(path), "%smm2fix.hudlog", game_dir());
    if (g_log && DeleteFileA(path)) g_logged = 0;
}

static void init(void)
{
    g_log = cfg_int("hud", "Log", 0);
    g_logged = 60;
    g_enabled_scale = cfg_int("hud", "Scale", 1);
    /* 100 = as large, relative to the screen, as the HUD is at 640x480. The owner found
     * that too big next to modern games; 60 is the default. */
    g_percent = cfg_int("hud", "SizePercent", 60);
    if (g_percent < 10) g_percent = 10;
    if (g_percent > 300) g_percent = 300;
}

const mm2_module mod_hud = { "hud", 0, init, tick };
