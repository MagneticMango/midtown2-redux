/* lod: full-detail models from further away.
 *
 * The game draws every object of the city (buildings' fronts, props, vehicles) in one of
 * four versions by its distance from the camera, and not at all beyond a fourth distance.
 * The distances are four numbers set by one function from the "object detail" option.
 * At the highest option: full detail to 70 m, medium to 130 m, low to 200 m, the lowest
 * to 300 m. On a screen of today the changes are plain to see (the owner, 2026-11-24:
 * "the pop in from low to high is very noticeable").
 *
 * This module lets the game set its numbers and then multiplies them by [lod] Scale
 * (percent). The game's own choice between the versions is untouched; it only happens
 * further out. More triangles are drawn; research 67 has what that costs. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <string.h>

static void (__thiscall *real_set)(void *level, int detail);
static float g_scale = 1.0f;

static void scale_them(const char *when)
{
    float *v[4] = { (float *)GAME_LOD_MEDIUM_FROM, (float *)GAME_LOD_LOW_FROM, (float *)GAME_LOD_LOWEST_FROM, (float *)GAME_LOD_NOTHING_FROM };
    float was[4];
    int i;
    for (i = 0; i < 4; i++) { was[i] = *v[i]; *v[i] = was[i] * g_scale; }
    log_printf("lod: %s: full detail to %.0f m (the game: %.0f), medium to %.0f (%.0f), low to %.0f (%.0f), nothing beyond %.0f (%.0f)", when,
               (double)*v[0], (double)was[0], (double)*v[1], (double)was[1], (double)*v[2], (double)was[2], (double)*v[3], (double)was[3]);
}

static void __thiscall my_set(void *level, int detail)
{
    real_set(level, detail);
    scale_them("the game set its object detail");
}

static void init(void)
{
    static const BYTE expect[GAME_LOD_SET_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08 }; /* push ebp; mov ebp, esp; mov eax, [ebp+8] */
    int percent = cfg_int("lod", "Scale", 300);
    if (memcmp((void *)GAME_LOD_SET_FN, expect, sizeof(expect)) != 0) {
        log_printf("lod: unexpected code at %p, module not installed", (void *)GAME_LOD_SET_FN);
        return;
    }
    if (percent < 100) percent = 100;   /* never nearer than the game */
    if (percent > 1000) percent = 1000;
    g_scale = (float)percent / 100.0f;
    *(void **)&real_set = hook_function((void *)GAME_LOD_SET_FN, my_set, GAME_LOD_SET_PROLOGUE);
    if (!real_set) { log_printf("lod: the hook could not be installed"); return; }
    log_printf("lod: object detail distances times %.2f once the game has set them", (double)g_scale);
}

const mm2_module mod_lod = { "lod", 0, init, NULL };
