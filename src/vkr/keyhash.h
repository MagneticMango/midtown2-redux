/* Plain logic: the key a piece of the city is kept under for the shadow map (research 49,
 * 76), from twelve 32-bit words that tell pieces apart (two corners, the placement, index
 * count, texture, flags). Two lanes of 32-bit multiplies side by side make the 64-bit
 * key: the processor runs them in parallel, where the 64-bit multiplies before (FNV-1a)
 * were a chain of 32-bit steps in this i686 build, 3 % of the game's processor time in a
 * race that sees the whole city. Two pieces with the same key would share one kept
 * record (one of them would cast the other's shadow): the host test looks for that. */
#ifndef VKR_KEYHASH_H
#define VKR_KEYHASH_H
#include <stdint.h>

static inline uint64_t keyhash12(const uint32_t *w)
{
    uint32_t a = 0x811C9DC5u, b = 0x9E3779B9u;
    int k;
    for (k = 0; k < 12; k++) {
        a = (a ^ w[k]) * 0x01000193u;            /* FNV-1a, 32 bits */
        b = (b ^ w[k]) * 0x85EBCA6Bu; b ^= b >> 13; /* another multiplier, its high bits folded down */
    }
    a ^= a >> 15; a *= 0x2C1B3C6Du; a ^= a >> 12; /* mix the last word into all bits */
    b ^= b >> 16; b *= 0x297A2D39u; b ^= b >> 15;
    return ((uint64_t)a << 32 | b) ? ((uint64_t)a << 32 | b) : 1; /* 0 means an empty slot */
}

#endif
