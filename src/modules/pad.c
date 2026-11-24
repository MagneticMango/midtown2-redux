/* pad: modern game pads (Xbox One/Series, Steam Input, anything that speaks XInput).
 *
 * The game reads joysticks through DirectInput. Through that interface an XInput pad
 * has both triggers merged into one axis that rests in the middle, so throttle and brake
 * cannot be told apart or pressed together. This module reads the pad through XInput
 * itself and replaces the joystick state the game gets from DirectInput:
 *
 *   X axis   left stick, left/right (steering)
 *   Y axis   the triggers as one pedal axis: right trigger up, left trigger down
 *   Z axis   right trigger: centre when released, bottom of the range when fully pressed
 *   Rz axis  left trigger: centre when released, top of the range when fully pressed
 *   Rx, Ry   right stick
 *   POV      d-pad
 *   buttons  1 A, 2 B, 3 X, 4 Y, 5 LB, 6 RB, 7 Back, 8 Start, 9/10 stick clicks
 *
 * No set-up is needed: while a pad is connected the module selects the game's controller
 * type "Joystick" ([pad] AutoSetup), whose stock bindings are throttle and brake on the
 * two halves of the Y axis, handbrake, horn, camera and map on buttons 1 to 4 (A, B, X,
 * Y). The "Game Pad" type would ignore an analog throttle. Throttle and Brakes can also
 * be bound to the triggers' own axes in Customize Controls (they show as Joy Z-Axis and
 * Joy R-Axis), which allows both at once.
 * The game's own controller settings and binding screen keep working on top of this.
 * With no XInput pad connected the DirectInput state is left alone, so wheels and old
 * joysticks behave as before.
 *
 * pad_map() is the platform-neutral part; everything else is Win32 plumbing. */
#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0700
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "pad_policy.h"
#include <dinput.h>
#include <d3d.h>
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

/* All connected pads count as one: buttons are OR-ed, each stick and trigger takes the
 * pad that pushes it furthest. Returns how many pads are connected. */
static int read_pads(xi_gamepad *out)
{
    DWORD i;
    int n = 0;
    memset(out, 0, sizeof(*out));
    for (i = 0; i < 4; i++) {
        static unsigned retry_at[4]; /* (asked from two threads: a lost update only costs one more question) */
        xi_state st;
        DWORD now = GetTickCount();
        int there;
        if (!pad_slot_due(now, &retry_at[i])) continue; /* nobody was there a moment ago: asking an empty slot is slow on Windows */
        there = xi_get_state(i, &st) == ERROR_SUCCESS;
        pad_slot_answer(now, &retry_at[i], there);
        if (!there) continue;
        n++;
        out->buttons |= st.pad.buttons;
        if (st.pad.lt > out->lt) out->lt = st.pad.lt;
        if (st.pad.rt > out->rt) out->rt = st.pad.rt;
#define FURTHER(f) if ((st.pad.f < 0 ? -(int)st.pad.f : st.pad.f) > (out->f < 0 ? -(int)out->f : out->f)) out->f = st.pad.f
        FURTHER(lx); FURTHER(ly); FURTHER(rx); FURTHER(ry);
#undef FURTHER
    }
    return n;
}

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
    /* Y carries the triggers as one pedal axis: up (low) is throttle, down is brake. That
     * is what the game's stock Joystick preset binds ("Joy Y-Axis Up" / "Down"), so a pad
     * drives without any binding. Both triggers together cancel out here; a player who
     * wants both at once binds Throttle and Brakes to the triggers' own axes (Z and R). */
    out->lY = (LONG)((c->y.lo + c->y.hi) / 2.0 + ((int)p->lt - (int)p->rt) / 255.0 * (c->y.hi - c->y.lo) / 2.0);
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
static IDirectInputDeviceA *g_joy_dev; /* the device the game set axis ranges on: its joystick */
static HRESULT (WINAPI *real_Poll)(IDirectInputDevice2A *);
static HRESULT (WINAPI *real_Acquire)(IDirectInputDeviceA *);
static int g_replace_wheel;
static int device_is_wheel(IDirectInputDeviceA *dev);
/* The DirectInput device behind the joystick can go away (pad unplugged, or a different
 * pad than the one being held). The game then stops reading it. While any XInput pad is
 * connected we have a state to give, so report success. */
static HRESULT WINAPI my_Poll(IDirectInputDevice2A *dev)
{
    HRESULT hr = real_Poll(dev);
    xi_gamepad p;
    if (FAILED(hr) && (void *)dev == (void *)g_joy_dev && xi_get_state && (g_replace_wheel || !device_is_wheel((IDirectInputDeviceA *)dev)) && read_pads(&p) > 0) return DI_OK;
    return hr;
}

static HRESULT WINAPI my_Acquire(IDirectInputDeviceA *dev)
{
    HRESULT hr = real_Acquire(dev);
    xi_gamepad p;
    if (FAILED(hr) && dev == g_joy_dev && xi_get_state && (g_replace_wheel || !device_is_wheel(dev)) && read_pads(&p) > 0) return DI_OK;
    return hr;
}
static int g_raw_test;

/* Is this DirectInput device a steering wheel? Asked once per device. A wheel is the
 * player's choice of controller: its state is passed through, even with a pad plugged in
 * as well ([pad] ReplaceWheel=1: as before, the pad takes its place). */
static int device_is_wheel(IDirectInputDeviceA *dev)
{
    static struct { IDirectInputDeviceA *dev; int wheel; } known[8];
    static int n;
    DIDEVICEINSTANCEA di;
    int i, wheel = 0;
    for (i = 0; i < n; i++) if (known[i].dev == dev) return known[i].wheel;
    memset(&di, 0, sizeof(di));
    di.dwSize = sizeof(di);
    if (SUCCEEDED(IDirectInputDevice_GetDeviceInfo(dev, &di))) {
        wheel = pad_is_wheel(di.dwDevType);
        log_printf("pad: DirectInput device \"%.60s\" (type %04lx): %s", di.tszProductName, (unsigned long)(di.dwDevType & 0xFFFF),
                   wheel ? (g_replace_wheel ? "a wheel; a pad takes its place (ReplaceWheel=1)" : "a wheel: its own state is used, also with a pad plugged in") : "a pad's state takes its place while one is connected");
    }
    if (n < 8) { known[n].dev = dev; known[n].wheel = wheel; n++; }
    return wheel;
}

static HRESULT WINAPI my_GetDeviceState(IDirectInputDeviceA *dev, DWORD size, void *data)
{
    HRESULT hr = real_GetDeviceState(dev, size, data);
    xi_state st;
    int n;
    /* Keyboard and mouse devices can share this vtable; only joystick states have these
     * sizes (the game uses the short form, DIJOYSTATE, which is the start of the long one). */
    if ((size != sizeof(DIJOYSTATE) && size != sizeof(DIJOYSTATE2)) || !data || !xi_get_state) return hr;
    if (!g_replace_wheel && device_is_wheel(dev)) return hr;
    if (!game_has_focus()) return hr; /* XInput answers whichever window is in front: the pad is ours only while the game is */
    n = read_pads(&st.pad);
    if (n > 0) {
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
        if (g_announced != n) { g_announced = n; log_printf("pad: %d XInput pad(s) connected", n); }
        return DI_OK;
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
        g_joy_dev = dev;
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
        void **vt = (void **)(*out)->lpVtbl;
        hook_vtable(vt, (int)(offsetof(IDirectInputDeviceAVtbl, GetDeviceState) / sizeof(void *)), my_GetDeviceState, &real_GetDeviceState);
        hook_vtable(vt, (int)(offsetof(IDirectInputDeviceAVtbl, SetProperty) / sizeof(void *)), my_SetProperty, &real_SetProperty);
        hook_vtable(vt, (int)(offsetof(IDirectInputDevice2AVtbl, Poll) / sizeof(void *)), my_Poll, &real_Poll);
        hook_vtable(vt, (int)(offsetof(IDirectInputDeviceAVtbl, Acquire) / sizeof(void *)), my_Acquire, &real_Acquire);
    }
    return hr;
}

static HRESULT WINAPI my_DirectInputCreateA(HINSTANCE inst, DWORD version, IDirectInputA **out, IUnknown *outer)
{
    HRESULT hr = real_DirectInputCreateA(inst, version, out, outer);
    if (SUCCEEDED(hr) && out && *out) {
        hook_vtable((void **)(*out)->lpVtbl, (int)(offsetof(IDirectInputAVtbl, CreateDevice) / sizeof(void *)), my_CreateDevice, &real_CreateDevice);
    }
    return hr;
}

/* ---- menus with the pad ----
 * Front-end menus are mouse menus: the left stick moves the pointer, A clicks, the d-pad
 * sends arrow keys (lists), B sends Escape. In a race Start sends Escape (the in-race
 * menu), the d-pad sends arrow keys and A sends Enter, which is how that menu is used
 * from the keyboard. Input is injected with SendInput, the same path as a real mouse
 * and keyboard. */
static int g_in_menu = 1, g_menu_pad, g_pointer_speed;
static void (__cdecl *real_BeginPhase)(char);

static int g_auto_setup;
static void (__thiscall *real_SetControllerType)(void *, int);

/* With a pad connected, whatever controller type the game is about to select becomes
 * Joystick (unless it already is Joystick or Steering Wheel), at the one place where the
 * game sets its input up for a type. */
static void __thiscall my_SetControllerType(void *input, int type)
{
    xi_gamepad p;
    if (g_auto_setup && type != 2 && type != 4 && xi_get_state && read_pads(&p) > 0) {
        log_printf("pad: controller type %d -> 2 (Joystick), a pad is connected", type);
        type = 2;
    }
    real_SetControllerType(input, type);
}

static void __cdecl my_BeginPhase(char is_menu)
{
    g_in_menu = is_menu != 0;
    real_BeginPhase(is_menu);
}

static void tap_key(WORD scan, int extended)
{
    INPUT in;
    memset(&in, 0, sizeof(in));
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = scan;
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (extended ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &in, sizeof(in));
    Sleep(50);
    in.ki.dwFlags |= KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof(in));
}

static void mouse_event_now(DWORD flags, LONG dx, LONG dy)
{
    INPUT in;
    memset(&in, 0, sizeof(in));
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = flags;
    in.mi.dx = dx;
    in.mi.dy = dy;
    SendInput(1, &in, sizeof(in));
}

/* The pointer the pad moves is not always visible (a nested compositor shows the host's
 * pointer, not ours), so draw one ourselves while the pad was the last thing to move it. */
static volatile LONG g_pad_ptr_x = -1, g_pad_ptr_y = -1; /* screen position the pad last set */

static void draw_pad_cursor(void *device)
{
    IDirect3DDevice7 *d = device;
    HWND hwnd = *(HWND *)GAME_HWND_ADDR;
    POINT pt, cl;
    int pw, ph, i, layer;
    float k, x, y;
    DWORD z, cull, blend, light, fog, atest, clip;
    D3DVIEWPORT7 vp, old_vp;
    IDirectDrawSurface7 *tex = NULL;
    static const float shape[2][3][2] = {
        { { 0, 0 }, { 0, 19 }, { 13.5f, 13.5f } },      /* black outline */
        { { 1.5f, 3.5f }, { 1.5f, 15.5f }, { 10, 12 } }, /* white inside */
    };
    if (!g_in_menu || !hwnd || g_pad_ptr_x < 0) return;
    if (!GetCursorPos(&pt) || pt.x != g_pad_ptr_x || pt.y != g_pad_ptr_y) return; /* the mouse took over */
    cl = pt;
    ScreenToClient(hwnd, &cl);
    display_window_to_picture(&cl, &pw, &ph);
    k = ph / 480.0f;
    x = (float)cl.x;
    y = (float)cl.y;
    IDirect3DDevice7_GetRenderState(d, D3DRENDERSTATE_ZENABLE, &z);
    IDirect3DDevice7_GetRenderState(d, D3DRENDERSTATE_CULLMODE, &cull);
    IDirect3DDevice7_GetRenderState(d, D3DRENDERSTATE_ALPHABLENDENABLE, &blend);
    IDirect3DDevice7_GetRenderState(d, D3DRENDERSTATE_LIGHTING, &light);
    IDirect3DDevice7_GetRenderState(d, D3DRENDERSTATE_FOGENABLE, &fog);
    IDirect3DDevice7_GetRenderState(d, D3DRENDERSTATE_ALPHATESTENABLE, &atest);
    /* The menu leaves a small viewport set; without this the arrow is clipped to it. */
    IDirect3DDevice7_GetViewport(d, &old_vp);
    vp = old_vp;
    vp.dwX = vp.dwY = 0;
    vp.dwWidth = (DWORD)pw;
    vp.dwHeight = (DWORD)ph;
    IDirect3DDevice7_SetViewport(d, &vp);
    IDirect3DDevice7_GetRenderState(d, D3DRENDERSTATE_CLIPPING, &clip);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_CLIPPING, 1);
    IDirect3DDevice7_GetTexture(d, 0, &tex);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_ZENABLE, 0);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_ALPHABLENDENABLE, 0);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_LIGHTING, 0);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_FOGENABLE, 0);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_ALPHATESTENABLE, 0);
    IDirect3DDevice7_SetTexture(d, 0, NULL);
    for (layer = 0; layer < 2; layer++) {
        struct { float x, y, z, rhw; DWORD color; } v[3];
        for (i = 0; i < 3; i++) {
            v[i].x = x + shape[layer][i][0] * k;
            v[i].y = y + shape[layer][i][1] * k;
            v[i].z = 0;
            v[i].rhw = 1;
            v[i].color = layer ? 0xFFFFFFFF : 0xFF000000;
        }
        IDirect3DDevice7_DrawPrimitive(d, D3DPT_TRIANGLELIST, D3DFVF_XYZRHW | D3DFVF_DIFFUSE, v, 3, 0);
    }
    IDirect3DDevice7_SetViewport(d, &old_vp);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_CLIPPING, clip);
    IDirect3DDevice7_SetTexture(d, 0, tex);
    if (tex) IDirectDrawSurface7_Release(tex);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_ZENABLE, z);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_CULLMODE, cull);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_ALPHABLENDENABLE, blend);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_LIGHTING, light);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_FOGENABLE, fog);
    IDirect3DDevice7_SetRenderState(d, D3DRENDERSTATE_ALPHATESTENABLE, atest);
}

static DWORD WINAPI menu_thread(void *unused)
{
    WORD prev = 0;
    double carry_x = 0, carry_y = 0;
    (void)unused;
    for (;;) {
        xi_state st;
        HWND hwnd = *(HWND *)GAME_HWND_ADDR;
        WORD b, pressed, released;
        int found;
        Sleep(8);
        found = read_pads(&st.pad) > 0;
        if (!found || !hwnd || GetForegroundWindow() != hwnd) { prev = 0; continue; }
        b = st.pad.buttons;
        pressed = b & ~prev;
        released = prev & ~b;
        prev = b;
        if (pressed & 0x0001) tap_key(0x48, 1); /* d-pad: arrow keys */
        if (pressed & 0x0002) tap_key(0x50, 1);
        if (pressed & 0x0004) tap_key(0x4B, 1);
        if (pressed & 0x0008) tap_key(0x4D, 1);
        if (g_in_menu) {
            RECT rc = { 0, 0, 640, 480 };
            double fx = st.pad.lx / 32767.0, fy = -st.pad.ly / 32767.0, dz = 0.25, scale = 1.0;
            if (GetClientRect(hwnd, &rc) && rc.bottom > 0) scale = rc.bottom / 480.0;
            fx = fx > dz ? (fx - dz) / (1 - dz) : fx < -dz ? (fx + dz) / (1 - dz) : 0;
            fy = fy > dz ? (fy - dz) / (1 - dz) : fy < -dz ? (fy + dz) / (1 - dz) : 0;
            /* slow near the centre for small buttons, fast at full tilt */
            carry_x += fx * (fx < 0 ? -fx : fx) * g_pointer_speed * scale * 0.008;
            carry_y += fy * (fy < 0 ? -fy : fy) * g_pointer_speed * scale * 0.008;
            if ((LONG)carry_x || (LONG)carry_y) {
                /* Move the pointer itself and tell the window: relative SendInput moves
                 * were not picked up under Wine/gamescope. */
                POINT pt, cl;
                GetCursorPos(&pt);
                cl = pt;
                ScreenToClient(hwnd, &cl);
                cl.x += (LONG)carry_x;
                cl.y += (LONG)carry_y;
                if (cl.x < 0) cl.x = 0; else if (cl.x >= rc.right) cl.x = rc.right - 1;
                if (cl.y < 0) cl.y = 0; else if (cl.y >= rc.bottom) cl.y = rc.bottom - 1;
                pt = cl;
                ClientToScreen(hwnd, &pt);
                SetCursorPos(pt.x, pt.y);
                if (GetCursorPos(&pt)) { g_pad_ptr_x = pt.x; g_pad_ptr_y = pt.y; } /* where it really ended up */
                PostMessageA(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(cl.x, cl.y));
                carry_x -= (LONG)carry_x;
                carry_y -= (LONG)carry_y;
            }
            if (pressed & 0x1000) mouse_event_now(MOUSEEVENTF_LEFTDOWN, 0, 0);  /* A: click */
            if (released & 0x1000) mouse_event_now(MOUSEEVENTF_LEFTUP, 0, 0);
            if (pressed & 0x2000) tap_key(0x01, 0);                              /* B: Escape */
        } else {
            if (pressed & 0x0010) tap_key(0x01, 0); /* Start: the in-race menu */
            if (pressed & 0x1000) tap_key(0x1C, 0); /* A: Enter, picks the highlighted entry */
        }
    }
    return 0;
}

static void init(void)
{
    static const char *dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    static const axis_range full = { 0, 65535 };
    int i;
    g_cfg.x = g_cfg.y = g_cfg.z = g_cfg.rx = g_cfg.ry = g_cfg.rz = full;
    g_cfg.deadzone = pad_deadzone(cfg_int("pad", "DeadZone", 4000));
    g_replace_wheel = cfg_int("pad", "ReplaceWheel", 0);
    g_raw_test = cfg_int("pad", "RawTest", 0);
    for (i = 0; i < 3 && !xi_get_state; i++) {
        HMODULE m = LoadLibraryA(dlls[i]);
        if (m) {
            *(void **)&xi_get_state = (void *)GetProcAddress(m, "XInputGetState");
            if (xi_get_state) log_printf("pad: XInput from %s", dlls[i]);
        }
    }
    if (!xi_get_state) { log_printf("pad: no XInput library found, module idle"); return; }
    g_auto_setup = cfg_int("pad", "AutoSetup", 1);
    g_menu_pad = cfg_int("pad", "Menus", 1);
    g_pointer_speed = cfg_int("pad", "PointerSpeed", 900); /* menu pixels per second at full tilt */
    if (g_auto_setup) {
        static const BYTE expect_type[GAME_SET_CONTROLLER_TYPE_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x53, 0x56 };
        if (memcmp((void *)GAME_SET_CONTROLLER_TYPE_FN, expect_type, sizeof(expect_type)) == 0)
            *(void **)&real_SetControllerType = hook_function((void *)GAME_SET_CONTROLLER_TYPE_FN, my_SetControllerType,
                                                              GAME_SET_CONTROLLER_TYPE_PROLOGUE);
        else
            log_printf("pad: unexpected code at the controller type function, automatic set-up is off");
    }
    if (g_menu_pad) {
        static const BYTE expect[GAME_BEGINPHASE_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF };
        if (memcmp((void *)GAME_BEGINPHASE_FN, expect, sizeof(expect)) == 0) {
            *(void **)&real_BeginPhase = hook_function((void *)GAME_BEGINPHASE_FN, my_BeginPhase, GAME_BEGINPHASE_PROLOGUE);
            CloseHandle(CreateThread(NULL, 0, menu_thread, NULL, 0, NULL));
            /* An arrow of our own where the pad moves the pointer: off since research 66. It was
             * made for a report of "no pointer" that the owner withdrew (the missing pointer
             * was the remote desktop's doing); on a real screen it stood beside the system's. */
            if (cfg_int("pad", "DrawPointer", 0)) telemetry_set_overlay(draw_pad_cursor);
        } else {
            log_printf("pad: unexpected code at BeginPhase, menus with the pad are off");
        }
    }
    *(void **)&real_DirectInputCreateA = patch_import("DINPUT.dll", "DirectInputCreateA", my_DirectInputCreateA);
    if (!real_DirectInputCreateA) log_printf("pad: DirectInputCreateA import not found");
}

const mm2_module mod_pad = { "pad", 1, init, NULL };
