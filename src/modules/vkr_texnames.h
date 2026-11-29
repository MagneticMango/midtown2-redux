/* What a surface is made of, from the game's name for its texture (module vkr; research 49,
 * 54, 59, 60, 89). Plain logic, no game memory: the patterns are the game's naming
 * conventions, read from its texture list (the names stay game data: only these patterns
 * are kept here). The order is the one used before research 89: water, glass, ground,
 * plants; then the two classes of the enhanced option Materials:
 *   metal (VKR_MAT_METAL): bare or galvanized metal: poles, lamp posts, rails and railings,
 *     metal plates and brushed metal, manhole covers, grates;
 *   painted (VKR_MAT_PAINTED): painted street furniture and signs: the props (p_...) but
 *     banners, cardboard, fruit, flowers, wood and trees; road and street signs, traffic
 *     signals, parking meters, mail and news boxes, telephones, bollards, fences,
 *     dumpsters, bins, the Golden Gate bridge's steel (painted orange) and trusses.
 * Unpaved ground (VKR_MAT_EARTH, research 109): the ground's names with mud, dirt or gravel.
 * A vehicle's textures (v...) are never metal or painted: a car's own material comes from
 * the draw (lacquer for the detailed car, research 49). Rusty metal is left as it is
 * (rough, as stone); so are concrete rails (jersey barriers), the rails in a road (ground)
 * and walls whose names mention a fence in front of brick. Names with "sign" are real signs
 * (looked at in the archive: road signs, the gate in Chinatown, the wharf's, Ghirardelli's
 * lettering, London's metro and castle signs). */
#ifndef VKR_TEXNAMES_H
#define VKR_TEXNAMES_H
#include <string.h>
#include "../vkr/vkr.h"

static inline int texnames_lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }
/* name begins with p (p in lower case; name in any case) */
static inline int texnames_starts(const char *name, const char *p)
{
    for (; *p; p++, name++) if (!*name || texnames_lower((unsigned char)*name) != *p) return 0;
    return 1;
}
/* name contains p */
static inline int texnames_has(const char *name, const char *p)
{
    for (; *name; name++) if (texnames_starts(name, p)) return 1;
    return 0;
}
static inline int texnames_is(const char *name, const char *p) { return texnames_starts(name, p) && strlen(name) == strlen(p); }
static inline int texnames_any(const char *name, const char *const *list)
{
    for (; *list; list++) if (texnames_has(name, *list)) return 1;
    return 0;
}

/* The bare metals and the painted ones (patterns found anywhere in the name). */
static inline uint32_t texnames_dry(const char *name)
{
    static const char *const not_these[] = { "rust", "jersey", "conc", "brick", "banner", "cardbord", "fruit", "flower", "wood", "tree", "glow", NULL };
    static const char *const metal[] = { "metal", "pole", "lightpost", "railing", "_rail", "rail_", "manhole", "grate", "steel", "chrome", NULL };
    static const char *const painted[] = { "sign", "stoplight", "trafficlight", "signalunit", "parkmeter", "mailbox", "phone", "callbox", "news",
                                           "busstop", "bollard", "fence", "dumpster", "wastecan", "canrecycl", "streetbox", "hydrant",
                                           "ggbridge", "truss", "stringer", NULL };
    if (texnames_lower((unsigned char)name[0]) == 'v') return VKR_MAT_NONE;
    if (texnames_any(name, not_these)) return VKR_MAT_NONE;
    if (texnames_has(name, "ggbridge")) return VKR_MAT_PAINTED; /* (its rails and posts too: all of it painted) */
    if (texnames_any(name, metal) || texnames_is(name, "sp_light")) return VKR_MAT_METAL;
    if (texnames_any(name, painted) || texnames_starts(name, "p_")) return VKR_MAT_PAINTED;
    return VKR_MAT_NONE;
}

/* The material for a texture of the game's (VKR_MAT_). dry: 0 = the classes before research
 * 89 only (water, glass, ground, plants). */
static inline uint32_t texnames_material(const char *name, int dry)
{
    char c0, c1;
    int ground;
    if (!name || !name[0]) return VKR_MAT_NONE;
    /* water: s_ocean..., s_water, s_pond... (fountains and ponds), s_thames... (London) */
    if (texnames_starts(name, "s_ocean") || texnames_starts(name, "s_water") || texnames_starts(name, "s_thames") || texnames_starts(name, "s_pond")) return VKR_MAT_WATER;
    /* the buildings' see-through panes (s_glass, s_glass_light, glass_light: mostly half transparent) */
    if (texnames_starts(name, "s_glass") || texnames_is(name, "glass_light")) return VKR_MAT_GLASS;
    /* roads, pavements, grass: r<digit>..., r_..., rinter, rfwy, rxwalk, swalk, s_asphalt, s_concrt, s_grass */
    c0 = (char)texnames_lower((unsigned char)name[0]); c1 = name[1];
    ground = c0 == 'r' && ((c1 >= '0' && c1 <= '9') || c1 == '_' || texnames_starts(name, "rinter") || texnames_starts(name, "rfwy") || texnames_starts(name, "rxwalk"));
    ground = ground || texnames_starts(name, "swalk") || texnames_starts(name, "s_asphalt") || texnames_starts(name, "s_concrt") || texnames_starts(name, "s_grass");
    /* unpaved ground (s_grass2mud, s_grassndirt, r2_dirtwalk, r1_gravel...): ground, but its brown is no
     * road paint (research 109: the mud by the Golden Gate's pond was painted yellow, like sand) */
    if (ground && (texnames_has(name, "mud") || texnames_has(name, "dirt") || texnames_has(name, "gravel"))) return VKR_MAT_EARTH;
    if (ground) return VKR_MAT_GROUND;
    /* palms and trees: palm..., tree..., p_tree... */
    if (texnames_starts(name, "palm")) return VKR_MAT_PALM;
    if (texnames_starts(name, "tree") || texnames_starts(name, "p_tree")) return VKR_MAT_PLANT;
    return dry ? texnames_dry(name) : VKR_MAT_NONE;
}

#endif
