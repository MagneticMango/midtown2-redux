/* display: run the game in a borderless window at the desktop's resolution and scale
 * what it draws to fill the screen, without ever switching display modes.
 *
 * The game wants a real mode switch for every phase: 640x480 for menus, the chosen
 * resolution for races, picked from a list capped at 1600x1200. Modern systems either
 * refuse the switch or fake it, each in its own way. This module makes the game
 * independent of that:
 *   - races render at the desktop size (or [display] Width/Height), menus at their native
 *     640x480;
 *   - the renderer always takes its windowed path, where each frame is copied from an
 *     off-screen surface to the window;
 *   - that copy is stretched to the window, keeping the picture's aspect ratio;
 *   - the window is borderless and covers the monitor; mode-switch requests are swallowed.
 * Off by default until it has been tested on more than one setup. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <string.h>

static void (__cdecl *real_SetRes)(int, int, int, int, char);
static BOOL (WINAPI *real_MoveWindow)(HWND, int, int, int, int, BOOL);
static int (WINAPI *real_MapWindowPoints)(HWND, HWND, POINT *, UINT);
static LONG (WINAPI *real_ChangeDisplaySettingsA)(DEVMODEA *, DWORD);

static int g_native_w, g_native_h; /* what races render at */
static int g_keep_aspect;

static HWND game_window(void) { return *(HWND *)GAME_HWND_ADDR; }

/* Where the picture sits in the window and how big the game thinks it is; set on every
 * present, used to translate mouse positions back into the game's coordinates. */
static RECT g_dest;
static int g_pic_w = 640, g_pic_h = 480;
static WNDPROC g_real_wndproc;
static HWND g_subclassed;

/* In windowed mode the game takes mouse positions from window messages, in pixels of its
 * own picture. The picture is scaled now, so scale the positions back. */
static LRESULT CALLBACK my_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEWHEEL) {
        int dw = g_dest.right - g_dest.left, dh = g_dest.bottom - g_dest.top;
        if (dw > 0 && dh > 0) {
            int x = ((short)LOWORD(lp) - g_dest.left) * g_pic_w / dw;
            int y = ((short)HIWORD(lp) - g_dest.top) * g_pic_h / dh;
            if (x < 0) x = 0; else if (x >= g_pic_w) x = g_pic_w - 1;
            if (y < 0) y = 0; else if (y >= g_pic_h) y = g_pic_h - 1;
            lp = MAKELPARAM(x, y);
        }
    }
    return CallWindowProcA(g_real_wndproc, hwnd, msg, wp, lp);
}

static int g_display_on;

void display_window_to_picture(POINT *pt, int *pic_w, int *pic_h)
{
    int dw = g_dest.right - g_dest.left, dh = g_dest.bottom - g_dest.top;
    if (g_display_on && dw > 0 && dh > 0) {
        pt->x = (pt->x - g_dest.left) * g_pic_w / dw;
        pt->y = (pt->y - g_dest.top) * g_pic_h / dh;
        *pic_w = g_pic_w;
        *pic_h = g_pic_h;
    } else {
        RECT rc = { 0, 0, 640, 480 };
        HWND hwnd = game_window();
        if (hwnd) GetClientRect(hwnd, &rc);
        *pic_w = rc.right;
        *pic_h = rc.bottom;
    }
}

static void __cdecl my_SetRes(int w, int h, int cdepth, int zdepth, char parse_args)
{
    /* We are entered by a jump from the first instruction of the real function, so our
     * own frame sits where its frame would: saved ebp is the caller's, then the return
     * address. */
    void **frame = __builtin_frame_address(0);
    void *ret = frame[1];
    if (ret == (void *)GAME_SETRES_RET_BEGINPHASE) {
        char is_menu = *((char *)frame[0] + 8);
        vkr_forget_frame(); /* what module vkr last drew belongs to what is being left */
        if (!is_menu) {
            log_printf("display: race asked for %dx%d, rendering at %dx%d", w, h, g_native_w, g_native_h);
            w = g_native_w;
            h = g_native_h;
        } else {
            log_printf("display: menu at %dx%d", w, h);
        }
    } else {
        log_printf("display: SetRes(%d, %d, %d, %d, %d) from %p left as is", w, h, cdepth, zdepth, parse_args, ret);
    }
    *(char *)GAME_IN_WINDOW_ADDR = 1;
    real_SetRes(w, h, cdepth, zdepth, parse_args);
    *(char *)GAME_IN_WINDOW_ADDR = 1; /* the real function may have re-read the switches */
}

/* The loading picture is resized to the resolution the game asked for, which is no
 * longer the one the race gets. Resize it to the real one. */
static void __thiscall my_scale_loading(void *image, int w, int h)
{
    void (__thiscall *real)(void *, int, int) = (void *)GAME_IMAGE_SCALE_FN;
    log_printf("display: loading picture %dx%d -> %dx%d", w, h, g_native_w, g_native_h);
    real(image, g_native_w, g_native_h);
}

static void monitor_rect(HWND hwnd, RECT *out)
{
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
        *out = mi.rcMonitor;
    } else {
        SetRect(out, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    }
}

/* Keep the window borderless and covering its monitor. Called every frame; does nothing
 * once the window is in place. */
static void fit_window(HWND hwnd)
{
    RECT want, have;
    LONG style = GetWindowLongA(hwnd, GWL_STYLE);
    if (g_subclassed != hwnd) {
        g_real_wndproc = (WNDPROC)SetWindowLongA(hwnd, GWL_WNDPROC, (LONG)my_wndproc);
        g_subclassed = hwnd;
    }
    monitor_rect(hwnd, &want);
    GetWindowRect(hwnd, &have);
    if ((style & (WS_CAPTION | WS_THICKFRAME)) == 0 && EqualRect(&want, &have)) return;
    SetWindowLongA(hwnd, GWL_STYLE, (style & ~(WS_OVERLAPPEDWINDOW)) | WS_POPUP | WS_VISIBLE);
    SetWindowPos(hwnd, HWND_TOP, want.left, want.top, want.right - want.left, want.bottom - want.top,
                 SWP_FRAMECHANGED | SWP_NOACTIVATE);
    log_printf("display: window set to borderless %ldx%ld at %ld,%ld", want.right - want.left,
               want.bottom - want.top, want.left, want.top);
}

static BOOL WINAPI my_MoveWindow(HWND hwnd, int x, int y, int w, int h, BOOL repaint)
{
    if (hwnd && hwnd == game_window()) { /* the game sizing its window to the render size */
        fit_window(hwnd);
        return TRUE;
    }
    return real_MoveWindow(hwnd, x, y, w, h, repaint);
}

/* Frame limiter. The scaled copy to the window does not wait for the display the way the
 * game's fullscreen flip does, so without this the game runs as fast as the machine
 * allows (hundreds of frames a second). g_frame_us is the minimum time per frame. */
static LONGLONG g_frame_us;
static LARGE_INTEGER g_qpf, g_next_frame;
static volatile LONG g_waited_us; /* time spent waiting since the perf module last asked */

LONG display_take_limiter_us(void) { return InterlockedExchange(&g_waited_us, 0); }

static void limit_frame(void)
{
    LARGE_INTEGER now, entered;
    LONGLONG step, left_us;
    if (g_frame_us <= 0) return;
    if (!g_qpf.QuadPart) {
        /* Windows sleeps in steps of about 15 ms unless asked for finer ones; Wine already
         * uses 1 ms. Loaded at run time: the game imports winmm, so it is present. */
        HMODULE winmm = LoadLibraryA("winmm.dll");
        UINT (WINAPI *begin_period)(UINT) = winmm ? (void *)GetProcAddress(winmm, "timeBeginPeriod") : NULL;
        if (begin_period) begin_period(1);
        QueryPerformanceFrequency(&g_qpf);
    }
    step = g_frame_us * g_qpf.QuadPart / 1000000;
    QueryPerformanceCounter(&now);
    entered = now;
    if (g_next_frame.QuadPart == 0 || now.QuadPart - g_next_frame.QuadPart > step * 4)
        g_next_frame.QuadPart = now.QuadPart; /* first frame, or we fell far behind: start over */
    for (;;) {
        QueryPerformanceCounter(&now);
        left_us = (g_next_frame.QuadPart - now.QuadPart) * 1000000 / g_qpf.QuadPart;
        if (left_us <= 0) break;
        if (left_us > 2000) Sleep((DWORD)(left_us / 1000 - 1)); else Sleep(0);
    }
    g_next_frame.QuadPart += step;
    InterlockedExchangeAdd(&g_waited_us, (LONG)((now.QuadPart - entered.QuadPart) * 1000000 / g_qpf.QuadPart));
}

/* The game presents a frame with: dest = {0,0,w,h}; MapWindowPoints(hwnd, NULL, &dest, 2);
 * lpdsFront->Blt(&dest, lpdsRend, &src). Replacing the two points with the area of the
 * window the picture should fill turns that copy into a scaled one. */
static int WINAPI my_MapWindowPoints(HWND from, HWND to, POINT *pts, UINT count)
{
    if (from && from == game_window() && to == NULL && count == 2 && pts) {
        RECT client;
        int pw = pts[1].x - pts[0].x, ph = pts[1].y - pts[0].y; /* the picture's size */
        limit_frame();
        fit_window(from);
        GetClientRect(from, &client);
        if (pw > 0 && ph > 0 && client.right > 0 && client.bottom > 0) {
            int dw = client.right, dh = client.bottom;
            if (g_keep_aspect) {
                if (dw * ph > dh * pw) dw = dh * pw / ph; else dh = dw * ph / pw;
            }
            pts[0].x = (client.right - dw) / 2;
            pts[0].y = (client.bottom - dh) / 2;
            pts[1].x = pts[0].x + dw;
            pts[1].y = pts[0].y + dh;
            g_pic_w = pw;
            g_pic_h = ph;
            SetRect(&g_dest, pts[0].x, pts[0].y, pts[1].x, pts[1].y);
        }
    }
    return real_MapWindowPoints(from, to, pts, count);
}

static LONG WINAPI my_ChangeDisplaySettingsA(DEVMODEA *mode, DWORD flags)
{
    (void)flags;
    if (mode) log_printf("display: swallowed a mode switch to %lux%lu", mode->dmPelsWidth, mode->dmPelsHeight);
    return DISP_CHANGE_SUCCESSFUL;
}

static void init(void)
{
    static const BYTE expect[GAME_SETRES_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x8C, 0x00, 0x00, 0x00 };
    if (memcmp((void *)GAME_SETRES_FN, expect, sizeof(expect)) != 0) {
        log_printf("display: unexpected code at %p, module not installed", (void *)GAME_SETRES_FN);
        return;
    }
    g_native_w = cfg_int("display", "Width", 0);
    g_native_h = cfg_int("display", "Height", 0);
    if (g_native_w <= 0 || g_native_h <= 0) {
        g_native_w = GetSystemMetrics(SM_CXSCREEN);
        g_native_h = GetSystemMetrics(SM_CYSCREEN);
    }
    g_display_on = 1;
    g_keep_aspect = cfg_int("display", "KeepAspect", 1);
    {
        BYTE *site = (BYTE *)GAME_LOADSCREEN_SCALE_CALL;
        LONG old_rel = (LONG)(GAME_IMAGE_SCALE_FN - (GAME_LOADSCREEN_SCALE_CALL + 5));
        if (site[0] == 0xE8 && memcmp(site + 1, &old_rel, 4) == 0) {
            LONG rel = (LONG)((DWORD)(void *)my_scale_loading - (GAME_LOADSCREEN_SCALE_CALL + 5));
            patch_bytes(site + 1, &rel, 4);
        } else {
            log_printf("display: unexpected code at %p, loading picture not resized", (void *)site);
        }
    }
    {
        /* [display] MaxFps: -1 (default) = the display's refresh rate, 0 = no limit. */
        int fps = cfg_int("display", "MaxFps", -1);
        if (fps < 0) {
            DEVMODEA dm;
            dm.dmSize = sizeof(dm);
            fps = (EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
                      ? (int)dm.dmDisplayFrequency : 60;
        }
        g_frame_us = fps > 0 ? 1000000 / fps : 0;
        log_printf("display: frame limit %d fps%s", fps, fps ? "" : " (none)");
    }
    *(void **)&real_SetRes = hook_function((void *)GAME_SETRES_FN, my_SetRes, GAME_SETRES_PROLOGUE);
    *(void **)&real_MoveWindow = patch_import("USER32.dll", "MoveWindow", my_MoveWindow);
    *(void **)&real_MapWindowPoints = patch_import("USER32.dll", "MapWindowPoints", my_MapWindowPoints);
    *(void **)&real_ChangeDisplaySettingsA = patch_import("USER32.dll", "ChangeDisplaySettingsA", my_ChangeDisplaySettingsA);
    log_printf("display: races at %dx%d, hooks: SetRes=%p MoveWindow=%p MapWindowPoints=%p ChangeDisplaySettings=%p",
               g_native_w, g_native_h, (void *)real_SetRes, (void *)real_MoveWindow,
               (void *)real_MapWindowPoints, (void *)real_ChangeDisplaySettingsA);
}

const mm2_module mod_display = { "display", 0, init, NULL };
