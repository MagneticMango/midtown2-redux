/* sources:
 * The distance fog reshaped (research 95): off, it is the game's linear fog; on, a surface
 * half way through the fog's range is seen far more clearly, the end of the range stays all
 * fog, low fog leaves the hills clearer than the water, and in fog and rain nothing changes. */
#include <stdio.h>
#include <math.h>
#include "../../src/vkr/fog.h"

static int fails;
#define CHECK(c, what) do { if (!(c)) { printf("FAIL: %s\n", what); fails++; } } while (0)
#define NEAR(a, b, eps) (fabsf((a) - (b)) <= (eps))

int main(void)
{
    float e[4], g;
    /* off: exactly the game's */
    fog_values(0.0f, 1.0f, 0, e);
    CHECK(e[0] == 0.0f && e[1] == 0.0f, "off: every value 0");
    for (g = 0.0f; g <= 1.0f; g += 0.125f) CHECK(NEAR(fog_seen(g, 50.0f, e), g, 1e-6f), "off: the game's visibility unchanged");

    /* on, not low */
    fog_values(1.0f, 0.0f, 0, e);
    CHECK(e[0] == 1.0f && e[1] == 0.0f, "on: strength 1, no low share");
    CHECK(NEAR(fog_seen(1.0f, 0.0f, e), 1.0f, 1e-6f), "before the fog starts: all seen");
    CHECK(fog_seen(0.0f, 0.0f, e) < 1e-6f, "at the fog's end: nothing seen (the edge stays hidden)");
    CHECK(fog_seen(0.02f, 0.0f, e) < 0.05f, "close to the end: next to nothing seen");
    CHECK(NEAR(fog_seen(0.5f, 0.0f, e), 0.875f, 1e-4f), "half way: 0.875 seen against the game's 0.5");
    /* research 109: the game stops drawing at about three quarters of its fog (the Golden Gate's
     * deck at 900 m of 600 to 1000): from half the range the game's own fog comes back, from three
     * quarters it is the game's, so that its edge shows no more than in the game */
    CHECK(fog_seen(0.6f, 0.0f, e) > 0.6f + 0.3f, "two fifths of the way: far clearer than the game's");
    CHECK(NEAR(fog_seen(0.25f, 0.0f, e), 0.25f, 1e-4f), "three quarters of the way: the game's (where it stops drawing)");
    CHECK(NEAR(fog_seen(0.1f, 0.0f, e), 0.1f, 1e-4f), "beyond: the game's");
    CHECK(fog_seen(0.4f, 0.0f, e) > 0.4f + 0.1f && fog_seen(0.4f, 0.0f, e) < 0.875f, "between: on its way back to the game's");
    fog_values(1.0f, 1.0f, 1, e);
    CHECK(NEAR(fog_seen(0.25f, 300.0f, e), 0.25f, 1e-4f), "low fog: on a hill too the game's from three quarters on");
    fog_values(1.0f, 0.0f, 0, e);
    {
        float last = 2.0f; int monotone = 1;
        for (g = 1.0f; g >= 0.0f; g -= 0.01f) { float s = fog_seen(g, 0.0f, e); if (s > last + 1e-6f) monotone = 0; last = s; }
        CHECK(monotone, "farther is never clearer");
    }
    /* low fog: the hills clearer than the water, the end still hidden */
    fog_values(1.0f, 1.0f, 1, e);
    CHECK(e[1] == 1.0f, "cloudy: on");
    CHECK(fog_seen(0.4f, 120.0f, e) > fog_seen(0.4f, 0.0f, e) + 0.05f, "low fog: a hill at 120 m clearer than the water");
    CHECK(fog_seen(0.0f, 300.0f, e) < 1e-6f, "low fog: the end hidden on a hill too");
    CHECK(NEAR(fog_seen(0.6f, 0.0f, e), fog_seen(0.6f, -5.0f, e), 1e-6f), "below the water's level as at it");
    /* the weather's own fog stays */
    fog_values(1.0f, 1.0f, 2, e);
    CHECK(e[0] == 0.0f, "foggy: the game's fog as it is");
    fog_values(1.0f, 1.0f, 3, e);
    CHECK(e[0] == 0.0f, "raining: the game's fog as it is");
    fog_values(1.0f, 0.5f, -1, e);
    CHECK(e[0] == 1.0f && e[1] == 0.5f, "weather not known: as clear");
    if (fails) return 1;
    printf("ok\n");
    return 0;
}
