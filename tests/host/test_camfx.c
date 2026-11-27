/* sources:
 * The camera effects' plain logic (research 87): half floats read back from the graphics
 * card, the light meter (centre-weighted mean of log2 luminance over a small picture, what
 * is not a number left out), the eye's adaptation over time, the exposure it gives (exactly
 * 1 at strength 0, clamped so that night stays night), and the bloom chain's sizes with the
 * level the meter reads. */
#include "../../src/vkr/camfx.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b, e) (fabsf((float)(a) - (float)(b)) <= (e))

/* a float as a half (only for values a half holds exactly or nearly: tests) */
static uint16_t half_of(float f)
{
    uint32_t x; int e; uint32_t m;
    memcpy(&x, &f, 4);
    if (f != f) return 0x7E00;
    e = (int)((x >> 23) & 0xFF) - 127 + 15; m = (x >> 13) & 0x3FF;
    if (e >= 31) return (uint16_t)(((x >> 16) & 0x8000) | 0x7C00);
    if (e <= 0) return (uint16_t)((x >> 16) & 0x8000);
    return (uint16_t)(((x >> 16) & 0x8000) | (uint32_t)e << 10 | m);
}

static void fill(uint16_t *px, int w, int h, float r, float g, float b)
{
    int i;
    for (i = 0; i < w * h; i++) { px[i * 4] = half_of(r); px[i * 4 + 1] = half_of(g); px[i * 4 + 2] = half_of(b); px[i * 4 + 3] = half_of(0.2126f * r + 0.7152f * g + 0.0722f * b); } /* (the chain carries the luminance in its fourth channel: research 92) */
}

int main(void)
{
    static uint16_t px[64 * 48 * 4];
    int i, n, sw[CAMFX_LEVELS], sh[CAMFX_LEVELS];
    float a, m, m2;

    /* half floats */
    CHECK(camfx_half(0x3C00) == 1.0f, "1.0");
    CHECK(camfx_half(0xC000) == -2.0f, "-2.0");
    CHECK(camfx_half(0x3800) == 0.5f, "0.5");
    CHECK(camfx_half(0x0001) > 0.0f && camfx_half(0x0001) < 1e-7f, "the smallest subnormal %g", (double)camfx_half(0x0001));
    CHECK(isinf(camfx_half(0x7C00)), "infinity");
    CHECK(isnan(camfx_half(0x7E00)), "not a number");
    CHECK(camfx_half(half_of(3.25f)) == 3.25f, "round trip");

    /* the meter: a uniform picture of luminance L reads log2 L */
    fill(px, 40, 30, 0.25f, 0.25f, 0.25f);
    m = camfx_meter(px, 40, 30);
    CHECK(NEAR(m, -2.0f, 0.01f), "uniform 0.25 read %g, expected -2", (double)m);
    /* luminance, not the mean of the channels: pure green counts more than pure blue */
    fill(px, 40, 30, 0.0f, 1.0f, 0.0f); m = camfx_meter(px, 40, 30);
    fill(px, 40, 30, 0.0f, 0.0f, 1.0f); m2 = camfx_meter(px, 40, 30);
    CHECK(m > m2 + 2.0f, "green %g, blue %g", (double)m, (double)m2);
    /* a picture with pixels that are not a number or infinite reads as the rest */
    fill(px, 40, 30, 0.25f, 0.25f, 0.25f);
    px[0] = 0x7E00; px[4 * 7 + 1] = 0x7C00; px[4 * 100 + 2] = 0xFC00;
    m = camfx_meter(px, 40, 30);
    CHECK(NEAR(m, -2.0f, 0.01f), "with bad pixels read %g", (double)m);
    /* black does not read as minus infinity */
    fill(px, 40, 30, 0.0f, 0.0f, 0.0f); m = camfx_meter(px, 40, 30);
    CHECK(isfinite(m) && m >= CAMFX_LOG_FLOOR - 0.01f, "black read %g", (double)m);
    /* centre-weighted: a bright border counts less than a bright centre of the same size */
    fill(px, 40, 30, 0.1f, 0.1f, 0.1f);
    for (i = 0; i < 40 * 30; i++) { int x = i % 40, y = i / 40; if (x < 6 || x >= 34 || y < 5 || y >= 25) { px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = half_of(1.0f); } }
    m = camfx_meter(px, 40, 30);
    fill(px, 40, 30, 1.0f, 1.0f, 1.0f);
    for (i = 0; i < 40 * 30; i++) { int x = i % 40, y = i / 40; if (x < 6 || x >= 34 || y < 5 || y >= 25) { px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = half_of(0.1f); } }
    m2 = camfx_meter(px, 40, 30);
    CHECK(m2 > m + 0.3f, "bright centre %g, bright border %g", (double)m2, (double)m);
    CHECK(camfx_meter(px, 0, 0) == CAMFX_LOG_FLOOR, "an empty picture");

    /* adaptation: about a second; none in no time; all of it after a long while */
    a = camfx_adapt(0.0f, 2.0f, 0.0f, 1.0f);
    CHECK(a == 0.0f, "no time, moved to %g", (double)a);
    a = camfx_adapt(0.0f, 2.0f, 1.0f, 1.0f);
    CHECK(NEAR(a, 2.0f * (1.0f - expf(-1.0f)), 0.01f), "after a time constant %g", (double)a);
    a = camfx_adapt(0.0f, 2.0f, 30.0f, 1.0f);
    CHECK(NEAR(a, 2.0f, 0.01f), "after a long pause %g", (double)a);
    for (a = 0.0f, i = 0; i < 60; i++) a = camfx_adapt(a, -3.0f, 1.0f / 60.0f, 1.0f);
    CHECK(a < -1.5f && a > -2.5f, "a second of frames at 60 fps: %g", (double)a);
    CHECK(camfx_adapt(1.0f, NAN, 0.1f, 1.0f) == 1.0f, "a measure that is not a number moved the eye");
    CHECK(camfx_adapt(1.0f, 2.0f, -1.0f, 1.0f) == 1.0f, "time running backwards moved the eye");

    /* the exposure: strength 0 is today's fixed exposure, exactly */
    CHECK(camfx_exposure(-9.0f, -2.0f, 0.0f) == 1.0f, "strength 0");
    CHECK(camfx_exposure(4.0f, -2.0f, 0.0f) == 1.0f, "strength 0, bright");
    CHECK(NEAR(camfx_exposure(-2.0f, -2.0f, 1.0f), 1.0f, 1e-6f), "at the target");
    /* half a stop darker than the target: half a stop brighter at full strength, a quarter at half */
    CHECK(NEAR(camfx_exposure(-2.5f, -2.0f, 1.0f), exp2f(0.5f), 1e-4f), "half a stop: %g", (double)camfx_exposure(-2.5f, -2.0f, 1.0f));
    CHECK(NEAR(camfx_exposure(-2.5f, -2.0f, 0.5f), exp2f(0.25f), 1e-4f), "half strength");
    /* night stays night: a scene six stops darker is lifted by at most CAMFX_UP_EV */
    CHECK(NEAR(camfx_exposure(-8.0f, -2.0f, 1.0f), exp2f(CAMFX_UP_EV), 1e-4f), "night: %g", (double)camfx_exposure(-8.0f, -2.0f, 1.0f));
    CHECK(CAMFX_UP_EV <= 1.0f && CAMFX_UP_EV > 0.0f, "the lift's limit");
    /* brighter than the target: never darker than the base picture (the owner, 2026-11-27: "should
     * never make the picture darker than the baseline", at noon it did not look good) */
    CHECK(camfx_exposure(5.0f, -2.0f, 1.0f) == 1.0f, "bright: %g", (double)camfx_exposure(5.0f, -2.0f, 1.0f));
    CHECK(camfx_exposure(-1.9f, -2.0f, 2.0f) == 1.0f, "a little brighter: %g", (double)camfx_exposure(-1.9f, -2.0f, 2.0f));
    CHECK(camfx_exposure(NAN, -2.0f, 1.0f) == 1.0f, "not a number");

    /* the bloom chain: halvings of the picture, the meter's level no wider than 64 */
    n = camfx_levels(1280, 960, sw, sh);
    CHECK(n == CAMFX_LEVELS, "%d levels at 1280x960", n);
    CHECK(sw[0] == 640 && sh[0] == 480 && sw[n - 1] == 20 && sh[n - 1] == 15, "sizes %dx%d .. %dx%d", sw[0], sh[0], sw[n - 1], sh[n - 1]);
    i = camfx_meter_level(sw, n);
    CHECK(i >= 0 && sw[i] <= 64 && (i == 0 || sw[i - 1] > 64), "meter level %d (%d wide)", i, i >= 0 ? sw[i] : 0);
    n = camfx_levels(2560, 1440, sw, sh);
    CHECK(n == CAMFX_LEVELS && sw[5] == 40 && sh[5] == 22, "2560x1440: %d levels, smallest %dx%d", n, sw[n - 1], sh[n - 1]);
    CHECK(camfx_meter_level(sw, n) == 5, "the meter at 2560x1440 reads level %d", camfx_meter_level(sw, n));
    n = camfx_levels(40, 30, sw, sh); /* a tiny picture: the levels stop before nothing is left */
    CHECK(n >= 1 && n < CAMFX_LEVELS && sw[n - 1] >= 2 && sh[n - 1] >= 2, "40x30: %d levels, smallest %dx%d", n, sw[n - 1], sh[n - 1]);
    CHECK(camfx_levels(3, 3, sw, sh) == 0, "3x3: no level");

    /* research 92: the meter reads the luminance from the fourth channel (the colour channels
     * carry only the light that spreads); bloom spreads only light above the knee */
    fill(px, 40, 30, 0.0f, 0.0f, 0.0f);
    for (i = 0; i < 40 * 30; i++) px[i * 4 + 3] = half_of(0.25f);
    m = camfx_meter(px, 40, 30);
    CHECK(NEAR(m, -2.0f, 0.01f), "the fourth channel 0.25, the colour 0: read %g, expected -2", (double)m);
    CHECK(camfx_bloom_part(0.3f) == 0.0f && camfx_bloom_part(CAMFX_BLOOM_KNEE - CAMFX_BLOOM_SOFT) == 0.0f, "below the knee nothing spreads: %g", (double)camfx_bloom_part(0.3f));
    CHECK(NEAR(camfx_bloom_part(10.0f), (10.0f - CAMFX_BLOOM_KNEE) / 10.0f, 1e-4f), "far above: what is over the knee: %g", (double)camfx_bloom_part(10.0f));
    {
        float last = 0.0f, l;
        for (l = 0.0f; l < 4.0f; l += 0.01f) { float p = camfx_bloom_part(l) * l; CHECK(p >= last - 1e-6f && p - last < 0.02f, "the spreading light at %g jumps: %g after %g", (double)l, (double)p, (double)last); last = p; }
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
