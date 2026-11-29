/* Which world matrices are fit to draw with (module worldguard, research 111). Plain logic,
 * also built for the host by the tests (tests/host/test_worldguard.c).
 *
 * A police car's wheels came from the game with NaN or 10^36 in their world matrix during a
 * chase (the car's body was fine); drawn, a wheel became a sheet across the whole picture,
 * in our renderer and the game's alike. A real placement in the cities stays far inside
 * WORLD_LIMIT: in five frames of that chase the largest element of any sane matrix was
 * 1325 (a position in metres), the rotation and scale parts about 1. */
#ifndef MM2FIX_WORLDGUARD_H
#define MM2FIX_WORLDGUARD_H
#include <math.h>
#include <string.h>

#define WORLD_LIMIT 1.0e5f /* metres, and as a factor: far beyond any real placement */

/* 1 when every element is a number within WORLD_LIMIT (NaN fails the comparison) */
static inline int world_sane(const float m[16])
{
    int i;
    for (i = 0; i < 16; i++)
        if (!(fabsf(m[i]) <= WORLD_LIMIT)) return 0;
    return 1;
}

/* A car's wheels placed by the game: the four wheels' matrices (twelve floats each, as the
 * car's draw reads them) all fit to draw with. A police car parked in the city keeps four
 * wheels whose matrices the game has not yet written (research 111): random memory. */
static inline int wheels_placed(const float m[4][12])
{
    int i, k;
    for (i = 0; i < 4; i++)
        for (k = 0; k < 12; k++)
            if (!(fabsf(m[i][k]) <= WORLD_LIMIT)) return 0;
    return 1;
}

/* The test switch's broken matrix: `m` with rotation parts of 10^36, as one of the wheels had. */
static inline void world_broken(const float m[16], float out[16])
{
    memcpy(out, m, 16 * sizeof(float));
    out[1] = 1.3057717e36f; out[4] = 1.3057717e36f; out[9] = -1.8081703e36f;
}

#endif
