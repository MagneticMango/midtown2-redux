/* perf: frame timing in mm2fix.log, one line every [perf] Seconds (default 10).
 * Says how many frames were drawn, how evenly they arrived and where the time of a frame
 * went: drawing the scene (BeginScene to EndScene, the Direct3D calls), waiting in the
 * display module's frame limiter, and everything else (simulation, presenting).
 * "work" is the frame's time without the limiter's wait: while it stays under the frame
 * budget the machine is fast enough and uneven frames are a pacing problem; above it the
 * machine is too slow for the target. A diagnostic; it changes nothing in the game. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <d3d.h>
#include <stddef.h>
#include <string.h>

static HRESULT (WINAPI *real_BeginScene)(IDirect3DDevice7 *);
static HRESULT (WINAPI *real_EndScene)(IDirect3DDevice7 *);
static IDirect3DDevice7 *g_dev;
static CRITICAL_SECTION g_lock;
static LARGE_INTEGER g_qpf, g_begin, g_last_end, g_period_start;
static int g_every_ticks, g_ticks;

static struct {
    LONG frames, over20, over34;
    LONGLONG iv_sum, iv_max, work_sum, work_max, scene_sum, scene_max, wait_sum; /* microseconds */
} g_acc;

static LONGLONG us(LONGLONG counts) { return counts * 1000000 / g_qpf.QuadPart; }

static HRESULT WINAPI my_BeginScene(IDirect3DDevice7 *d)
{
    QueryPerformanceCounter(&g_begin);
    return real_BeginScene(d);
}

static HRESULT WINAPI my_EndScene(IDirect3DDevice7 *d)
{
    HRESULT hr = real_EndScene(d);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (g_last_end.QuadPart) {
        LONGLONG iv = us(now.QuadPart - g_last_end.QuadPart);
        LONGLONG scene = g_begin.QuadPart ? us(now.QuadPart - g_begin.QuadPart) : 0;
        LONGLONG wait = display_take_limiter_us();
        LONGLONG work = iv > wait ? iv - wait : 0;
        EnterCriticalSection(&g_lock);
        g_acc.frames++;
        g_acc.iv_sum += iv;
        if (iv > g_acc.iv_max) g_acc.iv_max = iv;
        if (iv > 20000) g_acc.over20++;
        if (iv > 34000) g_acc.over34++;
        g_acc.work_sum += work;
        if (work > g_acc.work_max) g_acc.work_max = work;
        g_acc.scene_sum += scene;
        if (scene > g_acc.scene_max) g_acc.scene_max = scene;
        g_acc.wait_sum += wait;
        LeaveCriticalSection(&g_lock);
    }
    g_last_end = now;
    return hr;
}

static void tick(void)
{
    IDirect3DDevice7 *dev = *(IDirect3DDevice7 **)GAME_LPD3DDEV_ADDR;
    if (dev && dev != g_dev) {
        void **vt = (void **)dev->lpVtbl;
        void *prev;
        g_dev = dev;
        prev = patch_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, BeginScene) / sizeof(void *)), my_BeginScene);
        if (prev) *(void **)&real_BeginScene = prev;
        prev = patch_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, EndScene) / sizeof(void *)), my_EndScene);
        if (prev) *(void **)&real_EndScene = prev;
    }
    if (++g_ticks >= g_every_ticks) {
        LARGE_INTEGER now;
        double secs;
        __typeof__(g_acc) a;
        g_ticks = 0;
        QueryPerformanceCounter(&now);
        EnterCriticalSection(&g_lock);
        a = g_acc;
        memset(&g_acc, 0, sizeof(g_acc));
        LeaveCriticalSection(&g_lock);
        secs = (double)(now.QuadPart - g_period_start.QuadPart) / (double)g_qpf.QuadPart;
        g_period_start = now;
        if (a.frames > 0 && secs > 0)
            log_printf("perf: %ld frames in %.1f s = %.1f fps; interval avg %.1f max %.1f ms, over 20 ms: %ld, over 34 ms: %ld; "
                       "work avg %.1f max %.1f ms (scene avg %.1f max %.1f); limiter wait avg %.1f ms",
                       a.frames, secs, a.frames / secs,
                       a.iv_sum / 1000.0 / a.frames, a.iv_max / 1000.0, a.over20, a.over34,
                       a.work_sum / 1000.0 / a.frames, a.work_max / 1000.0,
                       a.scene_sum / 1000.0 / a.frames, a.scene_max / 1000.0,
                       a.wait_sum / 1000.0 / a.frames);
    }
}

static void init(void)
{
    int secs = cfg_int("perf", "Seconds", 10);
    if (secs < 1) secs = 1;
    g_every_ticks = secs * 20; /* the watcher thread ticks every 50 ms */
    InitializeCriticalSection(&g_lock);
    QueryPerformanceFrequency(&g_qpf);
    QueryPerformanceCounter(&g_period_start);
}

const mm2_module mod_perf = { "perf", 1, init, tick };
