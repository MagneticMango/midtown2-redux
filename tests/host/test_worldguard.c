/* sources:
 * Which world matrices are fit to draw with (module worldguard, research 111): a police car's
 * wheels came with NaN or 10^36 in theirs and were drawn as sheets across the picture. */
#include "../../src/modules/worldguard.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    float m[16], id[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    int i;
    CHECK(world_sane(id), "identity");
    memcpy(m, id, sizeof(m)); m[12] = -2900.0f; m[13] = 120.0f; m[14] = 3100.0f; /* far out in a city, up a hill */
    CHECK(world_sane(m), "a far but real place");
    m[0] = m[5] = m[10] = 40.0f; /* a large prop scaled up */
    CHECK(world_sane(m), "a large scale");
    m[0] = -0.7071f; m[2] = 0.7071f; m[8] = -0.7071f; m[10] = -0.7071f; /* turned */
    CHECK(world_sane(m), "turned");
    for (i = 0; i < 16; i++) {
        memcpy(m, id, sizeof(m)); m[i] = NAN;
        CHECK(!world_sane(m), "NaN at %d", i);
        m[i] = INFINITY; CHECK(!world_sane(m), "infinity at %d", i);
        m[i] = -INFINITY; CHECK(!world_sane(m), "minus infinity at %d", i);
        m[i] = 1.3057717e36f; CHECK(!world_sane(m), "10^36 at %d (finite, as one wheel's)", i);
        m[i] = -5.7e33f; CHECK(!world_sane(m), "-10^33 at %d", i);
    }
    memcpy(m, id, sizeof(m)); m[0] = WORLD_LIMIT; CHECK(world_sane(m), "at the limit");
    m[0] = WORLD_LIMIT * 1.01f; CHECK(!world_sane(m), "past the limit");
    /* the test switch's broken matrix is caught, and it is the shape seen (finite, huge) */
    world_broken(id, m);
    CHECK(!world_sane(m) && isfinite(m[1]), "the test's broken matrix: caught, finite");
    {   /* a car's four wheels: placed, or one of them still random memory (research 111) */
        float w[4][12];
        int k;
        for (i = 0; i < 4; i++) for (k = 0; k < 12; k++) w[i][k] = (k % 4 == 0) ? 1.0f : 0.5f * (float)k - 400.0f;
        CHECK(wheels_placed(w), "four placed wheels");
        w[3][7] = NAN; CHECK(!wheels_placed(w), "the last wheel NaN");
        w[3][7] = 1.0f; w[0][0] = -2.79696e38f; CHECK(!wheels_placed(w), "the first wheel 10^38 (as the parked police car's)");
    }
    if (fails) return 1;
    printf("ok\n");
    return 0;
}
