/* Maps for the ground, made from the game's road and pavement pictures (vkr_ground.c). */
#ifndef VKR_GROUND_H
#define VKR_GROUND_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* rgba: the picture, w x h, 4 bytes per pixel. name: the game's name for it. Returns a map
 * (r, g lean; b height; a wheel tracks) of *mw x *mh to be freed by the caller, or NULL
 * when the picture has neither joints nor lanes. what: a few words for the log. */
uint8_t *ground_map(const uint8_t *rgba, int w, int h, const char *name, int *mw, int *mh, char *what, size_t what_size);

#endif
