/* pad: modern game pads (Xbox One/Series, Steam Input, anything that speaks XInput).
 *
 * The game reads joysticks through DirectInput. Through that interface an XInput pad
 * has both triggers merged into one axis that rests in the middle, so throttle and brake
 * cannot be told apart or pressed together. This module reads the pad through XInput
 * itself and replaces the joystick state the game gets from DirectInput:
 *
 *   X axis   left stick, left/right (steering)
 *   Y axis   left stick, up/down
 *   Z axis   right trigger: centre when released, bottom of the range when fully pressed
 *   Rz axis  left trigger: centre when released, top of the range when fully pressed
 *   Rx, Ry   right stick
 *   POV      d-pad
 *   buttons  1 A, 2 B, 3 X, 4 Y, 5 LB, 6 RB, 7 Back, 8 Start, 9/10 stick clicks
 *
 * In the game: Options > Control, controller "Joystick" (the "Game Pad" type ignores a
 * throttle axis), then Customize Controls: Throttle = right trigger (shows as Joy Z-Axis),
 * Brakes = left trigger (Joy R-Axis). Steering is the X axis by itself.
 * The game's own controller settings and binding screen keep working on top of this.
 * With no XInput pad connected the DirectInput state is left alone, so wheels and old
 * joysticks behave as before.
 *
 * pad_map() is the platform-neutral part; everything else is Win32 plumbing. */
#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0700
#include "../core/mm2fix.h"
#include <dinput.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---- XInput, loaded at run time so a missing DLL costs nothing ---- */
typedef struct {
    WORD buttons;
    BYTE lt, rt;
    SHORT lx, ly, rx, ry;
} xi_gamepad;
typedef struct {
    DWORD packet;
    xi_gamepad pad;
} xi_state;
static DWORD (WINAPI *xi_get_state)(DWORD, xi_state *);

/* ---- the mapping ---- */
typedef struct { LONG lo, hi; } axis_range;
typedef struct {
    axis_range x, y, z, rx, ry, rz;
    int deadzone; /* stick dead zone, in XInput units (0..32767) */
} pad_config;
static pad_config g_cfg;

static LONG stick(SHORT v, int deadzone, axis_range r)
{
    double f = v < 0 ? v / 32768.0 : v / 32767.0, dz = deadzone / 32767.0;
    if (f > -dz && f < dz) f = 0;
    else f = (f < 0 ? f + dz : f - dz) / (1.0 - dz); /* no jump at the edge of the dead zone */
    return (LONG)(r.lo + (f + 1.0) * 0.5 * (r.hi - r.lo));
}

/* Trigger to axis. The game's input code (0x52D610, 0x530970) uses an axis bound to
 * throttle or brake from its centre outward: throttle on Z is the centre (released) down
 * to the bottom of the range (floored), brake on R the centre up to the top. Measured
 * with the controller type Joystick: Z at the bottom 21.9 m/s after 4 s, at 40 % 7.4. */
static LONG trig(BYTE v, axis_range r, int up)
{
    double t = v / 255.0, mid = (r.lo + r.hi) / 2.0, half = (r.hi - r.lo) / 2.0;
    return (LONG)(up ? mid + t * half : mid - t * half);
}

static void pad_map(const xi_gamepad *p, const pad_config *c, DIJOYSTATE2 *out)
{
    static const WORD order[10] = { 0x1000, 0x2000, 0x4000, 0x8000, 0x0100, 0x0200, 0x0020, 0x0010, 0x0040, 0x0080 };
    int i, up = p->buttons & 1, down = p->buttons & 2, left = p->buttons & 4, right = p->buttons & 8;
    memset(out, 0, sizeof(*out));
    out->lX = stick(p->lx, c->deadzone, c->x);
    out->lY = stick((SHORT)(p->ly == -32768 ? 32767 : -p->ly), c->deadzone, c->y); /* DirectInput: up is low */
    out->lZ = trig(p->rt, c->z, 0);
    out->lRz = trig(p->lt, c->rz, 1);
    out->lRx = stick(p->rx, c->deadzone, c->rx);
    out->lRy = stick((SHORT)(p->ry == -32768 ? 32767 : -p->ry), c->deadzone, c->ry);
    for (i = 0; i < 4; i++) out->rgdwPOV[i] = 0xFFFFFFFF;
    if (up) out->rgdwPOV[0] = right ? 4500 : left ? 31500 : 0;
    else if (down) out->rgdwPOV[0] = right ? 13500 : left ? 22500 : 18000;
    else if (right) out->rgdwPOV[0] = 9000;
    else if (left) out->rgdwPOV[0] = 27000;
    for (i = 0; i < 10; i++) out->rgbButtons[i] = (p->buttons & order[i]) ? 0x80 : 0;
}

/* ---- DirectInput plumbing ---- */
static HRESULT (WINAPI *real_DirectInputCreateA)(HINSTANCE, DWORD, IDirectInputA **, IUnknown *);
static HRESULT (WINAPI *real_CreateDevice)(IDirectInputA *, REFGUID, IDirectInputDeviceA **, IUnknown *);
static HRESULT (WINAPI *real_GetDeviceState)(IDirectInputDeviceA *, DWORD, void *);
static HRESULT (WINAPI *real_SetProperty)(IDirectInputDeviceA *, REFGUID, const DIPROPHEADER *);
static int g_announced = -1;
static int g_raw_test;

static HRESULT WINAPI my_GetDeviceState(IDirectInputDeviceA *dev, DWORD size, void *data)
{
    HRESULT hr = real_GetDeviceState(dev, size, data);
    xi_state st;
    DWORD i;
    /* Keyboard and mouse devices can share this vtable; only joystick states have these
     * sizes (the game uses the short form, DIJOYSTATE, which is the start of the long one). */
    if ((size != sizeof(DIJOYSTATE) && size != sizeof(DIJOYSTATE2)) || !data || !xi_get_state) return hr;
    for (i = 0; i < 4; i++) {
        if (xi_get_state(i, &st) == ERROR_SUCCESS) {
            DIJOYSTATE2 full;
            pad_map(&st.pad, &g_cfg, &full);
            if (g_raw_test) {
                /* test hook ([pad] RawTest=1): "mm2fix.padraw" holds X Z R as numbers from -1 to 1 */
                char path[MAX_PATH], buf[64] = { 0 };
                HANDLE f;
                DWORD n;
                snprintf(path, sizeof(path), "%smm2fix.padraw", game_dir());
                f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
                if (f != INVALID_HANDLE_VALUE) {
                    float x, z, r;
                    ReadFile(f, buf, sizeof(buf) - 1, &n, NULL);
                    CloseHandle(f);
                    if (sscanf(buf, "%f %f %f", &x, &z, &r) == 3) {
                        full.lX = (LONG)((g_cfg.x.lo + g_cfg.x.hi) / 2.0 + x * (g_cfg.x.hi - g_cfg.x.lo) / 2.0);
                        full.lZ = (LONG)((g_cfg.z.lo + g_cfg.z.hi) / 2.0 + z * (g_cfg.z.hi - g_cfg.z.lo) / 2.0);
                        full.lRz = (LONG)((g_cfg.rz.lo + g_cfg.rz.hi) / 2.0 + r * (g_cfg.rz.hi - g_cfg.rz.lo) / 2.0);
                    }
                }
            }
            memcpy(data, &full, size);
            if (g_announced != (int)i) { g_announced = (int)i; log_printf("pad: using XInput pad %lu", (unsigned long)i); }
            return DI_OK;
        }
    }
    if (g_announced != -2) { g_announced = -2; log_printf("pad: no XInput pad connected, DirectInput state passed through"); }
    return hr;
}

/* Remember the axis ranges the game asks for, so our values land in the same scale. */
static HRESULT WINAPI my_SetProperty(IDirectInputDeviceA *dev, REFGUID prop, const DIPROPHEADER *h)
{
    if (prop == DIPROP_RANGE && h && h->dwHow == DIPH_BYOFFSET && h->dwSize >= sizeof(DIPROPRANGE)) {
        const DIPROPRANGE *r = (const DIPROPRANGE *)h;
        axis_range v = { r->lMin, r->lMax };
        switch (h->dwObj) {
        case offsetof(DIJOYSTATE2, lX): g_cfg.x = v; break;
        case offsetof(DIJOYSTATE2, lY): g_cfg.y = v; break;
        case offsetof(DIJOYSTATE2, lZ): g_cfg.z = v; break;
        case offsetof(DIJOYSTATE2, lRx): g_cfg.rx = v; break;
        case offsetof(DIJOYSTATE2, lRy): g_cfg.ry = v; break;
        case offsetof(DIJOYSTATE2, lRz): g_cfg.rz = v; break;
        }
        log_printf("pad: game set axis at offset %lu to %ld..%ld", (unsigned long)h->dwObj, (long)r->lMin, (long)r->lMax);
    }
    {
        HRESULT hr = real_SetProperty(dev, prop, h);
        /* The game switches an axis on only if this call succeeds. An XInput pad seen
         * through DirectInput has no Rz axis; we supply one, so say yes. */
        if (FAILED(hr) && prop == DIPROP_RANGE && h && h->dwHow == DIPH_BYOFFSET && xi_get_state &&
            (h->dwObj == offsetof(DIJOYSTATE2, lZ) || h->dwObj == offsetof(DIJOYSTATE2, lRz))) {
            log_printf("pad: device has no axis at offset %lu, providing it", (unsigned long)h->dwObj);
            return DI_OK;
        }
        return hr;
    }
}

static HRESULT WINAPI my_CreateDevice(IDirectInputA *di, REFGUID guid, IDirectInputDeviceA **out, IUnknown *outer)
{
    HRESULT hr = real_CreateDevice(di, guid, out, outer);
    if (SUCCEEDED(hr) && out && *out) {
        void **vt = (void **)(*out)->lpVtbl, *prev;
        prev = patch_vtable(vt, (int)(offsetof(IDirectInputDeviceAVtbl, GetDeviceState) / sizeof(void *)), my_GetDeviceState);
        if (prev) *(void **)&real_GetDeviceState = prev;
        prev = patch_vtable(vt, (int)(offsetof(IDirectInputDeviceAVtbl, SetProperty) / sizeof(void *)), my_SetProperty);
        if (prev) *(void **)&real_SetProperty = prev;
    }
    return hr;
}

static HRESULT WINAPI my_DirectInputCreateA(HINSTANCE inst, DWORD version, IDirectInputA **out, IUnknown *outer)
{
    HRESULT hr = real_DirectInputCreateA(inst, version, out, outer);
    if (SUCCEEDED(hr) && out && *out) {
        void *prev = patch_vtable((void **)(*out)->lpVtbl,
                                  (int)(offsetof(IDirectInputAVtbl, CreateDevice) / sizeof(void *)), my_CreateDevice);
        if (prev) *(void **)&real_CreateDevice = prev;
    }
    return hr;
}

static void init(void)
{
    static const char *dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    static const axis_range full = { 0, 65535 };
    int i;
    g_cfg.x = g_cfg.y = g_cfg.z = g_cfg.rx = g_cfg.ry = g_cfg.rz = full;
    g_cfg.deadzone = cfg_int("pad", "DeadZone", 4000);
    g_raw_test = cfg_int("pad", "RawTest", 0);
    for (i = 0; i < 3 && !xi_get_state; i++) {
        HMODULE m = LoadLibraryA(dlls[i]);
        if (m) {
            *(void **)&xi_get_state = (void *)GetProcAddress(m, "XInputGetState");
            if (xi_get_state) log_printf("pad: XInput from %s", dlls[i]);
        }
    }
    if (!xi_get_state) { log_printf("pad: no XInput library found, module idle"); return; }
    *(void **)&real_DirectInputCreateA = patch_import("DINPUT.dll", "DirectInputCreateA", my_DirectInputCreateA);
    if (!real_DirectInputCreateA) log_printf("pad: DirectInputCreateA import not found");
}

const mm2_module mod_pad = { "pad", 1, init, NULL };
