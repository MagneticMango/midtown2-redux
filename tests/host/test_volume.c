/* sources:
 * Volumetric light's plain logic (research 96): only in the game's fog and rain; off, in clear
 * or cloudy weather, nothing; the sun's part only by day in fog with sun shadows; the lights'
 * factor follows the fog's density (thicker fog, more); the fall-off's closed-form integral
 * matches a sum of small steps; the part of a line inside a light's cone matches testing
 * points one by one, for lines from many places and in many directions. */
#include "../../src/vkr/volume.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* the game's lights as logged at the Golden Gate mark (research 88) */
static const float noon_travel[3] = { -0.22f, -0.84f, -0.49f }, noon_colour[3] = { 0.95f, 0.90f, 1.00f };
static const float night_travel[3] = { -0.46f, -0.38f, 0.80f }, night_colour[3] = { 0.40f, 0.60f, 1.00f };

static float rnd(void) { return (float)rand() / (float)RAND_MAX; }
static void unit(float v[3]) { float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); v[0] /= l; v[1] /= l; v[2] /= l; }

int main(void)
{
    float e[4];
    int i, w;

    /* off, clear, cloudy: nothing */
    vol_values(0.0f, 2, 150.0f, 1.0f, 120.0f, noon_travel, noon_colour, e);
    CHECK(e[0] == 0.0f && e[1] == 0.0f, "off: %g %g", (double)e[0], (double)e[1]);
    for (w = 0; w <= 1; w++) {
        vol_values(1.0f, w, 150.0f, 1.0f, 120.0f, noon_travel, noon_colour, e);
        CHECK(e[0] == 0.0f && e[1] == 0.0f, "weather %d: %g %g", w, (double)e[0], (double)e[1]);
    }
    /* fog by day: the sun's part and the lights'; the lights' factor 3 / end / 4 */
    vol_values(1.0f, 2, 150.0f, 0.5f, 120.0f, noon_travel, noon_colour, e);
    CHECK(e[0] > 0.0f && e[0] <= VOL_SUN_SHARE && e[2] == 120.0f && e[3] == VOL_STEPS, "fog by day: %g, reach %g", (double)e[0], (double)e[2]);
    CHECK(fabsf(e[1] - 3.0f / 150.0f / 4.0f * VOL_LIGHT_GAIN) < 1e-7f, "the lights' factor %g", (double)e[1]);
    /* thicker fog, more; strength scales the lights */
    {
        float thin;
        vol_values(1.0f, 2, 300.0f, 0.5f, 120.0f, noon_travel, noon_colour, e); thin = e[1];
        vol_values(1.0f, 2, 100.0f, 0.5f, 120.0f, noon_travel, noon_colour, e);
        CHECK(e[1] > 2.5f * thin, "thicker fog %g, thinner %g", (double)e[1], (double)thin);
        vol_values(3.0f, 2, 100.0f, 0.5f, 120.0f, noon_travel, noon_colour, e);
        CHECK(fabsf(e[1] - 3.0f * 3.0f / 100.0f / 4.0f * VOL_LIGHT_GAIN) < 1e-6f && e[0] <= VOL_SUN_SHARE, "strength 3: %g, the sun %g", (double)e[1], (double)e[0]);
    }
    /* fog at night: the lights only; rain: the lights only; fog without sun shadows: the lights only */
    vol_values(1.0f, 2, 150.0f, 0.5f, 120.0f, night_travel, night_colour, e);
    CHECK(e[0] == 0.0f && e[1] > 0.0f, "fog at night: %g %g", (double)e[0], (double)e[1]);
    vol_values(1.0f, 3, 150.0f, 1.0f, 120.0f, noon_travel, noon_colour, e);
    CHECK(e[0] == 0.0f && e[1] > 0.0f, "rain: %g %g", (double)e[0], (double)e[1]);
    vol_values(1.0f, 2, 150.0f, 0.0f, 120.0f, noon_travel, noon_colour, e);
    CHECK(e[0] == 0.0f && e[1] > 0.0f && e[2] == 0.0f, "no shadows: %g %g", (double)e[0], (double)e[1]);
    vol_values(1.0f, 2, 0.0f, 1.0f, 120.0f, noon_travel, noon_colour, e);
    CHECK(e[0] == 0.0f && e[1] == 0.0f, "no fog range: %g %g", (double)e[0], (double)e[1]);

    /* the fall-off's integral against small steps */
    for (i = 0; i < 200; i++) {
        float a2 = rnd() * 400.0f, tc = rnd() * 200.0f - 50.0f, s = 0.5f + rnd() * 20.0f, t0 = rnd() * 50.0f, t1 = t0 + rnd() * 150.0f;
        double sum = 0.0; int k, n = 20000;
        for (k = 0; k < n; k++) { double t = t0 + (t1 - t0) * (k + 0.5) / n, d2 = a2 + (t - tc) * (t - tc); sum += (t1 - t0) / (double)n / (1.0 + d2 / (s * s)); }
        CHECK(fabs(vol_point(a2, tc, s, t0, t1) - sum) < 1e-3 * sum + 1e-5, "integral %d: %g against %g", i, (double)vol_point(a2, tc, s, t0, t1), sum);
    }
    CHECK(vol_point(1.0f, 5.0f, 3.0f, 10.0f, 10.0f) == 0.0f && vol_point(1.0f, 5.0f, 3.0f, 10.0f, 2.0f) == 0.0f, "an empty piece");
    CHECK(vol_point(1.0f, 5.0f, 0.0f, 0.0f, 10.0f) == 0.0f, "no size");
    /* passing right through a light, the line long: about pi x size */
    CHECK(fabsf(vol_point(0.0f, 500.0f, 4.0f, 0.0f, 1000.0f) - 3.14159265f * 4.0f) < 0.1f, "through: %g", (double)vol_point(0.0f, 500.0f, 4.0f, 0.0f, 1000.0f));

    /* the cone: against testing points one by one */
    srand(7);
    for (i = 0; i < 3000; i++) {
        float p[3] = { rnd() * 40.0f - 20.0f, rnd() * 10.0f, rnd() * 40.0f - 20.0f }, a[3] = { rnd() - 0.5f, rnd() - 0.8f, rnd() - 0.5f };
        float o[3] = { rnd() * 40.0f - 20.0f, rnd() * 10.0f, rnd() * 40.0f - 20.0f }, d[3] = { rnd() - 0.5f, rnd() - 0.5f, rnd() - 0.5f };
        float c = 0.3f + rnd() * 0.69f, t0 = rnd() * 5.0f, t1 = t0 + rnd() * 80.0f, ta = 0.0f, tb = 0.0f;
        int k, n = 4000, inside_n = 0, wrong = 0, got;
        unit(a); unit(d);
        got = vol_cone(p, a, c, o, d, t0, t1, &ta, &tb);
        for (k = 0; k < n; k++) {
            float t = t0 + (t1 - t0) * ((float)k + 0.5f) / (float)n, x[3] = { o[0] + t * d[0] - p[0], o[1] + t * d[1] - p[1], o[2] + t * d[2] - p[2] };
            float l = sqrtf(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]), ax = x[0] * a[0] + x[1] * a[1] + x[2] * a[2];
            int in = l > 1e-4f && ax >= c * l, said = got && t >= ta && t <= tb;
            float margin = fabsf(ax - c * l);
            inside_n += in;
            if (in != said && margin > 1e-3f * (l + 1.0f)) wrong++;
        }
        CHECK(wrong == 0, "cone %d: %d of %d points wrong (got %d, %g to %g, inside %d)", i, wrong, n, got, (double)ta, (double)tb, inside_n);
        if (wrong) break;
    }
    /* how far the glows show (research 102): reach 1 = up to the fog's end, as before; more: the
     * line goes on and a light's glow fades beyond the end, down to 5 % at reach x end */
    {
        float f[4];
        vol_far(1.0f, 50.0f, f);
        CHECK(f[0] == 50.0f && f[1] == 0.0f && vol_seen(49.0f, f) == 1.0f && vol_seen(51.0f, f) == 0.0f, "reach 1: %g %g, %g %g", (double)f[0], (double)f[1], (double)vol_seen(49.0f, f), (double)vol_seen(51.0f, f));
        vol_far(4.0f, 50.0f, f);
        CHECK(f[0] == 200.0f && vol_seen(50.0f, f) == 1.0f && vol_seen(30.0f, f) == 1.0f, "reach 4: far %g", (double)f[0]);
        CHECK(fabsf(vol_seen(200.0f, f) - expf(-3.0f)) < 1e-4f && vol_seen(120.0f, f) > vol_seen(150.0f, f) && vol_seen(260.0f, f) == 0.0f, "reach 4: %g at the far end", (double)vol_seen(200.0f, f));
        vol_far(0.0f, 50.0f, f);
        CHECK(f[0] == 50.0f && f[1] == 0.0f, "reach 0 is taken as 1");
        vol_far(4.0f, 0.0f, f);
        CHECK(f[0] == 0.0f && vol_seen(1.0f, f) == 0.0f, "no fog range");
    }
    /* the glow levels off: never above VOL_LEVEL in luminance, unchanged where it is faint, more is still more */
    {
        float g[3] = { 0.01f, 0.01f, 0.01f }, h[3] = { 50.0f, 40.0f, 30.0f }, k[3] = { 500.0f, 400.0f, 300.0f };
        vol_level(g); vol_level(h); vol_level(k);
        CHECK(fabsf(g[0] - 0.01f) < 2e-4f, "faint: %g", (double)g[0]);
        CHECK(0.3f * h[0] + 0.5f * h[1] + 0.2f * h[2] < VOL_LEVEL && 0.3f * k[0] + 0.5f * k[1] + 0.2f * k[2] < VOL_LEVEL && k[0] > h[0], "levelled: %g %g", (double)h[0], (double)k[0]);
        CHECK(h[0] / h[2] > 1.6f && h[0] / h[2] < 1.7f, "the colour kept: %g", (double)(h[0] / h[2]));
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
