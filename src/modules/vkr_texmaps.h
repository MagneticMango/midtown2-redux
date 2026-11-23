/* What happens to a texture's surface-detail map when the game's name for the surface is
 * (again) known. Plain C: also built by the tests (tests/host/test_texmaps.c).
 *
 * The game reuses its surfaces: after another race or city the same surface holds another
 * picture. The map belongs to the picture, not to the surface. */
#ifndef VKR_TEXMAPS_H
#define VKR_TEXMAPS_H
#include <stdint.h>

/* a texture's state: 0 = not looked for, 1 = none, 2 = loaded, 3 = there, to be loaded */
enum { TEXMAPS_KEEP,   /* nothing changes */
       TEXMAPS_LOAD,   /* state 3: the old map (if any) is let go, the texture is made again with the new one */
       TEXMAPS_NONE,   /* state 1: it has none and had none */
       TEXMAPS_DROP }; /* state 1: it has none now but carries the map of the picture before: let go, texture made again */

static inline int texmaps_on_name(int state, uint32_t decided_for, uint32_t name, int has_source)
{
#ifdef TEXMAPS_OLD_RULE /* as it was until the review (research 63): a surface with a map never looked again */
    (void)decided_for; (void)name;
    if (state == 2 || state == 3) return TEXMAPS_KEEP;
    return has_source ? TEXMAPS_LOAD : state ? TEXMAPS_KEEP : TEXMAPS_NONE;
#else
    if (state && decided_for == name) return TEXMAPS_KEEP; /* decided for this very picture already */
    if (has_source) return TEXMAPS_LOAD;
    return state >= 2 ? TEXMAPS_DROP : TEXMAPS_NONE;
#endif
}

#endif
