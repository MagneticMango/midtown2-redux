/* Plain logic: joining draws in the same state into one draw (research 83). The caller
 * adds draws in their order with the words that make up their state (pipeline, texture,
 * depth layer, the block of values the shaders get); draws with equal words form a group.
 * batch_layout gives each group a range of indices, groups in the order of their first
 * member, and batch_copy writes each group's members' indices one after another in the
 * order they were added. Drawing the groups in order then draws each state's triangles in
 * the order the game drew them; only the order between different states changes (which is
 * why the caller only adds what depth testing keeps apart). No allocation: the caller
 * hands in the arrays, and a full array refuses the draw (batch_add < 0), which the caller
 * then draws on its own. */
#ifndef VKR_BATCH_H
#define VKR_BATCH_H
#include <stdint.h>
#include <string.h>

#define BATCH_MAX_KEY 40

typedef struct {
    uint32_t key[BATCH_MAX_KEY], nkey;
    uint32_t hash;
    uint32_t count, first;  /* indices: their number, then (after batch_layout) where they start */
    uint32_t members, first_item, fill;
} batch_group;
typedef struct { uint32_t group, first_index, index_count; } batch_item;
typedef struct {
    batch_group *groups; uint32_t ngroups, cap_groups;
    batch_item *items; uint32_t nitems, cap_items;
    int32_t *table; uint32_t tmask; /* group number + 1 per slot, 0 = empty; size a power of two */
} batch;

static inline uint32_t batch_hash(const uint32_t *w, uint32_t n)
{
#ifdef BATCH_TEST_WEAK_HASH
    (void)w; return n & 3u; /* test: everything in a few slots, so that equal hashes of different states occur */
#else
    /* The first six words (pipeline, texture, layer, lights) and the last sixteen (the
     * material's values): the placement between them is the same for all of the city's
     * pieces, and hashing it cost 3.6 % of the game's processor time at the Golden Gate
     * mark (research 85). Groups are still told apart by all words (batch_add). */
    uint32_t h = 0x811C9DC5u, i;
    for (i = 0; i < n && i < 6; i++) { h = (h ^ w[i]) * 0x01000193u; h ^= h >> 15; }
    for (i = n > 22 ? n - 16 : 6; i < n; i++) { h = (h ^ w[i]) * 0x01000193u; h ^= h >> 15; }
    return h;
#endif
}

/* table: tsize slots, a power of two, at least twice cap_groups */
static inline void batch_begin(batch *b, batch_group *groups, uint32_t cap_groups, batch_item *items, uint32_t cap_items, int32_t *table, uint32_t tsize)
{
    b->groups = groups; b->cap_groups = cap_groups; b->ngroups = 0;
    b->items = items; b->cap_items = cap_items; b->nitems = 0;
    b->table = table; b->tmask = tsize - 1;
    memset(table, 0, tsize * sizeof(*table));
}

/* Adds a draw; returns its group, or -1 if it was not taken (arrays full, key too long). */
static inline int batch_add(batch *b, const uint32_t *key, uint32_t nkey, uint32_t first_index, uint32_t index_count)
{
    uint32_t h, s, probes;
    int32_t g = -1;
    if (nkey > BATCH_MAX_KEY || b->nitems >= b->cap_items) return -1;
    h = batch_hash(key, nkey);
    for (s = h & b->tmask, probes = 0; probes <= b->tmask; probes++, s = (s + 1) & b->tmask) {
        int32_t at = b->table[s];
        if (!at) break;
        if (b->groups[at - 1].hash == h && b->groups[at - 1].nkey == nkey && !memcmp(b->groups[at - 1].key, key, nkey * 4)) { g = at - 1; break; }
    }
    if (g < 0) {
        batch_group *gr;
        if (probes > b->tmask || b->ngroups >= b->cap_groups) return -1;
        g = (int32_t)b->ngroups++;
        gr = &b->groups[g];
        memcpy(gr->key, key, nkey * 4); gr->nkey = nkey; gr->hash = h;
        gr->count = 0; gr->first = 0; gr->members = 0; gr->first_item = b->nitems; gr->fill = 0;
        b->table[s] = g + 1;
    }
    b->groups[g].count += index_count; b->groups[g].members++;
    b->items[b->nitems].group = (uint32_t)g; b->items[b->nitems].first_index = first_index; b->items[b->nitems].index_count = index_count;
    b->nitems++;
    return g;
}

/* Gives each group its range, starting at `base`; returns the number of indices in all. */
static inline uint32_t batch_layout(batch *b, uint32_t base)
{
    uint32_t g, at = base;
    for (g = 0; g < b->ngroups; g++) { b->groups[g].first = at; b->groups[g].fill = at; at += b->groups[g].count; }
    return at - base;
}

/* Copies the members' indices from `src` (the frame's index list) to `out`, which stands
 * for the index range starting at the base given to batch_layout. */
static inline void batch_copy(batch *b, const uint32_t *src, uint32_t *out)
{
    uint32_t i, base = b->ngroups ? b->groups[0].first : 0;
    for (i = 0; i < b->nitems; i++) {
        const batch_item *it = &b->items[i];
        batch_group *gr = &b->groups[it->group];
        memcpy(out + (gr->fill - base), src + it->first_index, it->index_count * 4);
        gr->fill += it->index_count;
    }
}

#endif
