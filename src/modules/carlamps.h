/* The lamps of a car that is not drawn, from its placement alone (research 72, 78): the
 * plain arithmetic of module vkr's night lights, without Windows or the game, so that
 * tests/host/test_carlamps.c can check it on any machine. */
#ifndef MM2FIX_CARLAMPS_H
#define MM2FIX_CARLAMPS_H

#include <math.h>
#include <stdint.h>

/* A placement as the game keeps it: three axes (x, y, z: the car's right, up and back),
 * then the position. A lamp `ahead` metres along the car's nose (negative: behind its
 * middle) and `up` metres above its middle; the beam's direction runs along the nose,
 * level, tipped a little down. Returns 0 for a car standing on its nose or tail (no
 * level direction). */
static inline int car_lamp(const float *p, float ahead, float up, float *pos, float *dir)
{
    float fx = -p[6], fz = -p[8], len = sqrtf(fx * fx + fz * fz);
    if (!(len >= 0.3f)) return 0;
    fx /= len; fz /= len;
    pos[0] = p[9] + fx * ahead; pos[1] = p[10] + up; pos[2] = p[11] + fz * ahead;
    dir[0] = fx; dir[1] = -0.10f; dir[2] = fz;
    return 1;
}

/* Where a traffic car sits in the game's array of them (cars at `base`, `count` of
 * `size` bytes each): its number, or -1 for a pointer that is not one of them. */
static inline int traffic_slot(uintptr_t base, uintptr_t car, int count, uintptr_t size)
{
    uintptr_t at;
    if (!base || car < base || count <= 0) return -1;
    at = (car - base) / size;
    if ((car - base) % size || at >= (uintptr_t)count) return -1;
    return (int)at;
}

/* Is a point of the world inside a camera's view (Direct3D matrices: row vectors, the
 * picture from -w to w in x and y, in front of the camera)? A traffic car not drawn
 * although its middle is in view is hidden (behind a building: the game leaves out what
 * lies in rooms it does not see); its light would come through the walls. */
static inline int in_view(const float *view, const float *proj, const float *p)
{
    float v[4], c[4];
    int k;
    for (k = 0; k < 4; k++) v[k] = p[0] * view[k] + p[1] * view[4 + k] + p[2] * view[8 + k] + view[12 + k];
    for (k = 0; k < 4; k++) c[k] = v[0] * proj[k] + v[1] * proj[4 + k] + v[2] * proj[8 + k] + v[3] * proj[12 + k];
    return c[3] > 0.0f && fabsf(c[0]) <= c[3] && fabsf(c[1]) <= c[3];
}

/* Does a beam from `pos` along `dir` reach the picture: a point 12 m or 30 m along it in
 * view? A car behind the camera that drives away lights nothing that can be seen. */
static inline int beam_in_view(const float *view, const float *proj, const float *pos, const float *dir)
{
    static const float along[2] = { 12.0f, 30.0f };
    int k;
    for (k = 0; k < 2; k++) {
        float p[3] = { pos[0] + dir[0] * along[k], pos[1] + dir[1] * along[k], pos[2] + dir[2] * along[k] };
        if (in_view(view, proj, p)) return 1;
    }
    return 0;
}

/* A headlight beam's cone (research 80, the owner's choice B): with soft sides it fades
 * from 60 degrees all the way to straight ahead (cosine 0.5, the whole cone a fade);
 * without, the first shape: 44 degrees, fading over its outer 40 % only, which showed as
 * two straight edges from beside the roof. `cone` is the cosine of half the opening
 * angle, `edge` how much of the cone the side fades over (vkr_local_light). */
static inline void headlight_cone(int soft_sides, float *cone, float *edge)
{
    if (soft_sides) { *cone = 0.5f; *edge = 1.0f; }
    else { *cone = 0.72f; *edge = 0.4f; }
}

/* Measured on drawn traffic cars (research 78): the beam's origin found from their glows
 * lay 1.7 to 4 m ahead of the middle (a bus 7.6) and 0.6 to 0.85 m up. */
#define TRAFFIC_LAMP_AHEAD 2.0f
#define TRAFFIC_LAMP_UP 0.75f

#endif
