/* Plain logic: where each draw stood in the last frame, for motion vectors (research 84).
 * A draw that has a placement of its own is known again by four words: its object (module
 * scene's number for it), its place among that object's draws in the frame, its index
 * count and its texture. Each frame's draws go into one of two sets; the other set holds
 * the frame before. A draw found there whose placement differs has moved; one not found,
 * one whose placement is the same, and one that jumped further than anything drives in a
 * frame (put back on the road, a warp) has not: the camera's motion is then all there is.
 * No allocation: the caller hands in the arrays. */
#ifndef VKR_MOTION_H
#define VKR_MOTION_H
#include <stdint.h>
#include <string.h>

typedef struct { uint32_t key[4]; float world[16]; } motion_rec;
typedef struct {
    motion_rec *rec[2]; int32_t *table[2]; /* table: record number + 1 per slot, 0 = empty */
    uint32_t n[2], cap, tmask, cur;        /* cur: the set being filled; the other is the frame before */
} motion_sets;

enum { MOTION_STILL, MOTION_MOVED, MOTION_JUMP };

static inline void motion_key(uint32_t *k, uint32_t object, uint32_t ordinal, uint32_t index_count, uint32_t texture)
{ k[0] = object; k[1] = ordinal; k[2] = index_count; k[3] = texture; }

static inline uint32_t motion_hash(const uint32_t *k)
{
    uint32_t h = 0x811C9DC5u, i;
    for (i = 0; i < 4; i++) { h = (h ^ k[i]) * 0x01000193u; h ^= h >> 13; }
    return h;
}

/* tsize: slots per table, a power of two, at least twice cap */
static inline void motion_init(motion_sets *s, motion_rec *a, motion_rec *b, uint32_t cap, int32_t *ta, int32_t *tb, uint32_t tsize)
{
    s->rec[0] = a; s->rec[1] = b; s->table[0] = ta; s->table[1] = tb;
    s->n[0] = s->n[1] = 0; s->cap = cap; s->tmask = tsize - 1; s->cur = 1;
    memset(ta, 0, tsize * sizeof(*ta)); memset(tb, 0, tsize * sizeof(*tb));
}

/* A new frame: what was being filled becomes the frame before; the older set is emptied. */
static inline void motion_next(motion_sets *s)
{
    s->cur ^= 1u;
    s->n[s->cur] = 0;
    memset(s->table[s->cur], 0, (s->tmask + 1) * sizeof(*s->table[s->cur]));
}

static inline int motion_put(motion_sets *s, const uint32_t *k, const float *world)
{
    uint32_t c = s->cur, slot, probes;
    motion_rec *r;
    if (s->n[c] >= s->cap) return -1;
    for (slot = motion_hash(k) & s->tmask, probes = 0; s->table[c][slot]; slot = (slot + 1) & s->tmask)
        if (++probes > s->tmask) return -1;
    r = &s->rec[c][s->n[c]];
    memcpy(r->key, k, sizeof(r->key)); memcpy(r->world, world, sizeof(r->world));
    s->table[c][slot] = (int32_t)++s->n[c];
    return (int)s->n[c] - 1;
}

/* The placement the draw with this key had in the frame before, or NULL */
static inline const float *motion_find(const motion_sets *s, const uint32_t *k)
{
    uint32_t p = s->cur ^ 1u, slot, probes = 0;
    int32_t at;
    for (slot = motion_hash(k) & s->tmask; (at = s->table[p][slot]) != 0; slot = (slot + 1) & s->tmask) {
        const motion_rec *r = &s->rec[p][at - 1];
        if (!memcmp(r->key, k, sizeof(r->key))) return r->world;
        if (++probes > s->tmask) break;
    }
    return NULL;
}

/* MOTION_STILL: the same placement; MOTION_JUMP: its origin moved more than max_jump; else MOTION_MOVED */
static inline int motion_compare(const float *prev, const float *cur, float max_jump)
{
    float dx = cur[12] - prev[12], dy = cur[13] - prev[13], dz = cur[14] - prev[14];
    if (!memcmp(prev, cur, 16 * sizeof(float))) return MOTION_STILL;
    return dx * dx + dy * dy + dz * dz > max_jump * max_jump ? MOTION_JUMP : MOTION_MOVED;
}

#endif
