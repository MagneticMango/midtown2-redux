/* sources: src/vkr/texmem.c
 * The textures' memory: a piece given back is used again, so that making textures anew
 * (another race, another city, a map tied to a texture) does not grow the memory. */
#include "../../src/vkr/texmem.h"
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define MB (1u << 20)

static texmem m;

/* as the backend does it: from a block that has room, else a new block */
static int take(uint64_t size, uint64_t align, uint32_t bits, texmem_piece *p)
{
    if (texmem_take(&m, size, align, bits, p)) return 1;
    if (texmem_add_block(&m, size > 16 * MB ? size : 16 * MB, 0) < 0) return 0;
    return texmem_take(&m, size, align, bits, p);
}

int main(void)
{
    static texmem_piece p[4000];
    texmem_piece a, b, c, big;
    uint64_t before;
    int i, round;

    CHECK(!texmem_take(&m, 1000, 16, 1, &a), "a piece out of nothing");
    for (i = 0; i < 1000; i++) CHECK(take(87382 + (uint64_t)(i % 7) * 4096, 4096, 1, &p[i]), "take %d", i);
    for (i = 0; i < 1000; i++) CHECK(p[i].off % 4096 == 0 && p[i].off + p[i].size <= m.block[p[i].block].size, "piece %d misplaced", i);
    for (i = 1; i < 1000; i++) CHECK(p[i].block != p[i - 1].block || p[i].off >= p[i - 1].off + p[i - 1].size, "pieces %d and %d overlap", i - 1, i);
    before = m.reserved;
    CHECK(before >= m.in_use && before <= 7 * 16 * MB, "reserved %llu MB for %llu MB", (unsigned long long)(before / MB), (unsigned long long)(m.in_use / MB));

    /* a hundred rounds of "every texture made anew": the memory must not grow */
    for (round = 0; round < 100; round++) {
        for (i = 0; i < 1000; i++) texmem_give(&m, &p[i]);
        CHECK(m.in_use == 0, "round %d: %llu bytes still counted as in use", round, (unsigned long long)m.in_use);
        for (i = 0; i < 1000; i++) CHECK(take(87382 + (uint64_t)((i + round) % 7) * 4096, 4096, 1, &p[i]), "round %d take %d", round, i);
    }
    CHECK(m.reserved == before, "memory grew from %llu to %llu MB over 100 rounds", (unsigned long long)(before / MB), (unsigned long long)(m.reserved / MB));

    /* neighbours given back grow together: two small pieces make room for one large */
    for (i = 0; i < 1000; i++) texmem_give(&m, &p[i]);
    CHECK(take(8 * MB, 4096, 1, &a) && take(8 * MB, 4096, 1, &b), "two halves of a block");
    CHECK(a.block == b.block, "the halves are in blocks %d and %d", a.block, b.block);
    texmem_give(&m, &b); texmem_give(&m, &a);
    CHECK(texmem_take(&m, 16 * MB, 4096, 1, &c) && c.block == a.block && c.off == 0, "a whole block after its two halves were given back");
    texmem_give(&m, &c);

    /* a block of another memory type is not used for a request that cannot live there */
    before = m.reserved;
    CHECK(!texmem_take(&m, 1000, 16, 2, &a), "a piece from a block of memory type 0 for a request that allows only type 1");
    CHECK(texmem_add_block(&m, 16 * MB, 1) >= 0 && texmem_take(&m, 1000, 16, 2, &a) && m.block[a.block].type == 1, "a block of its own type");

    /* larger than a block: a block of its own size, given back whole */
    CHECK(take(40 * MB, 4096, 1, &big) && big.size == 40 * MB, "a 40 MB piece");
    texmem_give(&m, &big);
    CHECK(texmem_take(&m, 40 * MB, 4096, 1, &c) && c.block == big.block, "the 40 MB block used again");

    /* alignment larger than the piece before it leaves a gap, which stays usable */
    texmem_give(&m, &c); texmem_give(&m, &a);
    CHECK(take(100, 16, 1, &a) && take(5000, 65536, 1, &b) && b.off % 65536 == 0, "alignment");
    CHECK(take(60000, 16, 1, &c) && c.block == a.block && c.off < b.off, "the gap in front of an aligned piece is used");

    if (!fails) printf("ok\n");
    return fails != 0;
}
