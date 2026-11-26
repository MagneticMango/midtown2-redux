/* Plain logic: which draws a view of our own can leave out (research 74), kept apart so
 * that the host tests can run it.
 *
 * Every draw is sent to the graphics card once per view it is drawn in, and under Wine
 * each of the four calls per draw crosses from the 32-bit game into 64-bit code: about a
 * third of a microsecond per draw. In a race that sees the whole city (Amazing Grace)
 * the sun's shadow map and the reflection probe recorded every draw of the frame, about
 * 25,000 draws and 7 ms per frame, although shadows reach 120 m and each probe view
 * shows a quarter of the surroundings. Each draw gets a bounding sphere when it is
 * captured; these tests decide on it. */
#ifndef VKR_CULL_H
#define VKR_CULL_H
#include <math.h>
#include <stdint.h>
#include <stddef.h>

/* The sphere around `n` points (x, y, z at the start of each record of `stride` bytes),
 * placed by a Direct3D world matrix (rows: x' = x m0 + y m4 + z m8 + m12): centre and
 * radius in the world, out[0..3]. The box's middle and half diagonal, the radius
 * stretched by the matrix's largest scale. No points: radius -1 (never left out). */
/* The same from the box the points span (lo, hi), for a caller that saw the points
 * anyway (the capture copies them: research 76). lo above hi: no points. */
static inline void cull_sphere_box(const float *lo, const float *hi, const float *m, float *out)
{
    float c[3], h[3], s0, s1, s2, s;
    int k;
    if (!(lo[0] <= hi[0])) { out[0] = out[1] = out[2] = 0.0f; out[3] = -1.0f; return; }
    for (k = 0; k < 3; k++) { c[k] = 0.5f * (lo[k] + hi[k]); h[k] = 0.5f * (hi[k] - lo[k]); }
    for (k = 0; k < 3; k++) out[k] = c[0] * m[k] + c[1] * m[4 + k] + c[2] * m[8 + k] + m[12 + k];
    s0 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
    s1 = m[4] * m[4] + m[5] * m[5] + m[6] * m[6];
    s2 = m[8] * m[8] + m[9] * m[9] + m[10] * m[10];
    s = s0 > s1 ? s0 : s1; s = s > s2 ? s : s2;
    out[3] = sqrtf(h[0] * h[0] + h[1] * h[1] + h[2] * h[2]) * sqrtf(s);
    if (!(out[3] >= 0.0f) || !(out[3] < 1e20f)) out[3] = -1.0f; /* not a number, or absurd: never left out */
}

static inline void cull_sphere(const void *points, size_t stride, uint32_t n, const float *m, float *out)
{
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    const uint8_t *p = (const uint8_t *)points;
    uint32_t i;
    int k;
    for (i = 0; i < n; i++, p += stride) {
        const float *v = (const float *)p;
        for (k = 0; k < 3; k++) { if (v[k] < lo[k]) lo[k] = v[k]; if (v[k] > hi[k]) hi[k] = v[k]; }
    }
    cull_sphere_box(lo, hi, m, out);
}

/* Farther from `at` than `reach`, all of it. A sphere of radius < 0 is never far. */
static inline int cull_far(const float *s, const float *at, float reach)
{
    float dx = s[0] - at[0], dy = s[1] - at[1], dz = s[2] - at[2], r = reach + s[3];
    if (s[3] < 0.0f) return 0;
    return dx * dx + dy * dy + dz * dz > r * r;
}

/* Wholly outside a view of 90 degrees by 90 from `eye` along `fwd`, with `right` and
 * `up` across it (a face of the probe's cube). */
static inline int cull_face(const float *s, const float *eye, const float *fwd, const float *right, const float *up)
{
    float d[3] = { s[0] - eye[0], s[1] - eye[1], s[2] - eye[2] }, a, x, y, r;
    if (s[3] < 0.0f) return 0;
    a = d[0] * fwd[0] + d[1] * fwd[1] + d[2] * fwd[2];
    x = d[0] * right[0] + d[1] * right[1] + d[2] * right[2];
    y = d[0] * up[0] + d[1] * up[1] + d[2] * up[2];
    r = s[3] * 1.41422f; /* a side plane at 45 degrees: the distance to it is (|x| - a) / sqrt 2 */
    return x - a > r || -x - a > r || y - a > r || -y - a > r;
}

/* Wholly outside the square of an orthographic view such as the sun's shadow map: `m`
 * maps the world to it as x' = p.(m0, m4, m8) + m12, y' = p.(m1, m5, m9) + m13 (the
 * layout of the frame data's light matrix), the map being -1..1 in both. */
static inline int cull_ortho(const float *s, const float *m)
{
    float x, y, sx, sy;
    if (s[3] < 0.0f) return 0;
    x = s[0] * m[0] + s[1] * m[4] + s[2] * m[8] + m[12];
    y = s[0] * m[1] + s[1] * m[5] + s[2] * m[9] + m[13];
    sx = sqrtf(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]) * s[3];
    sy = sqrtf(m[1] * m[1] + m[5] * m[5] + m[9] * m[9]) * s[3];
    return x - sx > 1.0f || -x - sx > 1.0f || y - sy > 1.0f || -y - sy > 1.0f;
}

#endif
