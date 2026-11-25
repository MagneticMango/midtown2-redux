/* hud: scale the in-race HUD with the resolution.
 *
 * The game copies its HUD (digits, damage meter, map frame) onto the finished frame as
 * bitmaps of fixed pixel size through DirectDraw, so at 1080p and above they shrink to a
 * corner. This module intercepts those copies to the render surface and enlarges them by
 * (frame height / 480) x [hud] SizePercent, keeping each one attached to the screen edge or centre it was
 * placed against. Off in the code, on in the shipped settings.
 * [hud] Log=1 lists the copies of one frame when "mm2fix.trace" is requested. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "placement.h"
#include <ddraw.h>
#include <stddef.h>
#include <stdio.h>

static HRESULT (WINAPI *real_Blt)(IDirectDrawSurface7 *, RECT *, IDirectDrawSurface7 *, RECT *, DWORD, DDBLTFX *);
static HRESULT (WINAPI *real_BltFast)(IDirectDrawSurface7 *, DWORD, DWORD, IDirectDrawSurface7 *, RECT *, DWORD);
static IDirectDrawSurface7 *g_hooked;
static int g_log, g_logged, g_enabled_scale, g_percent;
static hud_frames g_frames; /* wide pieces seen in this frame and the last: a menu over the race */

static int frame_size(IDirectDrawSurface7 *s, int *w, int *h)
{
    DDSURFACEDESC2 d;
    d.dwSize = sizeof(d);
    if (FAILED(IDirectDrawSurface7_GetSurfaceDesc(s, &d))) return 0;
    *w = (int)d.dwWidth;
    *h = (int)d.dwHeight;
    return 1;
}

static HRESULT WINAPI my_BltFast(IDirectDrawSurface7 *dst, DWORD x, DWORD y, IDirectDrawSurface7 *src, RECT *sr, DWORD flags)
{
    int fw, fh;
    if (dst == *(IDirectDrawSurface7 **)GAME_LPDSREND_ADDR && src && sr && frame_size(dst, &fw, &fh)) {
        int w = sr->right - sr->left, h = sr->bottom - sr->top;
        /* HUD pieces sit along the screen edges; what is wholly in the middle stays, and so does everything while a menu is up. */
        /* a new frame: the scene before these copies was another one (module telemetry counts
         * them; the modules' ticks come from a thread of their own and say nothing about frames) */
        static LONG scene;
        LONG now = telemetry_frames();
        int enlarge;
        if (now != scene) { scene = now; hud_next_frame(&g_frames); }
        enlarge = hud_enlarge(&g_frames, (int)x, (int)y, w, h, fw, fh) && g_enabled_scale;
        if (g_log && g_logged < 60) {
            g_logged++;
            log_printf("hud: BltFast %dx%d at %lu,%lu flags=%lx on %dx%d: %s", w, h, (unsigned long)x, (unsigned long)y, (unsigned long)flags, fw, fh,
                       enlarge ? "enlarged" : "left as it is");
        }
        if (enlarge) {
            double s = hud_scale(fh, g_percent);
            RECT dr;
            int nx, ny, nw, nh;
            DWORD bf = DDBLT_WAIT;
            hud_place((int)x, w, fw, s, &nx, &nw);
            hud_place((int)y, h, fh, s, &ny, &nh);
            /* our renderer shows this frame: the game's copy stays as it is and the piece is
             * enlarged in our picture of the 2D layer (research 73: the stretching copy below cost
             * 15 ms per frame in a race at 2560x1440) */
            if (vkr_hud_piece((int)x, (int)y, w, h, nx, ny, nw, nh)) return real_BltFast(dst, x, y, src, sr, flags);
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
        void **vt = com_vtable(rend);
        if (vt) g_hooked = rend; /* (a vtable that could not be read: try again at the next tick) */
        hook_vtable(vt, (int)(offsetof(IDirectDrawSurface7Vtbl, Blt) / sizeof(void *)), my_Blt, &real_Blt);
        hook_vtable(vt, (int)(offsetof(IDirectDrawSurface7Vtbl, BltFast) / sizeof(void *)), my_BltFast, &real_BltFast);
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
