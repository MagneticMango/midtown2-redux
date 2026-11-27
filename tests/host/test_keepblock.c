/* sources:
 * Kept shadow casters of the city's blocks (research 94): a kept piece of a block the game
 * draws this frame in another version is left out, one of the same version is not; for a
 * block not drawn, only its finest version casts; pieces of no block always cast. */
#include <stdio.h>
#include <stdlib.h>
#include "../../src/vkr/keepblock.h"

static int fails;
#define CHECK(c, what) do { if (!(c)) { printf("FAIL: %s\n", what); fails++; } } while (0)

int main(void)
{
    static kb_slot t[1024];
    uint32_t i;
    memset(t, 0, sizeof(t));

    /* the street seen from afar (frame 1, version 1), then stood in (frame 2, version 3) */
    kb_note(t, 1024, 0x1234, 1, 1);
    CHECK(!kb_skip(t, 1024, 0x1234, 1, 1), "frame 1: the coarse piece, of the version drawn, casts");
    kb_note(t, 1024, 0x1234, 3, 2);
    CHECK(kb_skip(t, 1024, 0x1234, 1, 2), "frame 2: the coarse piece is left out, the block is drawn fine");
    CHECK(!kb_skip(t, 1024, 0x1234, 3, 2), "frame 2: a fine piece the game left out still casts");
    /* frame 3: the block out of sight */
    CHECK(kb_skip(t, 1024, 0x1234, 1, 3), "frame 3, not drawn: the coarse version stays out");
    CHECK(!kb_skip(t, 1024, 0x1234, 3, 3), "frame 3, not drawn: the finest version casts");
    /* frame 4: from afar again, drawn coarse: its coarse pieces cast (the game's own do), fine ones not */
    kb_note(t, 1024, 0x1234, 0, 4);
    CHECK(!kb_skip(t, 1024, 0x1234, 0, 4), "frame 4: the version drawn casts");
    CHECK(kb_skip(t, 1024, 0x1234, 3, 4), "frame 4: the fine kept piece is left out while the block is drawn coarse");
    CHECK(kb_skip(t, 1024, 0x1234, 1, 4), "frame 4: another coarse version is left out");
    CHECK(!kb_skip(t, 1024, 0x1234, 3, 5), "frame 5, not drawn: the finest stays the finest");

    /* a block only ever seen coarse casts in that version when out of sight */
    kb_note(t, 1024, 0x777, 0, 1);
    CHECK(!kb_skip(t, 1024, 0x777, 0, 9), "a block known only coarse casts");
    /* unknown blocks and pieces of no block */
    CHECK(!kb_skip(t, 1024, 0x999, 2, 1), "a block never drawn: no rule");
    CHECK(!kb_skip(t, 1024, 0, 2, 1), "block 0 (standing objects): never left out");
    kb_note(t, 1024, 0, 3, 1);
    CHECK(!kb_skip(t, 1024, 0, 0, 1), "block 0 is never noted");
    CHECK(!kb_skip(t, 1024, 0x1234, 7, 2), "a version out of range: no rule");

    /* a full table refuses new blocks and keeps the old */
    {
        static kb_slot s[8];
        memset(s, 0, sizeof(s));
        for (i = 1; i <= 12; i++) kb_note(s, 8, i * 16, 3, 1);
        for (i = 1; i <= 8; i++) CHECK(kb_find(s, 8, i * 16, 0) != NULL, "the first eight blocks are in the full table");
        CHECK(kb_find(s, 8, 9 * 16, 0) == NULL, "the ninth found no room");
        CHECK(!kb_skip(s, 8, 9 * 16, 0, 2), "a block without room: no rule");
    }
    if (fails) return 1;
    printf("ok\n");
    return 0;
}
