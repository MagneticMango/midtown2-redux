/* Plain logic of the camera effects (research 87): what the processor does for them.
 * The bloom chain halves the picture up to CAMFX_LEVELS times; automatic exposure reads one
 * of its small levels back from the graphics card (half floats, red green blue alpha), takes
 * the centre-weighted mean of the log2 luminance (a camera's light meter), lets the eye
 * follow that over about a second, and gives the exposure that brings the scene towards a
 * target brightness, within limits: a dark scene is lifted by at most CAMFX_UP_EV stops
 * (night stays night); a bright one is never lowered (the owner, 2026-11-27: darker than
 * the base picture at noon did not look good; until then by up to 1.5 stops). Strength 0
 * gives exactly 1: today's fixed exposure. No allocation, no state of its own. */
#ifndef VKR_CAMFX_H
#define VKR_CAMFX_H
#include <math.h>
#include <stdint.h>
#include <string.h>

#define CAMFX_LEVELS 6        /* halvings of the picture in the bloom chain */
#define CAMFX_LOG_FLOOR -14.0f /* log2 of the darkest luminance the meter counts (black is not minus infinity) */
#define CAMFX_LOG_CEIL 8.0f
#define CAMFX_UP_EV 0.6f      /* stops a dark scene is lifted by at most */
#define CAMFX_BLOOM_KNEE 1.0f   /* linear light above which bloom spreads it (research 92: below it, the picture's colours stay as they are) */
#define CAMFX_BLOOM_SOFT 0.5f   /* the knee's soft half width */

static inline float camfx_half(uint16_t h)
{
    uint32_t s = (uint32_t)(h & 0x8000u) << 16, e = (h >> 10) & 0x1Fu, m = h & 0x3FFu, x;
    float f;
    if (e == 0) { f = ldexpf((float)m, -24); return s ? -f : f; } /* zero and subnormals */
    if (e == 31) x = s | 0x7F800000u | m << 13;                    /* infinity, not a number */
    else x = s | (e + 112u) << 23 | m << 13;
    memcpy(&f, &x, 4);
    return f;
}

/* The centre-weighted mean of log2 luminance over a picture of w x h pixels (four halves
 * each; the luminance is the fourth, research 92). Weight 1 at the centre  falling to 0.25 at the corners. Pixels that are not finite
 * numbers are left out; an empty picture reads CAMFX_LOG_FLOOR. */
static inline float camfx_meter(const uint16_t *px, int w, int h)
{
    double sum = 0.0, weight = 0.0;
    int x, y;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            const uint16_t *p = px + ((size_t)y * (size_t)w + (size_t)x) * 4;
            float lum = camfx_half(p[3]), l, dx, dy, wt; /* (the luminance: the chain carries it in its fourth channel, research 92) */
            if (!isfinite(lum)) continue;
            l = lum > 0.0f ? log2f(lum) : CAMFX_LOG_FLOOR;
            if (l < CAMFX_LOG_FLOOR) l = CAMFX_LOG_FLOOR;
            if (l > CAMFX_LOG_CEIL) l = CAMFX_LOG_CEIL;
            dx = ((float)x + 0.5f) / (float)w * 2.0f - 1.0f; dy = ((float)y + 0.5f) / (float)h * 2.0f - 1.0f;
            wt = 1.0f - 0.375f * (dx * dx + dy * dy); /* 0.25 at the corners (dx = dy = 1) */
            sum += (double)(l * wt); weight += (double)wt;
        }
    return weight > 0.0 ? (float)(sum / weight) : CAMFX_LOG_FLOOR;
}

/* The eye's state (log2 luminance) after dt seconds of looking at `measured`; tau: the
 * time constant in seconds. A measure that is not a number, or no time, changes nothing. */
static inline float camfx_adapt(float adapted, float measured, float dt, float tau)
{
    if (!isfinite(measured) || !(dt > 0.0f) || !(tau > 0.0f)) return adapted;
    return adapted + (measured - adapted) * (1.0f - expf(-dt / tau));
}

/* The factor the picture is multiplied by: towards the target by `strength` (0 to 1 or
 * more) of the difference in stops, lifting only, at most CAMFX_UP_EV. */
static inline float camfx_exposure(float adapted, float target, float strength)
{
    float ev;
    if (!isfinite(adapted) || !(strength > 0.0f)) return 1.0f;
    ev = strength * (target - adapted);
    if (ev > CAMFX_UP_EV) ev = CAMFX_UP_EV;
    if (ev < 0.0f) ev = 0.0f; /* never darker than the base picture */
    return exp2f(ev);
}

/* The bloom chain's sizes for a picture of w x h: each a half of the one before (rounded
 * down), at most CAMFX_LEVELS, none smaller than 2 x 2. Returns how many. */
static inline int camfx_levels(int w, int h, int *sw, int *sh)
{
    int n;
    for (n = 0; n < CAMFX_LEVELS; n++) {
        int lw = w >> (n + 1), lh = h >> (n + 1);
        if (lw < 2 || lh < 2) break;
        sw[n] = lw; sh[n] = lh;
    }
    return n;
}

/* The level the meter reads: the first no wider than 64 pixels (a few thousand values to
 * read back), else the smallest; -1 without levels. */
static inline int camfx_meter_level(const int *sw, int n)
{
    int i;
    for (i = 0; i < n; i++) if (sw[i] <= 64) return i;
    return n - 1;
}


/* The share of a pixel's light that bloom spreads, from its luminance (research 92): nothing
 * up to CAMFX_BLOOM_KNEE - CAMFX_BLOOM_SOFT, what lies over the knee far above it, a
 * quadratic between (the spreading light rises smoothly). Before, every pixel gave a share,
 * and the wide blur of the whole picture greyed its colours by day. */
static inline float camfx_bloom_part(float lum)
{
    float s = lum - CAMFX_BLOOM_KNEE + CAMFX_BLOOM_SOFT, over = lum - CAMFX_BLOOM_KNEE;
    s = s < 0.0f ? 0.0f : s > 2.0f * CAMFX_BLOOM_SOFT ? 2.0f * CAMFX_BLOOM_SOFT : s;
    s = s * s / (4.0f * CAMFX_BLOOM_SOFT);
    if (over > s) s = over;
    return lum > 1e-6f ? s / lum : 0.0f;
}
#endif
