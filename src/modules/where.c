/* where: show the camera's position in the picture, and mark places.
 *
 * A diagnostic for reporting where something looks wrong. The position (world x, y, z and
 * the compass direction of the view) is written at the top of the picture every frame.
 * F9, or an empty file "mm2fix.mark" in the game folder, marks the place: the position goes
 * to mm2fix.log and the frame's complete draw stream to "mm2fix.markN.frame" (module
 * d3dtrace), so the place can be examined later without driving there again.
 *
 * The text is drawn with GDI on the game's render surface after the 3D scene, so it shows
 * with the game's own renderer and, through the 2D layer, with ours (module vkr). */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <ddraw.h>
#include <d3d.h>
#include <stddef.h>
#include <math.h>
#include <stdio.h>

static HRESULT (WINAPI *real_EndScene)(IDirect3DDevice7 *);
static IDirect3DDevice7 *g_dev;
static HFONT g_font; static int g_font_h;
static volatile LONG g_marks, g_flash;
static int g_key_was_down;

static HRESULT WINAPI my_EndScene(IDirect3DDevice7 *d)
{
    HRESULT hr = real_EndScene(d);
    IDirectDrawSurface7 *rend = *(IDirectDrawSurface7 **)GAME_LPDSREND_ADDR;
    DDSURFACEDESC2 sd;
    HDC dc;
    float pos[3], fwd[2];
    char text[128];
    int n, h;
    if (!rend) return hr;
    memset(&sd, 0, sizeof(sd)); sd.dwSize = sizeof(sd);
    if (FAILED(IDirectDrawSurface7_GetSurfaceDesc(rend, &sd)) || sd.dwHeight < 200) return hr;
    telemetry_camera(pos, fwd);
    n = snprintf(text, sizeof(text), " x %.0f  y %.0f  z %.0f  dir %.0f  marks %ld%s ", (double)pos[0], (double)pos[1], (double)pos[2],
                 fmod(atan2((double)fwd[0], (double)fwd[1]) * 57.29578 + 360.0, 360.0), g_marks, g_flash > 0 ? "  MARKED" : "");
    if (g_flash > 0) InterlockedDecrement(&g_flash);
    h = (int)sd.dwHeight / 30;
    if (!g_font || g_font_h != h) {
        if (g_font) DeleteObject(g_font);
        /* not smoothed: smoothed edges would mix with whatever lies behind */
        g_font = CreateFontA(-h, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, "Courier New");
        g_font_h = h;
    }
    if (SUCCEEDED(IDirectDrawSurface7_GetDC(rend, &dc))) {
        HGDIOBJ old = g_font ? SelectObject(dc, g_font) : NULL;
        SIZE sz = { 0, 0 };
        SetBkMode(dc, OPAQUE);
        SetBkColor(dc, RGB(0, 0, 0));
        SetTextColor(dc, g_flash > 0 ? RGB(255, 64, 64) : RGB(255, 255, 0));
        GetTextExtentPoint32A(dc, text, n, &sz);
        TextOutA(dc, ((int)sd.dwWidth - sz.cx) / 2, h / 2, text, n);
        if (old) SelectObject(dc, old);
        IDirectDrawSurface7_ReleaseDC(rend, dc);
    }
    return hr;
}

static void tick(void)
{
    IDirect3DDevice7 *dev = *(IDirect3DDevice7 **)GAME_LPD3DDEV_ADDR;
    char path[MAX_PATH];
    int down = (GetAsyncKeyState(VK_F11) & 0x8000) != 0, mark = down && !g_key_was_down;
    g_key_was_down = down;
    if (dev && dev != g_dev) {
        void *prev = patch_vtable((void **)dev->lpVtbl, (int)(offsetof(IDirect3DDevice7Vtbl, EndScene) / sizeof(void *)), my_EndScene);
        g_dev = dev;
        if (prev) *(void **)&real_EndScene = prev;
    }
    snprintf(path, sizeof(path), "%smm2fix.mark", game_dir());
    if (DeleteFileA(path)) mark = 1;
    if (mark && g_dev) {
        float pos[3], fwd[2];
        char name[64];
        LONG no = InterlockedIncrement(&g_marks);
        telemetry_camera(pos, fwd);
        snprintf(name, sizeof(name), "mm2fix.mark%ld.frame", no);
        log_printf("where: mark %ld at x %.1f y %.1f z %.1f, looking %.0f degrees (0 = +z, 90 = +x); draw stream in %s", no,
                   (double)pos[0], (double)pos[1], (double)pos[2], fmod(atan2((double)fwd[0], (double)fwd[1]) * 57.29578 + 360.0, 360.0), name);
        d3dtrace_request_dump(name);
        InterlockedExchange(&g_flash, 90);
    }
}

static void init(void) {}

const mm2_module mod_where = { "where", 0, init, tick };
