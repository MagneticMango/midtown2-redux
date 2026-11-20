/* zbuffer: create the Z-buffer at the size of the real render target.
 *
 * The game sizes its Z-buffer from the display mode it asked for. Where the system does
 * not really switch modes (Wine under Wayland or gamescope, the Steam Deck, borderless
 * setups) the back buffer keeps the true display size and ends up larger than the
 * Z-buffer. Wine then drops the Z-buffer, because it does not cover the render target,
 * and everything is drawn without depth testing: wheels show through car bodies, distant
 * buildings through near ones.
 *
 * Fix: at the one place the game creates the Z-buffer, set the requested size to the
 * render target's actual size. No effect where the two already match. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <ddraw.h>
#include <string.h>

void *zbuffer_return_addr; /* used by the stub below; rendering set-up is single-threaded */

void __stdcall zbuffer_fix_desc(DDSURFACEDESC2 *want)
{
    IDirectDrawSurface7 *rend = *(IDirectDrawSurface7 **)GAME_LPDSREND_ADDR;
    DDSURFACEDESC2 have;
    if (!rend || !want) return;
    memset(&have, 0, sizeof(have));
    have.dwSize = sizeof(have);
    if (FAILED(IDirectDrawSurface7_GetSurfaceDesc(rend, &have))) return;
    if (have.dwWidth == want->dwWidth && have.dwHeight == want->dwHeight) {
        log_printf("zbuffer: render target and Z-buffer both %lux%lu, nothing to do", have.dwWidth, have.dwHeight);
        return;
    }
    log_printf("zbuffer: game asked for a %lux%lu Z-buffer, render target is %lux%lu: using the render target size",
               want->dwWidth, want->dwHeight, have.dwWidth, have.dwHeight);
    want->dwWidth = have.dwWidth;
    want->dwHeight = have.dwHeight;
}

/* Replaces, at GAME_ZBUFFER_CREATE_CALL:
 *     call dword [ecx+0x18]     ; lpDD->CreateSurface(&SD, &lpdsZ, NULL)
 *     cmp  eax, ebx
 * On entry the stack holds our return address, then the four CreateSurface arguments
 * (lpDD, &SD, &lpdsZ, NULL); ecx is lpDD's vtable. */
__asm__(
    ".text\n"
    ".globl _zbuffer_stub\n"
    "_zbuffer_stub:\n"
    "    pushl %eax\n"
    "    pushl %ecx\n"
    "    pushl %edx\n"
    "    pushl 20(%esp)\n"              /* &SD */
    "    call _zbuffer_fix_desc@4\n"
    "    popl %edx\n"
    "    popl %ecx\n"
    "    popl %eax\n"
    "    popl _zbuffer_return_addr\n"
    "    call *0x18(%ecx)\n"            /* the original call; pops its four arguments */
    "    cmpl %ebx, %eax\n"             /* the original compare; jmp keeps the flags */
    "    jmp *_zbuffer_return_addr\n"
);
extern void zbuffer_stub(void);

static void init(void)
{
    static const BYTE expect[5] = { 0xFF, 0x51, 0x18, 0x3B, 0xC3 };
    BYTE call[5];
    BYTE *site = (BYTE *)GAME_ZBUFFER_CREATE_CALL;
    if (memcmp(site, expect, sizeof(expect)) != 0) {
        log_printf("zbuffer: unexpected code at %p, not patching", (void *)site);
        return;
    }
    call[0] = 0xE8;
    *(DWORD *)(call + 1) = (DWORD)((BYTE *)zbuffer_stub - (site + 5));
    patch_bytes(site, call, sizeof(call));
    log_printf("zbuffer: patched Z-buffer creation at %p", (void *)site);
}

const mm2_module mod_zbuffer = { "zbuffer", 1, init, NULL };
