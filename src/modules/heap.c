/* heap: give the game's private heap more room.
 *
 * The game does all its allocations from one block whose size is fixed at start: 32 MB,
 * sized for the machines of 2000. When the block is full the allocator reports "Heap
 * overrun" and the game dies.
 *
 * How far this can go is set by address space, not by installed memory. The game is a
 * 32-bit program without the large-address flag, so it has 2 GB of addresses in total,
 * shared with its code, every DLL, the graphics driver's mappings and sound data. The
 * heap is one contiguous block inside that. [heap] SizeMB sets a larger block (default 256, at most 1024: see below). */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <string.h>

static void init(void)
{
    static const BYTE expect[5] = { 0x68, 0x00, 0x00, 0x00, 0x02 }; /* push 0x2000000 */
    BYTE *site = (BYTE *)GAME_HEAP_SIZE_PUSH;
    DWORD size;
    int mb = cfg_int("heap", "SizeMB", 256);
    if (memcmp(site, expect, sizeof(expect)) != 0) {
        log_printf("heap: unexpected code at %p, not patching", (void *)site);
        return;
    }
    if (mb < 32) mb = 32;
    if (mb > 1024) mb = 1024;
    size = (DWORD)mb << 20;
    patch_bytes(site + 1, &size, sizeof(size));
    log_printf("heap: game heap set to %d MB (was 32)", mb);
}

const mm2_module mod_heap = { "heap", 1, init, NULL };
