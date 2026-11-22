/* telemetry: publish frame count, camera position and direction and game heap use to "mm2fix.status" in the game
 * folder, a few times a second. Test tooling reads it to tell whether the game is still
 * drawing and whether the car is moving. A diagnostic; it changes nothing in the game. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <d3d.h>
#include <stdio.h>
#include <stddef.h>

static IDirect3DDevice7 *g_dev;
static volatile LONG g_frames;
static volatile float g_cam[3];
static volatile float g_fwd[2], g_right[2]; /* camera forward and right, world x/z */
static int g_ticks;

static HRESULT (WINAPI *real_EndScene)(IDirect3DDevice7 *);
static HRESULT (WINAPI *real_SetTransform)(IDirect3DDevice7 *, D3DTRANSFORMSTATETYPE, D3DMATRIX *);

static volatile DWORD g_render_thread;

static void (*g_overlay)(void *);
void telemetry_set_overlay(void (*draw)(void *)) { g_overlay = draw; }
LONG telemetry_frames(void) { return g_frames; }
void telemetry_camera(float pos[3], float fwd[2]) { pos[0] = g_cam[0]; pos[1] = g_cam[1]; pos[2] = g_cam[2]; fwd[0] = g_fwd[0]; fwd[1] = g_fwd[1]; }
DWORD telemetry_render_thread(void) { return g_render_thread; }

static HRESULT WINAPI my_EndScene(IDirect3DDevice7 *d)
{
    g_render_thread = GetCurrentThreadId();
    InterlockedIncrement(&g_frames);
    if (g_overlay) g_overlay(d);
    return real_EndScene(d);
}

static HRESULT WINAPI my_SetTransform(IDirect3DDevice7 *d, D3DTRANSFORMSTATETYPE which, D3DMATRIX *m)
{
    if (which == D3DTRANSFORMSTATE_VIEW && m) {
        /* View matrix = inverse of the camera's placement: position = -(translation * R^T). */
        g_cam[0] = -(m->_41 * m->_11 + m->_42 * m->_12 + m->_43 * m->_13);
        g_cam[1] = -(m->_41 * m->_21 + m->_42 * m->_22 + m->_43 * m->_23);
        g_cam[2] = -(m->_41 * m->_31 + m->_42 * m->_32 + m->_43 * m->_33);
        /* columns of the rotation part are the camera's axes in world space */
        g_right[0] = m->_11; g_right[1] = m->_31;
        g_fwd[0] = m->_13; g_fwd[1] = m->_33;
    }
    return real_SetTransform(d, which, m);
}

static void tick(void)
{
    IDirect3DDevice7 *dev = *(IDirect3DDevice7 **)GAME_LPD3DDEV_ADDR;
    if (dev && dev != g_dev) {
        void **vt = (void **)dev->lpVtbl;
        void *prev;
        g_dev = dev;
        prev = patch_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, EndScene) / sizeof(void *)), my_EndScene);
        if (prev) *(void **)&real_EndScene = prev;
        prev = patch_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, SetTransform) / sizeof(void *)), my_SetTransform);
        if (prev) *(void **)&real_SetTransform = prev;
    }
    if (++g_ticks % 2 == 0) { /* every 100 ms */
        char tmp[MAX_PATH], path[MAX_PATH], line[240];
        HANDLE f;
        DWORD n;
        snprintf(tmp, sizeof(tmp), "%smm2fix.status.tmp", game_dir());
        snprintf(path, sizeof(path), "%smm2fix.status", game_dir());
        f = CreateFileA(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) return;
        {
            /* the game's heap: bytes used and total, straight from its allocator object */
            DWORD heap = 0, fields[4] = { 0, 0, 0, 0 }; /* (another thread's object: read through mem_read) */
            DWORD used, total;
            if (mem_read(&heap, (const void *)GAME_HEAP_ALLOCATOR_PTR, 4) && heap) mem_read(fields, (const void *)(ULONG_PTR)heap, sizeof(fields));
            used = fields[3]; total = fields[2];
            n = (DWORD)snprintf(line, sizeof(line), "%lu %ld %.2f %.2f %.2f %lu %lu %.3f %.3f %.3f %.3f\n",
                                (unsigned long)GetTickCount(), g_frames,
                                (double)g_cam[0], (double)g_cam[1], (double)g_cam[2],
                                (unsigned long)used, (unsigned long)total,
                                (double)g_fwd[0], (double)g_fwd[1], (double)g_right[0], (double)g_right[1]);
        }
        WriteFile(f, line, n, &n, NULL);
        CloseHandle(f);
        MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);
    }
}

const mm2_module mod_telemetry = { "telemetry", 1, NULL, tick };
