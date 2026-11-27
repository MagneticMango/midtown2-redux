/* Plain logic of the sky and the haze (research 88; enhanced options, both off as shipped):
 * what the processor works out for them each frame, mirrored by modern.frag.
 *
 * The clear sky is the analytic daylight model of Preetham, Shirley and Smits (1999): its
 * brightness and its two colour coordinates (CIE xyY) are each a Perez function of the angle
 * from the zenith and the angle from the sun, with coefficients that follow the sun's height
 * and the air's turbidity. It gives the deep blue overhead, the pale bright horizon and the
 * glow round the sun of a single-scattering atmosphere (it was fitted to such simulations).
 * Its brightness is tied to the game's: the clear horizon at right angles to the sun is made
 * SKY_ANCHOR times as bright as the game's haze colour of the view, so the time of day keeps
 * the game's level. Two choices of look, not physics, as a camera would show it: brightness
 * rolls off towards SKY_CAP times that (towards a low sun the model is several times
 * brighter, and the whole view went white), and the colour is SKY_SATURATION times as far
 * from grey as the model's (Preetham's day sky is paler than a photograph of one).
 *
 * The haze: light from a surface at distance d is dimmed by exp(-tau) and replaced by
 * in-scattered light. tau is Rayleigh's (blue more than red) plus the aerosols' (grey), the
 * latter thinning with height (exponential, SKY_HAZE_HEIGHT). The game's world is small: its
 * far city stands about a kilometre away and its own fog ends there, so the air is taken
 * SKY_HAZE_SCALE times as thick as real air to show what a real view shows over several
 * kilometres.
 *
 * What the renderer passes to the shaders (frame_ubo.enh[5] to [11], SKY_SLOTS values of four):
 *   [5]  xyz the way to the sun (unit), w the model's share in the sky's clear parts (0 = none: the sky off, night, a low sun)
 *   [6]  Perez coefficients A B C D of the brightness Y
 *   [7]  the same of the colour coordinate x
 *   [8]  the same of y
 *   [9]  E of Y, x, y; w = Y's scale (the zenith's brightness over F(0, the sun's angle), in
 *        the picture's linear light)
 *   [10] x's scale, y's scale; z = the sun's disc and glow, also with a low sun (0 = none: the sky off, night, overcast);
 *        w = the model's share in the colour of the haze and the fog (the rest: the game's haze colour)
 *   [11] x = the aerosols' extinction at sea level per metre (0 = the haze off), y = their
 *        height scale in metres, z = Rayleigh's multiplier (SKY_HAZE_SCALE, 0 with the haze
 *        off), w = the brightness the sky rolls off towards (linear light)
 * With [5].w above 0 the game's own fog fades to the sky's colour in each direction.
 * No allocation, no state of its own. */
#ifndef VKR_SKY_H
#define VKR_SKY_H
#include <math.h>
#include <string.h>

#define SKY_SLOTS 7
#define SKY_TURBIDITY 2.4f        /* a clear Californian day (2: very clear, 6: hazy) */
#define SKY_ANCHOR 0.75f          /* the clear horizon at right angles to the sun, against the game's haze colour */
#define SKY_CAP 3.0f              /* the brightness the sky rolls off towards, in those units */
#define SKY_SATURATION 1.3f
#define SKY_HAZE_BETA 2.0e-5f     /* the aerosols' extinction at sea level on such a day, per metre (visibility about 50 km... */
#define SKY_HAZE_SCALE 4.0f       /* ...over a world about this much smaller than it looks; 8 until research 92: on top of the game's own fog it greyed the hill and the city) */
#define SKY_HAZE_HEIGHT 600.0f    /* metres over which the aerosols thin to 1/e: hazier over the bay than on the hills */
static const float sky_rayleigh[3] = { 5.8e-6f, 13.5e-6f, 33.1e-6f }; /* Rayleigh's extinction at sea level per metre, red green blue */

static inline float sky_lum(const float c[3]) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }
static inline float sky_clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float sky_smooth(float a, float b, float x) { float t = sky_clampf((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

/* Perez: brightness or colour relative to the zenith's, at cos(angle from the zenith) ct
 * and angle from the sun g (radians). Directions at or below the horizon count as just above it. */
static inline float sky_perez(const float c[5], float ct, float g)
{
    float cg = cosf(g);
    if (ct < 0.02f) ct = 0.02f;
    return (1.0f + c[0] * expf(c[1] / ct)) * (1.0f + c[2] * expf(c[3] * g) + c[4] * cg * cg);
}

/* Preetham's coefficients and zenith values for turbidity t and the sun's angle from the
 * zenith ts (radians). Y in kcd/m2 (only its ratios are used), x and y CIE chromaticity. */
typedef struct { float perez[3][5]; float zenith[3]; } sky_model;
static inline void sky_preetham(float t, float ts, sky_model *m)
{
    static const float k[3][5][2] = {
        { { 0.1787f, -1.4630f }, { -0.3554f, 0.4275f }, { -0.0227f, 5.3251f }, { 0.1206f, -2.5771f }, { -0.0670f, 0.3703f } },
        { { -0.0193f, -0.2592f }, { -0.0665f, 0.0008f }, { -0.0004f, 0.2125f }, { -0.0641f, -0.8989f }, { -0.0033f, 0.0452f } },
        { { -0.0167f, -0.2608f }, { -0.0950f, 0.0092f }, { -0.0079f, 0.2102f }, { -0.0441f, -1.6537f }, { -0.0109f, 0.0529f } } };
    float chi = (4.0f / 9.0f - t / 120.0f) * (3.14159265f - 2.0f * ts), t2 = t * t, s2 = ts * ts, s3 = s2 * ts;
    int i, j;
    for (i = 0; i < 3; i++) for (j = 0; j < 5; j++) m->perez[i][j] = k[i][j][0] * t + k[i][j][1];
    m->zenith[0] = (4.0453f * t - 4.9710f) * tanf(chi) - 0.2155f * t + 2.4192f;
    m->zenith[1] = t2 * (0.00166f * s3 - 0.00375f * s2 + 0.00209f * ts) + t * (-0.02903f * s3 + 0.06377f * s2 - 0.03202f * ts + 0.00394f)
                 + (0.11693f * s3 - 0.21196f * s2 + 0.06052f * ts + 0.25886f);
    m->zenith[2] = t2 * (0.00275f * s3 - 0.00610f * s2 + 0.00317f * ts) + t * (-0.04214f * s3 + 0.08970f * s2 - 0.04153f * ts + 0.00516f)
                 + (0.15346f * s3 - 0.26756f * s2 + 0.06670f * ts + 0.26688f);
}

/* CIE xyY to linear sRGB (D65), SKY_SATURATION times as far from grey (Y kept), nothing below 0. */
static inline void sky_xyY_rgb(float x, float y, float Y, float rgb[3])
{
    float X = y > 1e-4f ? x / y * Y : 0.0f, Z = y > 1e-4f ? (1.0f - x - y) / y * Y : 0.0f;
    int i;
    rgb[0] = 3.2406f * X - 1.5372f * Y - 0.4986f * Z;
    rgb[1] = -0.9689f * X + 1.8758f * Y + 0.0415f * Z;
    rgb[2] = 0.0557f * X - 0.2040f * Y + 1.0570f * Z;
    for (i = 0; i < 3; i++) rgb[i] = Y + (rgb[i] - Y) * SKY_SATURATION;
    if (rgb[0] < 0.0f) rgb[0] = 0.0f;
    if (rgb[1] < 0.0f) rgb[1] = 0.0f;
    if (rgb[2] < 0.0f) rgb[2] = 0.0f;
}

/* The clear sky in direction v (unit, y up) from the packed values (as modern.frag does it):
 * linear light of the picture. */
static inline void sky_clear(const float e[SKY_SLOTS][4], const float v[3], float rgb[3])
{
    float cg = sky_clampf(v[0] * e[0][0] + v[1] * e[0][1] + v[2] * e[0][2], -1.0f, 1.0f), g = acosf(cg), ct = v[1];
    float cy[5] = { e[1][0], e[1][1], e[1][2], e[1][3], e[4][0] }, cx[5] = { e[2][0], e[2][1], e[2][2], e[2][3], e[4][1] }, cc[5] = { e[3][0], e[3][1], e[3][2], e[3][3], e[4][2] };
    float Y = e[4][3] * sky_perez(cy, ct, g);
    Y = e[6][3] > 0.0f ? Y / (1.0f + Y / e[6][3]) : 0.0f; /* rolled off towards the cap */
    sky_xyY_rgb(e[5][0] * sky_perez(cx, ct, g), e[5][1] * sky_perez(cc, ct, g), Y, rgb);
}

/* The sky as shown in direction v: the clear sky, its colour near the horizon turned to the
 * game's haze colour (fog: linear light) at the model's brightness. Preetham's horizon is a
 * little pink; the game's far city fades into its haze colour, which then meets a sky of
 * the same colour (only brighter towards the sun and darker away from it, as the model's
 * horizon is). Within about 17 degrees of the horizon. */
static inline void sky_seen(const float e[SKY_SLOTS][4], const float fog[3], const float v[3], float rgb[3])
{
    float lf = sky_lum(fog), l, low = 1.0f - sky_smooth(0.0f, 0.3f, v[1] > 0.0f ? v[1] : 0.0f);
    int i;
    sky_clear(e, v, rgb);
    l = sky_lum(rgb);
    if (lf > 1e-6f) for (i = 0; i < 3; i++) rgb[i] += (fog[i] / lf * l - rgb[i]) * low;
}

/* How much daylight there is, 0 (night) to 1, from the game's sun: the brightest of its
 * lights travelling downward (travel: unit, the way the light goes; colour as the game gives
 * it, display values). The game lights a night scene with a dim blue light from above (the
 * moon, travelling 38 % downward: higher than the morning sun), so its height alone does not
 * tell; its colour does: by day nearly white and bright, at night blue and dim. */
static inline float sky_daylight(const float travel[3], const float colour[3])
{
    float up = -travel[1], bright = sky_lum(colour), blue = colour[2] - 0.5f * (colour[0] + colour[1]);
    return sky_smooth(0.0f, 0.12f, up) * sky_smooth(0.45f, 0.70f, bright) * (1.0f - sky_smooth(0.10f, 0.25f, blue));
}

/* The game's weather (0 clear, 1 cloudy, 2 foggy, 3 raining; another value: not known, as
 * clear): how much of the sky is clear and blue, how much of the sun shows, how thick the
 * haze is against a clear day. */
static inline void sky_weather(int weather, float *clear, float *sun, float *thick)
{
    static const float c[4] = { 1.0f, 0.5f, 0.0f, 0.0f }, s[4] = { 1.0f, 0.3f, 0.0f, 0.0f }, h[4] = { 1.0f, 1.4f, 2.5f, 2.0f };
    int w = weather >= 0 && weather < 4 ? weather : 0;
    *clear = c[w]; *sun = s[w]; *thick = h[w];
}

/* The display value of the game's haze colour as linear light. */
static inline float sky_linear(float d) { return d > 0.0f ? powf(d, 2.2f) : 0.0f; }

/* Everything the shaders get for one view. sky, haze: the options' strengths (0 = off; sky
 * 1 = the clear parts all the model's, haze 1 = SKY_HAZE_BETA). travel, colour: the game's
 * sun (sky_daylight); fog: the view's haze colour (display values). With both strengths 0
 * every value is 0: the shaders leave the picture as it was. */
static inline void sky_values(float sky, float haze, const float travel[3], const float colour[3], int weather, const float fog[3], float (*e)[4] /* SKY_SLOTS rows */)
{
    float toward[3], len = sqrtf(travel[0] * travel[0] + travel[1] * travel[1] + travel[2] * travel[2]), day, clear, sun, thick, ts, f0[3], side[3], want, have, ct, g, high;
    float cy[5], cx[5], cc[5];
    sky_model m;
    int i;
    memset(e, 0, sizeof(float) * SKY_SLOTS * 4);
    if (!(sky > 0.0f) && !(haze > 0.0f)) return;
    if (len > 1e-6f) {
        float unit[3];
        for (i = 0; i < 3; i++) { unit[i] = travel[i] / len; toward[i] = -unit[i]; }
        day = sky_daylight(unit, colour);
    } else { toward[0] = 0.0f; toward[1] = 1.0f; toward[2] = 0.0f; day = 0.0f; } /* no sun known: night as far as the sky goes */
    /* A low sun (morning, evening: 12 degrees up) leaves the sky to the game's paintings of
     * dawn and dusk; Preetham's model is weakest there, and its pale glow took their colours
     * (seen at the Golden Gate mark facing the evening sun). Full share from 30 degrees up. */
    high = sky_smooth(0.17f, 0.5f, toward[1]);
    sky_weather(weather, &clear, &sun, &thick);
    /* the model with the sun at least 3 degrees up (lower, Preetham's fit is not made for it) */
    if (toward[1] < 0.0523f) {
        float h = sqrtf(toward[0] * toward[0] + toward[2] * toward[2]);
        toward[1] = 0.0523f;
        if (h > 1e-6f) { toward[0] *= 0.99863f / h; toward[2] *= 0.99863f / h; } else toward[0] = 0.99863f;
    }
    ts = acosf(sky_clampf(toward[1], -1.0f, 1.0f));
    sky_preetham(SKY_TURBIDITY * (weather == 1 ? 1.4f : 1.0f), ts, &m);
    for (i = 0; i < 3; i++) e[0][i] = toward[i];
    for (i = 0; i < 4; i++) { e[1][i] = m.perez[0][i]; e[2][i] = m.perez[1][i]; e[3][i] = m.perez[2][i]; }
    e[4][0] = m.perez[0][4]; e[4][1] = m.perez[1][4]; e[4][2] = m.perez[2][4];
    for (i = 0; i < 5; i++) { cy[i] = m.perez[0][i]; cx[i] = m.perez[1][i]; cc[i] = m.perez[2][i]; }
    e[4][3] = m.zenith[0] / sky_perez(cy, 1.0f, ts);
    e[5][0] = m.zenith[1] / sky_perez(cx, 1.0f, ts);
    e[5][1] = m.zenith[2] / sky_perez(cc, 1.0f, ts);
    /* brightness tied to the game's: the horizon at right angles to the sun SKY_ANCHOR times as
     * bright as the haze colour after the roll-off, Y / (1 + Y / cap) with cap = SKY_CAP times that */
    side[0] = toward[2]; side[1] = 0.0f; side[2] = -toward[0];
    len = sqrtf(side[0] * side[0] + side[2] * side[2]);
    if (len > 1e-6f) { side[0] /= len; side[2] /= len; } else side[0] = 1.0f;
    ct = side[1]; g = acosf(sky_clampf(side[0] * toward[0] + side[2] * toward[2], -1.0f, 1.0f));
    for (i = 0; i < 3; i++) f0[i] = sky_linear(fog[i]);
    want = SKY_ANCHOR * sky_lum(f0); have = e[4][3] * sky_perez(cy, ct, g);
    e[4][3] *= have > 1e-9f ? want / (1.0f - 1.0f / SKY_CAP) / have : 0.0f;
    e[6][3] = want > 1e-9f ? SKY_CAP * want : 0.0f;
    e[0][3] = sky > 0.0f ? sky_clampf(sky, 0.0f, 1.0f) * day * clear * high : 0.0f;
    e[5][2] = sky > 0.0f ? sky_clampf(sky, 0.0f, 1.0f) * day * sun : 0.0f;
    e[5][3] = sky > 0.0f ? e[0][3] : day * clear;
    e[6][0] = haze > 0.0f ? SKY_HAZE_BETA * SKY_HAZE_SCALE * haze * thick : 0.0f;
    e[6][1] = SKY_HAZE_HEIGHT;
    e[6][2] = haze > 0.0f ? SKY_HAZE_SCALE * haze : 0.0f;
}

/* The haze's optical depth (aerosols only, per unit of their sea-level extinction) along
 * the straight path from a camera at height y0 to a point at height y1, d metres away:
 * the integral of exp(-height / H) along it. */
static inline float sky_haze_path(float y0, float y1, float d, float H)
{
    float x = (y1 - y0) / H, f = fabsf(x) > 1e-3f ? (1.0f - expf(-x)) / x : 1.0f - 0.5f * x;
    return expf(-(y0 > 0.0f ? y0 : 0.0f) / H) * d * f;
}

/* How much of a surface's light gets through the haze (red, green, blue), as modern.frag
 * works it out from the packed values: from a camera at height y0 to a point at height y1, d
 * metres away. */
static inline void sky_haze_through(const float e[SKY_SLOTS][4], float y0, float y1, float d, float t[3])
{
    int i;
    for (i = 0; i < 3; i++) t[i] = e[6][0] > 0.0f ? expf(-(sky_rayleigh[i] * e[6][2] * d + e[6][0] * sky_haze_path(y0, y1, d, e[6][1]))) : 1.0f; /* (off: the shader does not run it) */
}


/* Colour from the game, light from the model (research 92; the owner, 2026-11-27: with the
 * model's colours the sky was dull and the picture washed out against the original). Where
 * the game paints its sky blue, the sky keeps the game's colour and is made brighter or
 * darker as the model's brightness in that direction stands to its brightness in a
 * reference direction (10 degrees up at right angles to the sun, what a level camera sees):
 * brighter towards the sun, deeper overhead, the game's level in between. The factor stays
 * within SKY_SHAPE_LOW and SKY_SHAPE_HIGH. */
#define SKY_SHAPE_LOW 0.5f
#define SKY_SHAPE_HIGH 2.5f
#define SKY_REF_UP 0.17365f      /* sin 10 degrees */
#define SKY_REF_SIDE 0.98481f    /* cos 10 degrees */
static inline void sky_reference(const float e[SKY_SLOTS][4], float ref[3])
{
    float x = e[0][2], z = -e[0][0], len = sqrtf(x * x + z * z);
    if (len > 1e-6f) { x /= len; z /= len; } else { x = 1.0f; z = 0.0f; } /* (the sun overhead: any side) */
    ref[0] = x * SKY_REF_SIDE; ref[1] = SKY_REF_UP; ref[2] = z * SKY_REF_SIDE;
}
static inline void sky_shaped(const float e[SKY_SLOTS][4], const float game[3], const float v[3], float rgb[3])
{
    float ref[3], s[3], a, b, k;
    int i;
    sky_clear(e, v, s); a = sky_lum(s);
    sky_reference(e, ref); sky_clear(e, ref, s); b = sky_lum(s);
    k = b > 1e-9f ? sky_clampf(a / b, SKY_SHAPE_LOW, SKY_SHAPE_HIGH) : 1.0f;
    for (i = 0; i < 3; i++) rgb[i] = game[i] * k;
}

/* The light the haze puts in place of what it dims, per channel (research 92): each part of
 * the air scatters in its own colour, in proportion to its share of the dimming: the air's
 * molecules (Rayleigh: tr, their optical depth per channel) the blue of the clear sky
 * (blue: linear light; modern.frag takes the model 30 degrees up in the direction looked
 * along), the aerosols (ta) the haze colour (fog: linear light). Before, all of it was the
 * haze colour, which by day is pale, and the far city went grey. */
static inline void sky_air(const float blue[3], const float fog[3], const float tr[3], float ta, float air[3])
{
    int i;
    for (i = 0; i < 3; i++) {
        float sum = tr[i] + ta;
        air[i] = sum > 1e-12f ? (tr[i] * blue[i] + ta * fog[i]) / sum : fog[i];
    }
}
#endif
