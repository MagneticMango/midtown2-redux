/* sources:
 * A clone of one of the game's music file streams: one buffer per file, a position of its own. */
#include "../../src/modules/musicstream.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    unsigned char file[100], got[64];
    uint64_t pos = 0, other;
    uint32_t n;
    int i;
    for (i = 0; i < 100; i++) file[i] = (unsigned char)i;

    /* seeking */
    CHECK(clone_seek(&pos, 100, 40, MUSIC_SEEK_SET) && pos == 40, "from the start: %llu", (unsigned long long)pos);
    CHECK(clone_seek(&pos, 100, -10, MUSIC_SEEK_CUR) && pos == 30, "back from here: %llu", (unsigned long long)pos);
    CHECK(clone_seek(&pos, 100, 0, MUSIC_SEEK_END) && pos == 100, "the end: %llu", (unsigned long long)pos);
    CHECK(clone_seek(&pos, 100, 20, MUSIC_SEEK_END) && pos == 120, "beyond the end is allowed: %llu", (unsigned long long)pos);
    pos = 30;
    CHECK(!clone_seek(&pos, 100, -31, MUSIC_SEEK_CUR) && pos == 30, "before the start is refused and moves nothing: %llu", (unsigned long long)pos);
    CHECK(!clone_seek(&pos, 100, 0, 3) && pos == 30, "an unknown origin is refused");

    /* reading */
    pos = 10;
    n = clone_read(file, 100, &pos, got, 5);
    CHECK(n == 5 && pos == 15 && got[0] == 10 && got[4] == 14, "a read inside: %u at %llu, %d..%d", n, (unsigned long long)pos, got[0], got[4]);
    pos = 95;
    n = clone_read(file, 100, &pos, got, 20);
    CHECK(n == 5 && pos == 100 && got[4] == 99, "a read across the end is short: %u at %llu", n, (unsigned long long)pos);
    n = clone_read(file, 100, &pos, got, 20);
    CHECK(n == 0 && pos == 100, "at the end nothing: %u", n);
    pos = 150;
    n = clone_read(file, 100, &pos, got, 4);
    CHECK(n == 0 && pos == 150, "beyond the end nothing, the position stays: %u at %llu", n, (unsigned long long)pos);

    /* two clones of one file keep their own places */
    pos = 0; other = 50;
    clone_read(file, 100, &pos, got, 3);
    clone_read(file, 100, &other, got + 10, 3);
    CHECK(pos == 3 && other == 53 && got[2] == 2 && got[12] == 52, "positions of their own: %llu %llu", (unsigned long long)pos, (unsigned long long)other);

    /* what a wave's sample data looks like to the clone: Wine clones at the start of a
     * 'data' chunk and later reads exactly its size from there */
    {
        unsigned char riff[64];
        memset(riff, 0, sizeof(riff));
        memcpy(riff + 20, "data", 4); riff[24] = 8;
        for (i = 0; i < 8; i++) riff[28 + i] = (unsigned char)(0xA0 + i);
        pos = 28;
        n = clone_read(riff, sizeof(riff), &pos, got, 8);
        CHECK(n == 8 && got[0] == 0xA0 && got[7] == 0xA7, "the sample data: %u bytes, %#x..%#x", n, got[0], got[7]);
    }

    if (!fails) printf("ok\n");
    return fails != 0;
}
