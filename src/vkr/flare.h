/* A subtle lens flare (research 97; enhanced option Flare, off as shipped).
 *
 * When the sun is in view and nothing stands in front of it, a camera's lens throws faint
 * copies of the aperture ("ghosts") along the line from the sun through the picture's centre.
 * (A rainbow ring round the sun was built and dropped: "way too much", the owner, 2026-11-27.)
 * Each ghost is a disc with a crisp edge and a slightly brighter
 * rim: nothing in the picture is blurred (the owner dropped the lens effects of research 87 for
 * blurring it). Only by day (sky.h's sky_daylight) and as much as the weather shows the sun
 * (sky.h's sky_weather: clear all, cloudy a third, fog and rain none).
 *
 * The processor works out where the sun is on the picture (flare_sun: the way its light
 * travels, reversed, as a direction at infinity through the view's camera, row vectors as
 * frame_ubo.viewproj) and how strong the flare is; the final pass (post.frag, FINAL) looks at
 * the depth round that place (how much of it is sky: the sun not hidden) and draws the ghosts.
 * What the renderer passes (frame_ubo.enh[12]): x = the strength (0 = none), yz = the sun's
 * place on the picture (0..1, y down), w = 0. post.frag mirrors flare_ghost
 * (static test). No allocation, no state of its own. */
#ifndef VKR_FLARE_H
#define VKR_FLARE_H
#include <math.h>
#include "sky.h"   /* sky_daylight, sky_weather */

#define FLARE_GHOSTS 5
/* where each ghost sits on the line from the sun (0) through the centre (1), its radius (of the
 * picture's height) and its tint (linear, times the sun's light and the strength) */
static inline void flare_ghost_info(int i, float *at, float *radius, float tint[3])
{
    static const float a[FLARE_GHOSTS] = { 0.45f, 0.75f, 1.25f, 1.6f, 2.05f };
    static const float r[FLARE_GHOSTS] = { 0.035f, 0.07f, 0.025f, 0.1f, 0.055f };
    static const float t[FLARE_GHOSTS][3] = { { 0.030f, 0.022f, 0.012f }, { 0.010f, 0.022f, 0.016f }, { 0.012f, 0.016f, 0.034f },
                                              { 0.016f, 0.010f, 0.024f }, { 0.026f, 0.018f, 0.008f } };
    *at = a[i]; *radius = r[i]; tint[0] = t[i][0]; tint[1] = t[i][1]; tint[2] = t[i][2];
}
#define FLARE_RIM 0.85f   /* of a ghost's radius: from here to its edge the rim, a third brighter */

/* Where the sun is on the view's picture (u right, v down, 0..1 of the view; vp: the view's
 * place on the picture, x y w h as fractions), from the way its light travels. Returns 0 when
 * it is behind the camera or not known. */
static inline int flare_sun(const float viewproj[16], const float vp[4], const float travel[3], float *u, float *v)
{
    float c[4];
    int j;
    if (travel[0] == 0.0f && travel[1] == 0.0f && travel[2] == 0.0f) return 0;
    for (j = 0; j < 4; j++) c[j] = -travel[0] * viewproj[j] - travel[1] * viewproj[4 + j] - travel[2] * viewproj[8 + j];
    if (!(c[3] > 1e-6f)) return 0;
    *u = (0.5f + 0.5f * c[0] / c[3]) * vp[2] + vp[0];
    *v = (0.5f - 0.5f * c[1] / c[3]) * vp[3] + vp[1];
    return 1;
}

/* The values for one view. strength: the option's (0 = off; 1 = 100 %). */
static inline void flare_values(float strength, const float travel[3], const float colour[3], int weather,
                                const float viewproj[16], const float vp[4], float e[4])
{
    float clear, sun, thick, u = 0.0f, v = 0.0f, k;
    e[0] = e[1] = e[2] = e[3] = 0.0f;
    if (!(strength > 0.0f)) return;
    sky_weather(weather, &clear, &sun, &thick);
    k = strength * sky_daylight(travel, colour) * sun;
    if (!(k > 0.0f) || !flare_sun(viewproj, vp, travel, &u, &v)) return;
    /* only while the sun is on the picture or just off it (its ghosts would still show) */
    if (u < -0.1f || u > 1.1f || v < -0.1f || v > 1.1f) return;
    e[0] = k; e[1] = u; e[2] = v;
}

/* One ghost's light at a place on the picture: q its distance from the ghost's middle and r
 * its radius (the same measure): 1 inside, a third more on the rim, nothing outside. */
static inline float flare_ghost(float q, float r)
{
    if (q >= r) return 0.0f;
    return q > FLARE_RIM * r ? 1.33f : 1.0f;
}

#endif
