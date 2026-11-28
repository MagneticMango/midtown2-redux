/* Plain logic: the list of small lights of a frame, nearest first (signals, tail lights,
 * the lamps of police light bars), kept apart so that the host tests can run it.
 *
 * The game draws a glow once per view that shows it: with the rear mirror up a lamp can
 * come twice in one frame, at the same place (research 71: a police car's lamps in the
 * road view and in the mirror, sizes a little apart). A lamp is one light: the first
 * glow at a place stands, a later one from another view within SMALL_SAME_PLACE of it
 * is left out. The road view is drawn first, so its glow is the one taken. (Two glows
 * at one place within one view are the game's doing and stay two, as before.) */
#ifndef SMALLLIGHTS_H
#define SMALLLIGHTS_H
#include <math.h>
#include <stdint.h>
#include <string.h>

#define MAX_SMALL_LIGHTS 12
#define SMALL_SAME_PLACE 0.25f
typedef struct { float d, pos[3], color[3], range; int siren, instant; uint32_t view; } small_light; /* instant: a brake light, not faded (research 103) */

static inline int same_place(const float *a, const float *b)
{
    return fabsf(a[0] - b[0]) < SMALL_SAME_PLACE && fabsf(a[1] - b[1]) < SMALL_SAME_PLACE && fabsf(a[2] - b[2]) < SMALL_SAME_PLACE;
}

/* `list` has room for MAX_SMALL_LIGHTS + 1. Returns 1 if the light was taken, 0 if it was
 * too far, or a lamp already in the list. */
static inline int small_add(small_light *list, uint32_t *n, float reach, const float *pos, const float *cam, float r, float g, float b, float range, int siren, uint32_t view)
{
    float dist = sqrtf((pos[0] - cam[0]) * (pos[0] - cam[0]) + (pos[1] - cam[1]) * (pos[1] - cam[1]) + (pos[2] - cam[2]) * (pos[2] - cam[2]));
    uint32_t j;
    if (dist > reach || (*n == MAX_SMALL_LIGHTS && dist >= list[*n - 1].d)) return 0;
    for (j = 0; j < *n; j++) if (list[j].view != view && same_place(list[j].pos, pos)) return 0;
    j = *n < MAX_SMALL_LIGHTS ? (*n)++ : *n - 1;
    for (; j > 0 && list[j - 1].d > dist; j--) list[j] = list[j - 1];
    list[j].d = dist; memcpy(list[j].pos, pos, 12); list[j].color[0] = r; list[j].color[1] = g; list[j].color[2] = b;
    list[j].range = range; list[j].siren = siren; list[j].view = view; list[j].instant = 0;
    return 1;
}

#endif
