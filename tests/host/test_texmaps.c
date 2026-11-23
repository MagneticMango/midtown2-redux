/* sources:
 * A surface the game reuses for another picture gets that picture's map, or none. */
#include "../../src/modules/vkr_texmaps.h"
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    enum { WALL = 11, ROAD = 22, SKY = 33 };
    CHECK(texmaps_on_name(0, 0, WALL, 1) == TEXMAPS_LOAD, "a new texture with a map");
    CHECK(texmaps_on_name(0, 0, SKY, 0) == TEXMAPS_NONE, "a new texture without");
    CHECK(texmaps_on_name(2, WALL, WALL, 1) == TEXMAPS_KEEP, "the same picture, map loaded: asked again (every frame in the test of guarded reads)");
    CHECK(texmaps_on_name(3, WALL, WALL, 1) == TEXMAPS_KEEP, "the same picture, map on its way");
    CHECK(texmaps_on_name(1, SKY, SKY, 0) == TEXMAPS_KEEP, "the same picture without a map");
    CHECK(texmaps_on_name(1, ROAD, ROAD, 1) == TEXMAPS_KEEP, "a road in whose picture nothing was found: not tried again");
    /* the surface now holds another picture */
    CHECK(texmaps_on_name(2, WALL, ROAD, 1) == TEXMAPS_LOAD, "a wall's surface becomes a road: the road's map, not the wall's windows");
    CHECK(texmaps_on_name(2, WALL, SKY, 0) == TEXMAPS_DROP, "a wall's surface becomes sky: the windows must go");
    CHECK(texmaps_on_name(3, WALL, SKY, 0) == TEXMAPS_DROP, "the same while the wall's map was still on its way");
    CHECK(texmaps_on_name(1, SKY, WALL, 1) == TEXMAPS_LOAD, "a surface without a map becomes a wall");
    CHECK(texmaps_on_name(1, SKY, ROAD, 0) == TEXMAPS_NONE, "none before, none now");
    if (!fails) printf("ok\n");
    return fails != 0;
}
