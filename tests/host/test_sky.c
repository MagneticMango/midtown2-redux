/* sources:
 * The sky's and the haze's plain logic (research 88): with both options off every value
 * the shaders get is 0 (they then leave the picture alone); the clear sky is darker and
 * bluer overhead than at the horizon and brighter round the sun than away from it; its
 * horizon at right angles to the sun is as bright as the game's haze colour; a low sun
 * makes the horizon under it warmer than overhead; daylight is told from the game's sun by
 * its colour (the moon is higher than the morning sun); no disc and no blue sky at night,
 * in fog and in rain; the haze is off when its strength is 0 and thins with height. */
#include "../../src/vkr/sky.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* the game's lights as logged at the Golden Gate mark (research 88): the sun the frame takes, its colour, the haze colour */
static const float noon_travel[3] = { -0.22f, -0.84f, -0.49f }, noon_colour[3] = { 0.95f, 0.90f, 1.00f };
static const float morning_travel[3] = { -0.58f, -0.20f, 0.79f }, morning_colour[3] = { 0.90f, 0.90f, 0.80f };
static const float night_travel[3] = { -0.46f, -0.38f, 0.80f }, night_colour[3] = { 0.40f, 0.60f, 1.00f };
static const float noon_fog[3] = { 0.63f, 0.67f, 0.78f };

static void unit(float v[3]) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); v[0] /= l; v[1] /= l; v[2] /= l; }
static float blueness(const float c[3]) { return c[2] / (c[0] + c[1] + c[2]); }
static float warmth(const float c[3]) { return c[0] / (c[2] + 1e-6f); }

int main(void)
{
    float e[SKY_SLOTS][4], z[3], h[3], rgb[3];
    int i, j;

    /* off: all zero */
    sky_values(0.0f, 0.0f, noon_travel, noon_colour, 0, noon_fog, e);
    for (i = 0; i < SKY_SLOTS; i++) for (j = 0; j < 4; j++) CHECK(e[i][j] == 0.0f, "off: e[%d][%d] = %g", i, j, (double)e[i][j]);

    /* daylight: noon and morning are day, the game's night light (blue, dim, 38 % downward) is not */
    CHECK(sky_daylight(noon_travel, noon_colour) > 0.95f, "noon daylight %g", (double)sky_daylight(noon_travel, noon_colour));
    CHECK(sky_daylight(morning_travel, morning_colour) > 0.95f, "morning daylight %g", (double)sky_daylight(morning_travel, morning_colour));
    CHECK(sky_daylight(night_travel, night_colour) < 0.05f, "night daylight %g", (double)sky_daylight(night_travel, night_colour));

    /* noon, clear: zenith darker and bluer than the horizon away from the sun */
    sky_values(1.0f, 1.0f, noon_travel, noon_colour, 0, noon_fog, e);
    {
        float up[3] = { 0.0f, 1.0f, 0.0f }, away[3] = { -e[0][0], 0.0f, -e[0][2] }, zen[3], hor[3];
        unit(away);
        sky_clear(e, up, zen); sky_clear(e, away, hor);
        CHECK(sky_lum(zen) < sky_lum(hor), "noon: zenith %g as bright as the horizon away from the sun %g", (double)sky_lum(zen), (double)sky_lum(hor));
        CHECK(blueness(zen) > blueness(hor) + 0.03f, "noon: zenith blueness %g, horizon %g", (double)blueness(zen), (double)blueness(hor));
        CHECK(blueness(zen) > 0.40f, "noon: the zenith is not blue: %g %g %g", (double)zen[0], (double)zen[1], (double)zen[2]);
    }
    /* brighter round the sun than 90 degrees from it, at the same height */
    {
        float near[3], far[3], a[3], b[3];
        near[0] = e[0][0]; near[1] = e[0][1] * 0.8f; near[2] = e[0][2]; unit(near); /* about 10 degrees below the sun */
        far[0] = -e[0][2]; far[1] = near[1]; far[2] = e[0][0]; unit(far);
        sky_clear(e, near, a); sky_clear(e, far, b);
        CHECK(sky_lum(a) > 1.5f * sky_lum(b), "noon: near the sun %g, away %g", (double)sky_lum(a), (double)sky_lum(b));
    }
    /* the horizon at right angles to the sun is as bright as the game's haze colour */
    {
        float side[3] = { e[0][2], 0.0f, -e[0][0] }, f[3] = { sky_linear(noon_fog[0]), sky_linear(noon_fog[1]), sky_linear(noon_fog[2]) };
        unit(side);
        sky_clear(e, side, rgb);
        CHECK(fabsf(sky_lum(rgb) / (SKY_ANCHOR * sky_lum(f)) - 1.0f) < 0.01f, "anchor: %g against %g", (double)sky_lum(rgb), (double)sky_lum(f));
        CHECK(fabsf(e[6][3] - SKY_CAP * SKY_ANCHOR * sky_lum(f)) < 1e-5f, "cap %g", (double)e[6][3]);
    }
    /* noon clear: the sky on, the sun's disc on, the haze on, the fog follows the sky */
    CHECK(e[0][3] > 0.95f && e[5][2] > 0.95f && e[6][0] > 0.0f && e[6][2] > 0.0f && e[6][3] > 0.0f, "noon values %g %g %g %g %g", (double)e[0][3], (double)e[5][2], (double)e[6][0], (double)e[6][2], (double)e[6][3]);
    /* the sky alone: no haze */
    sky_values(1.0f, 0.0f, noon_travel, noon_colour, 0, noon_fog, e);
    CHECK(e[0][3] > 0.95f && e[6][0] == 0.0f && e[6][2] == 0.0f, "sky alone: %g %g %g", (double)e[0][3], (double)e[6][0], (double)e[6][2]);
    /* the haze alone: the game's sky and fog colour stay */
    sky_values(0.0f, 1.0f, noon_travel, noon_colour, 0, noon_fog, e);
    CHECK(e[0][3] == 0.0f && e[5][2] == 0.0f && e[6][3] > 0.0f && e[6][0] > 0.0f && e[5][3] > 0.95f, "haze alone: %g %g %g %g %g", (double)e[0][3], (double)e[5][2], (double)e[6][3], (double)e[6][0], (double)e[5][3]);

    /* morning: a low sun warms the horizon under it more than the zenith */
    sky_values(1.0f, 1.0f, morning_travel, morning_colour, 0, noon_fog, e);
    {
        float under[3] = { e[0][0], 0.02f, e[0][2] };
        unit(under);
        z[0] = 0.0f; z[1] = 1.0f; z[2] = 0.0f;
        sky_clear(e, under, h); sky_clear(e, z, rgb);
        CHECK(warmth(h) > 1.3f * warmth(rgb), "morning: under the sun %g %g %g, zenith %g %g %g", (double)h[0], (double)h[1], (double)h[2], (double)rgb[0], (double)rgb[1], (double)rgb[2]);
    }

    /* night, fog, rain: no blue sky, no disc */
    sky_values(1.0f, 1.0f, night_travel, night_colour, 0, noon_fog, e);
    CHECK(e[0][3] < 0.05f && e[5][2] < 0.05f && e[5][3] < 0.05f, "night: sky %g, disc %g, model in the haze %g", (double)e[0][3], (double)e[5][2], (double)e[5][3]);
    CHECK(e[6][0] > 0.0f, "night: the haze stays (dimming, in the haze colour)");
    for (i = 2; i <= 3; i++) {
        sky_values(1.0f, 1.0f, noon_travel, noon_colour, i, noon_fog, e);
        CHECK(e[0][3] == 0.0f && e[5][2] == 0.0f && e[5][3] == 0.0f, "weather %d: sky %g, disc %g", i, (double)e[0][3], (double)e[5][2]);
    }
    /* cloudy: half the blue, little sun, thicker haze */
    {
        float clear_haze;
        sky_values(1.0f, 1.0f, noon_travel, noon_colour, 0, noon_fog, e); clear_haze = e[6][0];
        sky_values(1.0f, 1.0f, noon_travel, noon_colour, 1, noon_fog, e);
        CHECK(e[0][3] > 0.3f && e[0][3] < 0.7f && e[5][2] < 0.5f && e[6][0] > clear_haze, "cloudy: %g %g %g", (double)e[0][3], (double)e[5][2], (double)e[6][0]);
    }
    /* strength scales the haze, the sky's share is at most 1 */
    {
        float one;
        sky_values(1.0f, 1.0f, noon_travel, noon_colour, 0, noon_fog, e); one = e[6][0];
        sky_values(2.0f, 2.0f, noon_travel, noon_colour, 0, noon_fog, e);
        CHECK(fabsf(e[6][0] - 2.0f * one) < 1e-9f && e[0][3] <= 1.0f, "strength: %g %g, sky %g", (double)e[6][0], (double)one, (double)e[0][3]);
    }
    /* no sun known: night as far as the sky goes, nothing undefined */
    {
        const float none[3] = { 0.0f, 0.0f, 0.0f };
        sky_values(1.0f, 1.0f, none, noon_colour, 0, noon_fog, e);
        for (i = 0; i < SKY_SLOTS; i++) for (j = 0; j < 4; j++) CHECK(isfinite(e[i][j]), "no sun: e[%d][%d] not finite", i, j);
        CHECK(e[0][3] == 0.0f, "no sun: sky %g", (double)e[0][3]);
    }
    /* every direction, also below the horizon and straight at the sun: finite and not negative */
    sky_values(1.0f, 1.0f, morning_travel, morning_colour, 0, noon_fog, e);
    for (i = 0; i < 200; i++) {
        float a = (float)i * 0.37f, b = (float)(i % 19) / 9.0f - 1.0f, v[3] = { cosf(a), b, sinf(a) };
        if (i == 0) { v[0] = e[0][0]; v[1] = e[0][1]; v[2] = e[0][2]; }
        unit(v);
        sky_clear(e, v, rgb);
        CHECK(isfinite(rgb[0]) && isfinite(rgb[1]) && isfinite(rgb[2]) && rgb[0] >= 0.0f && rgb[1] >= 0.0f && rgb[2] >= 0.0f, "direction %d: %g %g %g", i, (double)rgb[0], (double)rgb[1], (double)rgb[2]);
    }

    /* a clear day at 100 %: from the camera at the mark (27 m up) a surface 600 m away (the game's
     * fog starts there) keeps 87 to 95 % of its light (75 to 90 % until research 92 halved the thickness), blue less than red; one 10 m away all but 1 % */
    {
        float t[3], m;
        sky_values(0.0f, 1.0f, noon_travel, noon_colour, 0, noon_fog, e);
        sky_haze_through(e, 27.0f, 20.0f, 600.0f, t);
        m = (t[0] + t[1] + t[2]) / 3.0f;
        CHECK(m > 0.87f && m < 0.95f && t[2] < t[0], "600 m: %g %g %g", (double)t[0], (double)t[1], (double)t[2]);
        sky_haze_through(e, 27.0f, 20.0f, 10.0f, t);
        CHECK(t[2] > 0.99f, "10 m: %g", (double)t[2]);
        sky_values(0.0f, 0.0f, noon_travel, noon_colour, 0, noon_fog, e);
        sky_haze_through(e, 27.0f, 20.0f, 600.0f, t);
        CHECK(t[0] == 1.0f && t[1] == 1.0f && t[2] == 1.0f, "off: %g %g %g", (double)t[0], (double)t[1], (double)t[2]);
    }
    /* a low sun: the model's share in the sky small (the game's dawn and dusk stay), its disc and glow full */
    sky_values(1.0f, 0.0f, morning_travel, morning_colour, 0, noon_fog, e);
    CHECK(e[0][3] < 0.1f && e[5][2] > 0.95f, "morning: share %g, disc %g", (double)e[0][3], (double)e[5][2]);

    /* the haze's path: as long as d at sea level on the level; thinner from higher up; more looking down into it */
    CHECK(fabsf(sky_haze_path(0.0f, 0.0f, 1000.0f, 600.0f) - 1000.0f) < 0.01f, "level at sea level: %g", (double)sky_haze_path(0.0f, 0.0f, 1000.0f, 600.0f));
    CHECK(sky_haze_path(100.0f, 100.0f, 1000.0f, 600.0f) < 0.9f * sky_haze_path(0.0f, 0.0f, 1000.0f, 600.0f), "higher up thinner");
    CHECK(sky_haze_path(100.0f, 0.0f, 1000.0f, 600.0f) > sky_haze_path(100.0f, 100.0f, 1000.0f, 600.0f), "looking down into thicker air");
    CHECK(fabsf(sky_haze_path(50.0f, 50.0005f, 300.0f, 600.0f) - sky_haze_path(50.0f, 50.0f, 300.0f, 600.0f)) < 0.01f, "continuous at level");
    CHECK(sky_haze_path(0.0f, 0.0f, 0.0f, 600.0f) == 0.0f, "no distance, no haze");

    /* research 92 (the owner, 2026-11-27: the sky dull, the colours washed out): the sky keeps
     * the game's colour and takes only its light from the model; the haze puts each part of
     * the air's own colour in place of what it dims */
    {
        float game[3] = { 0.112f, 0.211f, 0.527f }; /* the game's noon blue at the mark, 94 126 192, as linear light */
        float fl[3], ref[3], sun_side[3], away[3], over[3] = { 0.0f, 1.0f, 0.0f }, a[3], b[3], c[3], k;
        for (i = 0; i < 3; i++) fl[i] = sky_linear(noon_fog[i]);
        sky_values(1.0f, 1.0f, noon_travel, noon_colour, 0, noon_fog, e);
        /* the reference direction: 10 degrees up at right angles to the sun: the game's colour as it is */
        sky_reference(e, ref);
        sky_shaped(e, game, ref, a);
        for (i = 0; i < 3; i++) CHECK(fabsf(a[i] - game[i]) < 1e-4f, "reference direction: %g against %g", (double)a[i], (double)game[i]);
        CHECK(fabsf(ref[1] - 0.1736f) < 1e-3f && fabsf(ref[0] * e[0][0] + ref[2] * e[0][2]) < 1e-4f, "reference %g %g %g", (double)ref[0], (double)ref[1], (double)ref[2]);
        /* the colour stays the game's (its channels in the same ratio) everywhere */
        sun_side[0] = e[0][0]; sun_side[1] = 0.17f; sun_side[2] = e[0][2]; unit(sun_side);
        away[0] = -e[0][0]; away[1] = 0.17f; away[2] = -e[0][2]; unit(away);
        sky_shaped(e, game, sun_side, b); sky_shaped(e, game, away, c);
        for (i = 0; i < 3; i++) CHECK(fabsf(b[i] / b[2] - game[i] / game[2]) < 1e-4f && fabsf(c[i] / c[2] - game[i] / game[2]) < 1e-4f, "the game's colour ratio changed: %g %g against %g", (double)(b[i] / b[2]), (double)(c[i] / c[2]), (double)(game[i] / game[2]));
        /* the model's light: brighter towards the sun than away from it, deeper overhead, within the limits */
        CHECK(sky_lum(b) > 1.2f * sky_lum(c), "towards the sun %g, away %g", (double)sky_lum(b), (double)sky_lum(c));
        sky_shaped(e, game, over, a);
        CHECK(sky_lum(a) < sky_lum(game), "overhead %g, the game's %g", (double)sky_lum(a), (double)sky_lum(game));
        for (i = 0; i < 3; i++) { k = b[i] / game[i]; CHECK(k >= SKY_SHAPE_LOW - 1e-4f && k <= SKY_SHAPE_HIGH + 1e-4f, "factor %g outside the limits", (double)k); }
        /* the haze's own light: bluer than the haze colour where the air's molecules count (a short
         * path in clear air), the haze colour where the aerosols do; each part alone its own colour */
        {
            float blue[3], tr[3], air[3], t2[3];
            float dir30[3] = { 0.0f, 0.5f, 0.866f };
            sky_clear(e, dir30, blue);
            for (i = 0; i < 3; i++) tr[i] = sky_rayleigh[i] * e[6][2] * 500.0f;
            sky_air(blue, fl, tr, e[6][0] * sky_haze_path(2.0f, 2.0f, 500.0f, e[6][1]), air);
            CHECK(blueness(air) > blueness(fl) + 0.02f, "500 m of clear air: in-scatter %g %g %g, haze colour %g %g %g", (double)air[0], (double)air[1], (double)air[2], (double)fl[0], (double)fl[1], (double)fl[2]);
            for (i = 0; i < 3; i++) t2[i] = 0.0f;
            sky_air(blue, fl, tr, 0.0f, air);
            for (i = 0; i < 3; i++) CHECK(fabsf(air[i] - blue[i]) < 1e-5f, "molecules alone: %g against %g", (double)air[i], (double)blue[i]);
            sky_air(blue, fl, t2, 1.0f, air);
            for (i = 0; i < 3; i++) CHECK(fabsf(air[i] - fl[i]) < 1e-5f, "aerosols alone: %g against %g", (double)air[i], (double)fl[i]);
            sky_air(blue, fl, t2, 0.0f, air);
            for (i = 0; i < 3; i++) CHECK(fabsf(air[i] - fl[i]) < 1e-5f, "no air: the haze colour %g", (double)air[i]);
        }
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
