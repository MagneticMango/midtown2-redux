/* The distance fog, reshaped (research 95; enhanced option Fog, off as shipped).
 *
 * The game's fog is linear in distance from its start to its end (by day in San Francisco
 * 600 to 1000 m) and fades to one colour: everything beyond its start loses colour and
 * contrast evenly, and the far city looked dull (the owner, 2026-11-27, of the physical haze
 * laid on top of it, which was dropped for this). It is there to hide where the game stops
 * drawing, so its end stays: what this changes is how it gets there.
 *   - Late: the fog the game gives (0 at its start, 1 at its end) is raised to the power
 *     1 + FOG_LATE x strength: clear for longer, closing in towards the end.
 *   - Low (a share, FogLow): real fog lies low; above FOG_GROUND it thins by e every
 *     FOG_THIN metres (the hills clearer than the bay).
 *   - Back to the game's: from FOG_GAME_FROM of the way on the reshaped fog turns back into
 *     the game's, which it is from FOG_GAME_TO on (research 109): the game stops drawing
 *     parts of the city well before its fog's end (the Golden Gate's deck at 900 m of 600 to
 *     1000), and left clearer than the game leaves them, those cut edges showed.
 *   - The end: from FOG_END_FROM of the way on, the game's own fog wins again, so that the
 *     edge of what the game draws stays hidden (smoothstep to all fog at the end).
 * In the game's fog and rain (weather 2 and 3) its fog stays as it is: there the fog is the
 * weather. With the sky option on, the fog fades into the sky behind it (modern.frag).
 *
 * What the renderer passes to the shaders (frame_ubo.enh[3]): x = strength (0 = the game's
 * fog as it is), y = the low share (0..1), zw = 0. modern.frag mirrors fog_seen (static test).
 * No allocation, no state of its own. */
#ifndef VKR_FOG_H
#define VKR_FOG_H
#include <math.h>

#define FOG_LATE 2.0f      /* at strength 1 the game's fog cubed: half way through its range 0.125 instead of 0.5 */
#define FOG_GROUND 0.0f    /* metres: the water's level in San Francisco */
#define FOG_THIN 60.0f     /* metres over which low fog thins to 1/e */
#define FOG_END_FROM 0.8f  /* of the game's range: from here the game's own fog comes back */
#define FOG_GAME_FROM 0.5f /* of the game's range: from here the reshaped fog turns back into the game's (research 109) */
#define FOG_GAME_TO 0.75f  /* ... which it is from here on: where the game stops drawing the Golden Gate's deck */

static inline float fog_clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float fog_smooth(float a, float b, float x) { float t = fog_clampf((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

/* The values for one view. strength: the option's (0 = off); low: FogLow (0..1);
 * weather: 0 clear, 1 cloudy, 2 foggy, 3 raining, -1 not known (as clear). */
static inline void fog_values(float strength, float low, int weather, float e[4])
{
    int on = strength > 0.0f && weather < 2;
    e[0] = on ? strength : 0.0f;
    e[1] = on ? fog_clampf(low, 0.0f, 1.0f) : 0.0f;
    e[2] = e[3] = 0.0f;
}

/* How much of a surface is seen through the fog (1 = all, 0 = only fog): from the game's
 * visibility (game: 1 before its fog starts, 0 at its end, linear between) and the surface's
 * height in the world (metres). */
static inline float fog_seen(float game, float y, const float e[4])
{
    float f = 1.0f - fog_clampf(game, 0.0f, 1.0f), late, low, h;
    if (!(e[0] > 0.0f)) return 1.0f - f;
    late = powf(f, 1.0f + FOG_LATE * e[0]);
    low = expf(-(y - FOG_GROUND > 0.0f ? y - FOG_GROUND : 0.0f) / FOG_THIN);
    h = late * (1.0f - e[1] + e[1] * low);
    h += (f - h) * fog_smooth(FOG_GAME_FROM, FOG_GAME_TO, f);
    return 1.0f - fog_clampf(h > fog_smooth(FOG_END_FROM, 1.0f, f) ? h : fog_smooth(FOG_END_FROM, 1.0f, f), 0.0f, 1.0f);
}

#endif
