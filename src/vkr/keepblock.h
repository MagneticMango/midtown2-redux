/* Which kept shadow casters of the city to leave out (research 94).
 *
 * The renderer keeps every piece of the city the game has drawn and still draws it into
 * the shadow map in the frames the game leaves it out (research 49). But the game draws each
 * block (room) of the city in one of four versions by distance: 3 within 50 m, 2 to 100 m,
 * 1 to 300 m, 0 beyond (0x445820, the distances at 0x5C5708..0x5C5710; 3 is the finest, the
 * one the survey asks for). Seen from afar, a block's coarse version was kept; standing in it,
 * the game draws the fine one and the coarse one, which lies a little off it, cast a shade
 * over the street (reproduced: the Marina after the Golden Gate mark, the cross street at 0.79
 * of its light).
 *
 * So, per block: the versions the game drew it in this frame, and the finest it ever drew.
 *   - Drawn this frame: a kept piece of another version is left out (the game's own draws of
 *     the block cast); pieces of the drawn version follow the old rule (the game may still
 *     leave single pieces out).
 *   - Not drawn this frame: only pieces of the finest version known cast.
 *   - Pieces of no known block (block 0: standing objects) are never left out here.
 * An open-addressed table keyed by the block's number; no allocation of its own. */
#ifndef VKR_KEEPBLOCK_H
#define VKR_KEEPBLOCK_H
#include <stdint.h>
#include <string.h>

#define KB_VERSIONS 4
typedef struct { uint32_t id, frame; uint8_t drawn, finest, known, pad; } kb_slot; /* drawn: bit per version, in `frame` */

static inline kb_slot *kb_find(kb_slot *t, uint32_t n /* a power of two */, uint32_t id, int create)
{
    uint32_t s = (id * 2654435761u) & (n - 1), k;
    if (!id) return NULL;
    for (k = 0; k < n; k++, s = (s + 1) & (n - 1)) {
        if (t[s].id == id) return &t[s];
        if (!t[s].id) {
            if (!create) return NULL;
            memset(&t[s], 0, sizeof(t[s]));
            t[s].id = id;
            return &t[s];
        }
    }
    return NULL; /* full */
}

/* The game drew a piece of block `id` in version `detail` in frame `frame`. */
static inline void kb_note(kb_slot *t, uint32_t n, uint32_t id, uint32_t detail, uint32_t frame)
{
    kb_slot *b = detail < KB_VERSIONS ? kb_find(t, n, id, 1) : NULL;
    if (!b) return;
    if (b->frame != frame) { b->frame = frame; b->drawn = 0; }
    b->drawn |= (uint8_t)(1u << detail);
    if (!b->known || detail > b->finest) b->finest = (uint8_t)detail;
    b->known = 1;
}

/* 1: leave the kept piece of block `id`, version `detail`, out of the shadow map in `frame`. */
static inline int kb_skip(kb_slot *t, uint32_t n, uint32_t id, uint32_t detail, uint32_t frame)
{
    kb_slot *b = kb_find(t, n, id, 0);
    if (!b || !b->known || detail >= KB_VERSIONS) return 0;
    if (b->frame == frame && b->drawn) return !(b->drawn & (1u << detail));
    return detail != b->finest;
}

#endif
