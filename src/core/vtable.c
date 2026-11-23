/* Several modules may hook the same vtable slot, and the game makes its Direct3D device
 * anew (same vtable) on every resolution change. Every hook installed is remembered here,
 * so that each replacement goes into a slot's chain exactly once: a second time it would
 * be handed itself as "the original" and call itself without end. */
#include "vtable.h"
#include <stddef.h>

static struct { void **slot; void *replacement; } g_vhooks[VHOOK_MAX];
static int g_nvhooks;

int vhook_count(void) { return g_nvhooks; }

int vhook_install(void **slot, void *replacement, void **original, int (*write)(void **slot, void *value))
{
    void *before;
    int i;
    for (i = 0; i < g_nvhooks; i++)
        if (g_vhooks[i].slot == slot && g_vhooks[i].replacement == replacement) return VHOOK_ALREADY;
    if (g_nvhooks == VHOOK_MAX) return VHOOK_FULL;
    before = original ? *original : NULL;
    if (original) *original = *slot;
    if (!write(slot, replacement)) { if (original) *original = before; return VHOOK_FAILED; }
    g_vhooks[g_nvhooks].slot = slot;
    g_vhooks[g_nvhooks].replacement = replacement;
    g_nvhooks++;
    return VHOOK_INSTALLED;
}
