/* Volumetric light (research 96; enhanced option Volumetric, off as shipped).
 *
 * Light scattered towards the eye by the fog and the rain's mist between the camera and what
 * it sees: halos and cones round street lamps, traffic lights, headlights and tail lights, and
 * by day in fog, shafts where buildings shade the fog from the sun. Only in the game's fog and
 * rain (the owner, 2026-11-27, after stills in clear air: little difference; "only use it for
 * fog and rain but way stronger", "focus on the lights from streetlamps and traffic lights").
 * The compose pass (post.frag, COMPOSE) does it per pixel.
 *
 * The lights (the frame's lights at places, the same list the surfaces are lit by): along the
 * line of sight up to the surface, or up to the fog's end, each light adds
 *   density / 4 x VOL_LIGHT_GAIN x its colour x the integral of its fall-off along the line
 * (the sum of all of them levelling off towards VOL_LEVEL)
 * (a white surface the light meets square-on shows colour x fall, a Lambert surface shows
 * irradiance / pi, isotropic scattering is 1 / (4 pi) per steradian: pi / (4 pi) = 1/4). The
 * fall-off is the surfaces' 1 / (1 + d^2 / size^2) (modern.frag) with VOL_AIR_SIZE x the size, whose integral along a line
 * has a closed form (vol_point: atan), so there is no sampling and no noise. Headlight beams count at
 * VOL_BEAM_SHARE: with all of them in full, our own beams (the camera behind the car looks
 * along them) and a car beside us facing the camera veiled the whole picture; scattering
 * forward (Henyey-Greenstein) made the second a glare over everything (research 96). A light shining
 * one way (a headlight, dir.w > -1) only lights the part of the line inside its cone: the line
 * is cut by the cone exactly (vol_cone), once at the cone's edge and once at its inner edge,
 * and the two halves averaged (the soft side). The light's reach cuts the line too; the
 * surfaces' fade towards it (edge^2) is taken at the point nearest the light.
 * The density: the game's fog reaches 95 % at its end, exp(-3): 3 / end per metre.
 *
 * The sun, by day in the game's fog weather: the game's fog colour already holds the sunlight
 * the fog scatters, so nothing is added (the first stills in clear air: adding lit air turned the
 * sky round the evening sun white). Where the sun's shadow map says the fog before a surface is
 * in shadow, the sun's share of that fog (VOL_SUN_SHARE) is taken away: darker shafts in the
 * fog. Marched (VOL_STEPS shadow-map samples, starting at a fraction of a step that changes from
 * pixel to pixel) up to the shadows' reach.
 *
 * What the renderer passes to the shader (frame_ubo.enh[4]): x = the sun's factor (0 = none),
 * y = the lights' factor (density / 4 x strength; 0 = none), z = the shadows' reach, w = the
 * steps. post.frag mirrors vol_point and vol_cone (static test). No allocation, no state. */
#ifndef VKR_VOLUME_H
#define VKR_VOLUME_H
#include <math.h>
#include "sky.h"   /* sky_daylight */

#define VOL_STEPS 24.0f     /* samples of the shadow map along each pixel's line of sight */
#define VOL_FOG_REACH 3.0f  /* the game's fog reaches 95 % at its end: exp(-3) */
#define VOL_SUN_SHARE 0.6f  /* of the fog's colour by day, the sun's part (the rest: the sky's) */
#define VOL_AIR_SIZE 0.3f   /* of a light's size (where its fall-off is down to half): in the fog the glow hugs the light
                              (with the surfaces' size the whole fog glowed evenly, the picture dull: research 96) */
#define VOL_AIR_MIN 2.5f    /* metres: the least size of a glow, so that a traffic light's (its size 3.5 m x 0.3) shows */
#define VOL_BEAM_SHARE 0.3f /* a headlight's beam (a cone narrower than a half space) counts this much */
#define VOL_LIGHT_GAIN 0.2f  /* the lights are made for the game's dark textures (a lamp of 13 to 17 at its foot; the
                              surfaces' sum levels off at 12): the fog has no texture, so it takes a share (set by eye) */
#define VOL_LEVEL 1.5f      /* the glow levels off towards this luminance, as the surfaces' lamp light does at 12 */

/* The values for one view. strength: the option's (0 = off; 1 = 100 %); weather: 0 clear,
 * 1 cloudy, 2 foggy, 3 raining; fog_end: the game's fog's end (metres); shadows: their strength
 * this frame (0 = none); reach: how far they reach (metres); travel, colour: the way the game's
 * sun light travels and its colour (display values). */
static inline void vol_values(float strength, int weather, float fog_end, float shadows, float reach,
                              const float travel[3], const float colour[3], float e[4])
{
    int on = strength > 0.0f && (weather == 2 || weather == 3) && fog_end > 1.0f;
    float day = sky_daylight(travel, colour);
    e[0] = on && weather == 2 && shadows > 0.0f && reach > 0.0f && day > 0.0f ? VOL_SUN_SHARE * (strength < 1.0f ? strength : 1.0f) * day : 0.0f;
    e[1] = on ? VOL_FOG_REACH / fog_end * 0.25f * VOL_LIGHT_GAIN * strength : 0.0f;
    e[2] = e[0] > 0.0f ? reach : 0.0f;
    e[3] = VOL_STEPS;
}

/* How far the lights' glows show (research 102; [vkr] VolumetricReach, a multiple of the fog's
 * end; the owner, 2026-11-28, on the Golden Gate bridge in fog: "It still feels like only the
 * closest ones are lit ... I don't care for the fog distance. This is supposed to look nice").
 * Up to the fog's end a light's glow is whole, as before; beyond it fades, down to e^-3 (5 %)
 * at reach x end, and stops a fade length further (1.8 %). f[0] = how far the line of sight is
 * followed for the lights (the sky, or the far plane: up to there), f[1] = the fade length
 * (0: cut at the end, as before research 102), f[2] = where it stops, f[3] = the fog's end. */
#define VOL_REACH_DEFAULT 400 /* percent: [vkr] VolumetricReach as shipped (research 102) */
static inline void vol_far(float reach, float fog_end, float f[4])
{
    if (!(reach > 1.0f)) reach = 1.0f;
    if (!(fog_end > 0.0f)) fog_end = 0.0f;
    f[0] = reach * fog_end;
    f[1] = (reach - 1.0f) * fog_end / 3.0f;
    f[2] = f[0] + f[1];
    f[3] = fog_end;
}

/* How much of a light's glow shows when the light is t metres along the line of sight. */
static inline float vol_seen(float t, const float f[4])
{
    if (t <= f[3]) return f[3] > 0.0f ? 1.0f : 0.0f;
    if (!(f[1] > 0.0f) || t > f[2]) return 0.0f;
    return expf(-(t - f[3]) / f[1]);
}

/* The glow of all the lights along one line levels off: many lights, or one very near, do not
 * add up to white (as the surfaces' lamp light). */
static inline void vol_level(float g[3])
{
    float much = 0.3f * g[0] + 0.5f * g[1] + 0.2f * g[2];
    float k = 1.0f / (1.0f + much / VOL_LEVEL);
    g[0] *= k; g[1] *= k; g[2] *= k;
}

/* The integral of 1 / (1 + d^2 / s^2) along a line from t0 to t1, d the distance to a point
 * whose nearest place on the line is at tc and which lies a2 (squared) off it. */
static inline float vol_point(float a2, float tc, float s, float t0, float t1)
{
    float b;
    if (!(t1 > t0) || !(s > 0.0f)) return 0.0f;
    b = sqrtf(s * s + a2);
    return s * s / b * (atanf((t1 - tc) / b) - atanf((t0 - tc) / b));
}

/* Where the line o + t d (d of length 1) is inside the cone from p along axis a (length 1)
 * whose half opening has the cosine c (0 < c < 1), within t0..t1: the part from *ta to *tb;
 * returns 0 when there is none. (The forward half of a cone narrower than a half space is
 * convex: a line meets it in one piece.) */
static inline int vol_cone(const float p[3], const float a[3], float c, const float o[3], const float d[3],
                           float t0, float t1, float *ta, float *tb)
{
    float w[3] = { o[0] - p[0], o[1] - p[1], o[2] - p[2] };
    float da = d[0] * a[0] + d[1] * a[1] + d[2] * a[2], wa = w[0] * a[0] + w[1] * a[1] + w[2] * a[2];
    float dw = d[0] * w[0] + d[1] * w[1] + d[2] * w[2], ww = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];
    float qa = da * da - c * c, qb = 2.0f * (da * wa - c * c * dw), qc = wa * wa - c * c * ww;
    float lo = t0, hi = t1, disc, r1, r2;
    /* the forward half: wa + t da >= 0 */
    if (fabsf(da) > 1e-7f) { float th = -wa / da; if (da > 0.0f) { if (th > lo) lo = th; } else { if (th < hi) hi = th; } }
    else if (wa < 0.0f) return 0;
    if (!(hi > lo)) return 0;
    /* inside: qa t^2 + qb t + qc >= 0 */
    if (fabsf(qa) < 1e-7f) {                    /* along the cone's side: one bound */
        if (fabsf(qb) < 1e-12f) { if (qc < 0.0f) return 0; }
        else { float tl = -qc / qb; if (qb > 0.0f) { if (tl > lo) lo = tl; } else { if (tl < hi) hi = tl; } }
    } else {
        disc = qb * qb - 4.0f * qa * qc;
        if (disc < 0.0f) { if (qa < 0.0f) return 0; }   /* qa > 0: inside everywhere (within the forward half) */
        else {
            float sq = sqrtf(disc);
            r1 = (-qb - sq) / (2.0f * qa); r2 = (-qb + sq) / (2.0f * qa);
            if (r1 > r2) { float t = r1; r1 = r2; r2 = t; }
            if (qa < 0.0f) { if (r1 > lo) lo = r1; if (r2 < hi) hi = r2; }      /* inside between the roots */
            else if (da > 0.0f) { if (r2 > lo) lo = r2; }                     /* the line steeper than the side: inside beyond the roots, */
            else { if (r1 < hi) hi = r1; }                                      /* the forward half on the side the line heads to along the axis */
        }
    }
    if (!(hi > lo)) return 0;
    *ta = lo; *tb = hi;
    return 1;
}

#endif
