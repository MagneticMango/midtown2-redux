/* Plain logic for the flashing lights of police cars (research 68), kept apart so that
 * the host tests can run it.
 *
 * The game draws each lamp of a light bar as a glow with the headlights' texture
 * (lt_glow), tinted by its vertex colour (red 121 12 12, blue 8 0 121 in build 3393)
 * and growing and shrinking as it flashes: from nothing to about 1.36 m from its middle
 * to a corner. A headlight's glow is white or nearly so. */
#ifndef SIRENGLOW_H
#define SIRENGLOW_H
#include <math.h>

enum { SIREN_NONE, SIREN_RED, SIREN_BLUE };
#define SIREN_FULL_SIZE 1.3f

/* Which lamp of a light bar a glow of this colour is (0..255 each), if any. */
static inline int siren_colour(float r, float g, float b)
{
    if (r >= 40.0f && r > 3.0f * b && r > 3.0f * g) return SIREN_RED;
    if (b >= 40.0f && b > 3.0f * r && b > 3.0f * g) return SIREN_BLUE;
    return SIREN_NONE;
}

/* How bright the lamp is at this moment (0..1), from the size of its glow. */
static inline float siren_pulse(float size)
{
    float p = size / SIREN_FULL_SIZE;
    return p < 0.0f ? 0.0f : p > 1.0f ? 1.0f : p;
}

/* How bright a lamp of a light bar is from where the camera stands (0..1), by the game's
 * own rule for its glow: the lamp is a turning spot, strongest along its direction,
 * falling off as the cosine of the angle to the power of its exponent, dark behind. */
static inline float siren_facing(const float *dir, const float *to_camera, float exponent)
{
    float d2 = to_camera[0] * to_camera[0] + to_camera[1] * to_camera[1] + to_camera[2] * to_camera[2], c, p = 1.0f;
    int i, n = exponent < 0.5f ? 0 : exponent > 16.0f ? 16 : (int)(exponent + 0.5f);
    if (d2 < 1e-6f) return 1.0f;
    c = (dir[0] * to_camera[0] + dir[1] * to_camera[1] + dir[2] * to_camera[2]) / (float)sqrt((double)d2);
    if (c <= 0.0f) return 0.0f;
    if (c > 1.0f) c = 1.0f;
    for (i = 0; i < n; i++) p *= c;
    return p;
}

/* With its siren on the game strobes a police car's two headlights together (their glows
 * go from nothing to full size and back within about five frames, some seven times a
 * second). How strong the car's beam is at this moment, as a share of an ordinary beam:
 * at night the dipped beam stays and the strobe goes above it; by day only the flashes
 * show, and faintly. `pulse` is the mean of the two lamps' siren_pulse: each lamp gives
 * half the beam (the player's car flashes both together, a car of the game's in turn). */
static inline float siren_beam(float pulse, int night)
{
    if (pulse < 0.0f) pulse = 0.0f;
    if (pulse > 1.0f) pulse = 1.0f;
    return night ? 0.45f + 0.85f * pulse : 0.15f * pulse;
}

/* A police car's two headlights with the siren on are turning lamps (research 78; our
 * decompile of 0x4CED50): each frame the game turns the first by +SIREN_TURN times the
 * frame's seconds about the upright, the second by as much the other way (constants at
 * 0x5B2D24 and 0x5B2D20), and draws their glows by the rule of siren_facing; with the
 * siren off both point ahead. The glows are drawn, and the lamps turned, only while the
 * car is drawn. Here, for a car that is not drawn: forward (fx, fz), each lamp's angle
 * turned so far, each lamp's exponent; how bright the pair looks from the camera (0..1),
 * each lamp giving half, as siren_pulse's mean does for a drawn car. The turn is the
 * game's own: x' = cos a x + sin a z, z' = cos a z - sin a x (0x4C03D0). */
#define SIREN_TURN 42.41f /* radians a second: one turn in 0.148 s, about nine frames at 60 a second */
static inline float siren_headlamps(float fx, float fz, const float *angle, const float *exponent, const float *to_camera)
{
    float p = 0.0f;
    int k;
    for (k = 0; k < 2; k++) {
        float c = cosf(angle[k]), s = sinf(angle[k]), dir[3] = { c * fx + s * fz, 0.0f, c * fz - s * fx };
        p += 0.5f * siren_facing(dir, to_camera, exponent[k]);
    }
    return p;
}

#endif
