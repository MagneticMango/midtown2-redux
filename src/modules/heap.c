/* heap: give the game's private heap more room.
 *
 * The game does all its allocations from one block whose size is fixed at start: 32 MB,
 * sized for the machines of 2000. When the block is full the allocator reports "Heap
 * overrun" and the game dies. [heap] SizeMB sets a larger block (default 128). */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <string.h>

static void init(void)
{
    static const BYTE expect[5] = { 0x68, 0x00, 0x00, 0x00, 0x02 }; /* push 0x2000000 */
    BYTE *site = (BYTE *)GAME_HEAP_SIZE_PUSH;
    DWORD size;
    int mb = cfg_int("heap", "SizeMB", 128);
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

const mm2_module mod_heap = { "heap", 0, init, NULL };
