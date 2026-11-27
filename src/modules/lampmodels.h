/* Which lamps shine all round, by the game's name for the lamp's model (research 100; module
 * vkr's night lights). Plain logic, no game memory: module scene reads the name
 * (scene_model_name), only these patterns are kept here.
 *
 * A street lamp hangs from an arm and shines down and to the sides. The lights on the Golden
 * Gate bridge's main cables (sp_light_white_..., 38 of them, up to 169 m high) and Chinatown's
 * lanterns (sp_chinalight_...) are point lights: they shine all round (the owner,
 * 2026-11-28: the cable lights threw downward cones into the fog; "These are point lights").
 * The lanterns were already told by their post (straight under the glow); the name makes it
 * sure for both. The game's version suffix (_f, _m, ...) is left open, case does not matter. */
#ifndef MM2_LAMPMODELS_H
#define MM2_LAMPMODELS_H
#include <stddef.h>

static inline int lampmodels_starts(const char *name, const char *p)
{
    for (; *p; name++, p++) {
        char c = *name >= 'A' && *name <= 'Z' ? (char)(*name - 'A' + 'a') : *name;
        if (c != *p) return 0;
    }
    return *name == 0 || *name == '_';   /* the whole stem, then nothing or the version */
}

static inline int lamp_model_round(const char *name)
{
    static const char *const round_[] = { "sp_light_white", "sp_chinalight" };
    size_t i;
    if (!name || !*name) return 0;
    for (i = 0; i < sizeof(round_) / sizeof(round_[0]); i++)
        if (lampmodels_starts(name, round_[i])) return 1;
    return 0;
}

#endif
