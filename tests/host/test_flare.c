/* sources:
 * The lens flare's plain logic (research 97): off, at night, in fog and rain nothing; the sun
 * is found on the picture where a camera looking at it sees it (the middle when straight
 * ahead, to the right when to the right, nothing when behind), inside a view that covers part
 * of the picture; cloudy weather weakens it; a sun far off the picture gives none; a ghost is
 * a disc with a crisp edge and a brighter rim. */
#include "../../src/vkr/flare.h"
#include <math.h>
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const float day_colour[3] = { 0.95f, 0.90f, 1.00f }, night_colour[3] = { 0.40f, 0.60f, 1.00f };

int main(void)
{
    /* a camera at the origin looking along -z, row vectors: clip = (x f, y f, ., -z) */
    const float f = 1.5f;
    float m[16] = { 0 }, vp[4] = { 0.0f, 0.0f, 1.0f, 1.0f }, e[4], u, v;
    float ahead[3] = { 0.0f, -0.5f, 1.0f };   /* travels away from the camera, downwards: the sun ahead and up */
    float right[3] = { -0.2f, -0.5f, 1.0f }, behind[3] = { 0.0f, -0.5f, -1.0f }, none[3] = { 0.0f, 0.0f, 0.0f };
    m[0] = f; m[5] = f; m[10] = -1.0f; m[11] = -1.0f; m[14] = -0.1f;

    CHECK(flare_sun(m, vp, ahead, &u, &v) && fabsf(u - 0.5f) < 1e-6f && fabsf(v - (0.5f - 0.5f * f * 0.5f)) < 1e-5f, "ahead: %g %g", (double)u, (double)v);
    CHECK(flare_sun(m, vp, right, &u, &v) && fabsf(u - (0.5f + 0.5f * f * 0.2f)) < 1e-5f, "to the right: %g", (double)u);
    CHECK(!flare_sun(m, vp, behind, &u, &v), "behind");
    CHECK(!flare_sun(m, vp, none, &u, &v), "not known");
    {   /* a view in the right half of the picture */
        float half[4] = { 0.5f, 0.0f, 0.5f, 1.0f };
        CHECK(flare_sun(m, half, ahead, &u, &v) && fabsf(u - 0.75f) < 1e-6f, "the view's place: %g", (double)u);
    }

    /* off, at night, in fog and rain: nothing */
    flare_values(0.0f, ahead, day_colour, 0, m, vp, e);
    CHECK(e[0] == 0.0f && e[3] == 0.0f, "off: %g", (double)e[0]);
    flare_values(1.0f, ahead, night_colour, 0, m, vp, e);
    CHECK(e[0] == 0.0f, "night: %g", (double)e[0]);
    flare_values(1.0f, ahead, day_colour, 2, m, vp, e);
    CHECK(e[0] == 0.0f, "fog: %g", (double)e[0]);
    flare_values(1.0f, ahead, day_colour, 3, m, vp, e);
    CHECK(e[0] == 0.0f, "rain: %g", (double)e[0]);
    /* by day, clear: on, where the sun is */
    flare_values(1.0f, ahead, day_colour, 0, m, vp, e);
    CHECK(e[0] > 0.9f && fabsf(e[1] - 0.5f) < 1e-6f && e[3] == 0.0f, "clear: %g at %g %g", (double)e[0], (double)e[1], (double)e[2]);
    {
        float clear = e[0];
        flare_values(1.0f, ahead, day_colour, 1, m, vp, e);
        CHECK(e[0] > 0.0f && e[0] < 0.5f * clear, "cloudy: %g", (double)e[0]);
    }
    /* the sun far off the picture: none */
    {
        float far[3] = { -2.0f, -0.5f, 1.0f };
        flare_values(1.0f, far, day_colour, 0, m, vp, e);
        CHECK(e[0] == 0.0f, "far off the picture: %g", (double)e[0]);
    }

    /* a ghost: crisp, a brighter rim, nothing outside */
    CHECK(flare_ghost(0.0f, 0.1f) == 1.0f && flare_ghost(0.09f, 0.1f) > 1.0f && flare_ghost(0.1f, 0.1f) == 0.0f && flare_ghost(0.2f, 0.1f) == 0.0f, "ghost");
    { float a, r, t[3]; flare_ghost_info(3, &a, &r, t); CHECK(FLARE_GHOSTS == 5 && a > 1.0f && r < 0.15f && t[2] > t[1], "ghosts"); }
    if (!fails) printf("ok\n");
    return fails != 0;
}
