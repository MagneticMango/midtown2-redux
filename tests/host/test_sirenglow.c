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
    {   /* headlamps turning with the siren (research 78): a car at the origin facing -z, two
         * lamps turned by opposite angles; the camera 10 m ahead of it or to its right */
        float ahead[3] = { 0, 0, -10 }, right[3] = { 10, 0, 0 }, ex[2] = { 4, 4 };
        float zero[2] = { 0, 0 }, half[2] = { 3.14159265f, -3.14159265f }, quarter[2] = { 1.5707963f, -1.5707963f };
        float t, most = 0.0f, least = 1.0f, first_peak = -1.0f;
        CHECK(fabsf(siren_headlamps(0, -1, zero, ex, ahead) - 1.0f) < 1e-4f, "both lamps forward, camera ahead: full flash");
        CHECK(siren_headlamps(0, -1, half, ex, ahead) < 1e-4f, "both lamps turned back: dark");
        /* turned a quarter each way: one faces the camera on the right, the other away */
        { float p = siren_headlamps(0, -1, quarter, ex, right); CHECK(fabsf(p - 0.5f) < 1e-3f, "one lamp of two towards the camera on the right: half (%g)", p); }
        /* turning at the game's rate, sampled at 60 frames a second: it flashes, with the period of the turn */
        for (t = 0.0f; t < 0.5f; t += 1.0f / 60.0f) {
            float a[2] = { SIREN_TURN * t, -SIREN_TURN * t }, p = siren_headlamps(0, -1, a, ex, right);
            if (p > most) most = p;
            if (p < least) least = p;
            if (p > 0.45f && first_peak < 0.0f) first_peak = t;
        }
        CHECK(most > 0.45f && least < 0.05f, "a camera to the side sees flashes: %g to %g", least, most);
        CHECK(fabsf(6.2831853f / SIREN_TURN - 0.148f) < 0.002f, "one turn in about nine frames at 60 a second (%g s)", 6.2831853f / SIREN_TURN);
        CHECK(first_peak >= 0.0f && first_peak < 0.1f, "the first flash within the first turn (%g s)", first_peak);
    }

    if (!fails) printf("ok\n");
    return fails != 0;
}
