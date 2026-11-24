/* sources:
 * Which glows are the lamps of a police car's light bar, and how bright they are. */
#include "../../src/modules/sirenglow.h"
#include <stdio.h>
#include <math.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    /* the colours the game uses (glow report, run veh, 2026-11-24) */
    CHECK(siren_colour(121, 12, 12) == SIREN_RED, "the red lamp");
    CHECK(siren_colour(8, 0, 121) == SIREN_BLUE, "the blue lamp");
    /* headlights: white, and the dimmed warm white of traffic */
    CHECK(siren_colour(242, 242, 242) == SIREN_NONE, "a white headlight");
    CHECK(siren_colour(120, 117, 101) == SIREN_NONE, "a dimmed headlight");
    CHECK(siren_colour(255, 255, 255) == SIREN_NONE, "full white");
    CHECK(siren_colour(0, 0, 0) == SIREN_NONE, "black");
    CHECK(siren_colour(20, 1, 1) == SIREN_NONE, "too dark to be a lamp");
    CHECK(siren_colour(200, 150, 40) == SIREN_NONE, "amber is not red");
    CHECK(siren_pulse(0.0f) == 0.0f, "a lamp that is off");
    CHECK(siren_pulse(-1.0f) == 0.0f, "never negative");
    CHECK(siren_pulse(1.36f) == 1.0f, "a lamp at full size");
    CHECK(siren_pulse(0.65f) > 0.49f && siren_pulse(0.65f) < 0.51f, "half way");
    /* a lamp of a bar read from the game: how much of it points at the camera */
    {
        float dir[3] = { 1, 0, 0 }, at[3] = { 10, 0, 0 }, side[3] = { 0, 0, 10 }, behind[3] = { -10, 0, 0 }, diag[3] = { 10, 0, 10 }, none[3] = { 0, 0, 0 };
        CHECK(siren_facing(dir, at, 3.0f) > 0.999f, "pointing at the camera: full");
        CHECK(siren_facing(dir, side, 3.0f) == 0.0f, "side on: dark");
        CHECK(siren_facing(dir, behind, 3.0f) == 0.0f, "pointing away: dark");
        CHECK(fabsf(siren_facing(dir, diag, 3.0f) - 0.35355f) < 1e-3f, "45 degrees with exponent 3: cos cubed, got %f", siren_facing(dir, diag, 3.0f));
        CHECK(fabsf(siren_facing(dir, diag, 0.0f) - 1.0f) < 1e-6f, "exponent 0: all round in front");
        CHECK(siren_facing(dir, none, 3.0f) == 1.0f, "the camera in the lamp");
    }
    /* the strobing headlights' beam */
    CHECK(siren_beam(0.0f, 1) > 0.4f && siren_beam(0.0f, 1) < 0.5f, "at night the dipped beam stays between flashes");
    CHECK(siren_beam(1.0f, 1) > 1.2f, "a flash goes above an ordinary beam");
    CHECK(siren_beam(0.0f, 0) == 0.0f, "by day nothing between flashes");
    CHECK(siren_beam(1.0f, 0) > 0.0f && siren_beam(1.0f, 0) < 0.3f, "by day a flash is faint");
    CHECK(siren_beam(5.0f, 1) == siren_beam(1.0f, 1) && siren_beam(-1.0f, 0) == 0.0f, "kept within bounds");
    if (!fails) printf("ok\n");
    return fails != 0;
}
