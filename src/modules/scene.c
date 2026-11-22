/* scene: tells our renderer (module vkr) what each draw belongs to. Off by default and
 * experimental, like vkr.
 *
 * Direct3D only sees triangles. Shadows, reflections and better lighting need to know
 * whether a triangle is road, a car, the sky or one of the game's own fake shadows. The
 * game knows: it draws a frame of the city in one function (0x445820,
 * cityLevel::DrawRooms), in this order, for the list of rooms in view:
 *   1. the ground and buildings of each room (0x448330), then the batch of quads they
 *      left (0x4A5B80);
 *   2. the objects that stand still: for each, virtual function +0x08 (visible? at what
 *      detail) and +0x2C (draw);
 *   3. a batch of transparent effects (0x465630), then every object's flat shadow
 *      (virtual +0x30), drawn into a slightly nearer depth range;
 *   4. the objects that move (cars, pedestrians, props that were knocked over), +0x2C;
 *   5. objects with see-through parts that were put off until now (0x442B50);
 *   6. the glows of lamps and lights (virtual +0x38);
 *   7. the particles (0x465630 again), and last the weather's own particles (rain): the
 *      object at 0x62770C, virtual +0x04.
 * The sky is drawn before all that (0x464FB0, called at 0x4454C1).
 * Found by recording, for one frame, the code addresses behind every draw
 * (scripts/sites.sh, tools/drawsites.py), then reading the function (decompiled).
 *
 * The module wraps those calls. Around each it sets "what is being drawn now" (a kind and,
 * for objects, the object's address), which vkr reads for every draw it captures:
 *   - the direct calls are redirected to wrappers (call sites, original bytes checked);
 *   - the virtual ones through the objects' class tables: at the start of every frame
 *     the objects of the rooms in view are walked, and each class table met for the
 *     first time gets our functions in its draw, shadow and glow slots.
 * Nothing changes in what the game draws. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "../vkr/vkr.h"
#include <string.h>

static uint32_t g_kind;   /* a VKR_KIND_ value; 0 outside everything we wrap */
static void *g_object;
static int g_installed;

/* Readable memory? Asked from the system (no faults raised), remembered for the last region. */
static uintptr_t g_readable_lo, g_readable_hi; /* forgotten at the start of every lookup: the game frees memory between them */
static int readable(const void *p, size_t n)
{
    #define lo g_readable_lo
    #define hi g_readable_hi
    uintptr_t a = (uintptr_t)p;
    MEMORY_BASIC_INFORMATION mbi;
    if (a < 0x10000 || a + n < a) return 0; /* NULL, small numbers, -1 (seen as the lower-detail pointer) */
    if (a >= lo && a + n <= hi) return 1;
    if ( !VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || !(mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE))) return 0;
    if (a + n > (uintptr_t)mbi.BaseAddress + mbi.RegionSize) return 0;
    lo = (uintptr_t)mbi.BaseAddress; hi = lo + mbi.RegionSize;
    return 1;
    #undef lo
    #undef hi
}

/* The game's name for a texture, from one of its Direct3D surfaces (the one drawn with, or
 * the one it was loaded from); NULL when the game's list has neither. The list is read
 * once per `stamp` (the caller's frame number) into a table. */
const char *scene_texture_name(const void *surface, const void *source, unsigned long stamp)
{
    static struct { const void *surface; const char *name; } table[8192];
    static int count;
    static unsigned long read_at = ~0ul;
    int i;
    if (!g_installed) return NULL;
    g_readable_lo = g_readable_hi = 0;
    if (read_at != stamp) {
        const BYTE *t;
        int n = 0;
        read_at = stamp; count = 0;
        if (!readable((const void *)GAME_TEXTURE_LIST, 4)) return NULL;
        for (t = *(const BYTE **)GAME_TEXTURE_LIST; t && n < 20000 && readable(t, 0x34); n++) {
            const BYTE *l = t;
            int k;
            for (k = 0; l && k < 8 && readable(l, 0x34) && count < 8192; k++) {
                const void *s = *(const void *const *)(l + GAME_TEXTURE_SURFACE);
                const char *name = *(const char *const *)(l + GAME_TEXTURE_NAME);
                if (s && name && readable(name, 32)) { table[count].surface = s; table[count].name = name; count++; }
                l = *(const BYTE *const *)(l + GAME_TEXTURE_NEXT_LOD);
            }
            t = *(const BYTE *const *)(t + GAME_TEXTURE_NEXT);
        }
    }
    for (i = 0; i < count; i++)
        if (table[i].surface == surface || table[i].surface == source) return readable(table[i].name, 32) ? table[i].name : NULL;
    return NULL;
}

/* The weather of the running session: 0 clear, 1 cloudy, 2 foggy, 3 raining; -1 when not known. */
int scene_weather(void)
{
    const BYTE *state = *(const BYTE **)GAME_STATE_PTR;
    int w;
    if (!g_installed || !state) return -1;
    w = *(const int *)(state + GAME_STATE_WEATHER);
    return w >= 0 && w <= 3 ? w : -1;
}


void scene_current(unsigned int *kind, unsigned int *object)
{
    *kind = g_kind;
    *object = (unsigned int)(ULONG_PTR)g_object;
}

#define ENTER(k, obj) uint32_t prev_kind = g_kind; void *prev_object = g_object; g_kind = (k); g_object = (obj)
#define LEAVE() g_kind = prev_kind; g_object = prev_object

/* ---- the direct calls ---- */
typedef void (__thiscall *terrain_fn)(void *self, DWORD a, DWORD b);
typedef void (__cdecl *plain_fn)(void);
/* one stack argument, removed by the callee; whatever is in ecx is handed through, in case it is a member function */
typedef void (__thiscall *effects_fn)(void *self, DWORD which);
typedef void (__thiscall *this_fn)(void *self);

/* How many of the city's blocks the game draws in a frame, and how many different ones it has drawn so far. */
static void *g_pages_now[512], *g_pages_ever[4096];
static int g_npages_now, g_npages_last, g_npages_ever;
void scene_pages_info(int *last_frame, int *ever) { *last_frame = g_npages_last; *ever = g_npages_ever; }
static void note_page(void *page)
{
    int i;
    for (i = 0; i < g_npages_now; i++) if (g_pages_now[i] == page) return;
    if (g_npages_now < 512) g_pages_now[g_npages_now++] = page;
    for (i = 0; i < g_npages_ever; i++) if (g_pages_ever[i] == page) return;
    if (g_npages_ever < 4096) g_pages_ever[g_npages_ever++] = page;
}
static void __thiscall w_terrain(void *self, DWORD a, DWORD b) { ENTER(VKR_KIND_WORLD, NULL); note_page(self); ((terrain_fn)GAME_ROOM_TERRAIN_DRAW_FN)(self, a, b); LEAVE(); }
/* The survey: blocks near the camera that the game does not draw (out of sight) are drawn
 * here once, at full detail, a few per frame, right after the game's own blocks. On screen
 * they change nothing (they are out of sight); module vkr keeps what it is handed, so their
 * buildings cast shadows into the picture from then on. */
static int g_survey = 1;
static BYTE g_surveyed[GAME_LEVEL_MAX_ROOMS / 8];
static DWORD g_survey_level, g_survey_next;
static LONG g_survey_count;
int scene_survey_count(void) { return (int)g_survey_count; }
unsigned int scene_level_stamp(void) { return (unsigned int)g_survey_level; }
static void survey(void)
{
    DWORD *level, *info, *pages, n, tried;
    float cam[3], fwd[2];
    int budget = 2, k;
    g_readable_lo = g_readable_hi = 0;
    if (!readable((const void *)GAME_LEVEL_PTR, 4) || !readable((const void *)GAME_PAGE_TABLE_PTR, 4)) return;
    level = *(DWORD **)GAME_LEVEL_PTR; pages = *(DWORD **)GAME_PAGE_TABLE_PTR;
    if (!level || !pages || !readable(level, 0x10)) return;
    n = level[GAME_LEVEL_ROOM_COUNT / 4]; info = (DWORD *)level[GAME_LEVEL_ROOMS / 4];
    if (n < 2 || n > GAME_LEVEL_MAX_ROOMS || !info || !readable(info, n * 4) || !readable(pages, n * 4)) return;
    if ((DWORD)(ULONG_PTR)pages != g_survey_level) { g_survey_level = (DWORD)(ULONG_PTR)pages; memset(g_surveyed, 0, sizeof(g_surveyed)); g_survey_next = 1; } /* another city loaded */
    if (!g_survey) return;
    telemetry_camera(cam, fwd);
    for (tried = 0; tried < n && budget > 0; tried++) {
        DWORD r = g_survey_next, ambient;
        const float *c;
        float dx, dz, within;
        g_survey_next = r + 1 < n ? r + 1 : 1;
        if ((g_surveyed[r / 8] >> (r % 8)) & 1 || !pages[r] || !info[r] || !readable((const void *)info[r], 0x20)) continue;
        c = (const float *)(info[r] + GAME_ROOM_SPHERE);
        dx = c[0] - cam[0]; dz = c[2] - cam[2]; within = 300.0f + c[3];
        if (dx * dx + dz * dz > within * within) continue;
        g_surveyed[r / 8] |= (BYTE)(1 << (r % 8));
        for (k = 0; k < g_npages_now; k++) if (g_pages_now[k] == (void *)pages[r]) break;
        if (k < g_npages_now) continue; /* the game drew it itself in this frame */
        if (!readable((const void *)pages[r], 0x20)) continue;
        {
            DWORD was_ambient = *(DWORD *)GAME_ROOM_AMBIENT_NOW; BYTE was_detail = *(BYTE *)GAME_ROOM_DETAIL_NOW;
            ambient = *(DWORD *)(info[r] + GAME_ROOM_AMBIENT);
            *(DWORD *)GAME_ROOM_AMBIENT_NOW = ambient; *(BYTE *)GAME_ROOM_DETAIL_NOW = 0; /* as the game's loop sets them: 3 - detail */
            ((terrain_fn)GAME_ROOM_TERRAIN_DRAW_FN)((void *)pages[r], 3, ambient);
            *(DWORD *)GAME_ROOM_AMBIENT_NOW = was_ambient; *(BYTE *)GAME_ROOM_DETAIL_NOW = was_detail;
        }
        g_survey_count++;
        budget--;
    }
}
static void __cdecl w_terrain_flush(void) { ENTER(VKR_KIND_WORLD, NULL); survey(); ((plain_fn)GAME_QUAD_FLUSH_FN)(); LEAVE(); }
static void __thiscall w_effects(void *self, DWORD which) { ENTER(VKR_KIND_EFFECT, NULL); ((effects_fn)GAME_EFFECTS_DRAW_FN)(self, which); LEAVE(); }
static void __thiscall w_late_objects(void *self) { ENTER(VKR_KIND_PROP, NULL); ((this_fn)GAME_LATE_OBJECTS_DRAW_FN)(self); LEAVE(); }
static void __thiscall w_sky(void *self) { g_npages_last = g_npages_now; g_npages_now = 0; ENTER(VKR_KIND_SKY, NULL); ((this_fn)GAME_SKY_DRAW_FN)(self); LEAVE(); }

/* ---- the objects' class tables ----
 * What a class is, is told by the function in its draw slot (each read in the decompiler;
 * names are ours). A class not listed counts as a standing or a moving object by the list
 * it was first met in, and is logged. */
static const struct { DWORD draw_fn; uint32_t kind; const char *name; } g_known[] = {
    { GAME_DRAW_TRAFFIC_CAR_FN, VKR_KIND_VEHICLE, "traffic car" },
    { GAME_DRAW_PLAYER_CAR_FN, VKR_KIND_VEHICLE, "player's car" },
    { GAME_DRAW_PEDESTRIAN_FN, VKR_KIND_PEDESTRIAN, "pedestrian" },
    { GAME_DRAW_PROP_FN, VKR_KIND_PROP, "prop" },
    { GAME_DRAW_TRAFFIC_LIGHT_FN, VKR_KIND_PROP, "traffic light" },
    { GAME_DRAW_FIXED_FN, VKR_KIND_STATIC, "fixed object" },
    { GAME_DRAW_GIZMO_FN, VKR_KIND_MOVING, "ferry" },
    { GAME_DRAW_GIZMO_CAR_FN, VKR_KIND_MOVING, "moving scenery" },
    { GAME_DRAW_RAIL_VEHICLE_A_FN, VKR_KIND_VEHICLE, "rail vehicle (cable car or subway)" },
    { GAME_DRAW_RAIL_VEHICLE_B_FN, VKR_KIND_VEHICLE, "rail vehicle (cable car or subway)" },
    { GAME_DRAW_GIZMO_OTHER_FN, VKR_KIND_MOVING, "bridge" },
};

typedef void (__thiscall *draw_fn)(void *self, int detail);
static int g_detailed_car; /* inside the draw of a car of the player's class (detailed model with usable normals), not a traffic car */
int scene_detailed_car(void) { return g_detailed_car; }
#define NCLASSES 64 /* power of two */
static struct { void **vt; void *draw, *shadow, *glow; uint32_t kind; } g_classes[NCLASSES];
static int g_nclasses;

static int class_slot(void **vt)
{
    unsigned i = (unsigned)(((ULONG_PTR)vt >> 2) * 2654435761u) & (NCLASSES - 1);
    while (g_classes[i].vt && g_classes[i].vt != vt) i = (i + 1) & (NCLASSES - 1);
    return (int)i;
}

static void __thiscall my_draw(void **self, int detail)
{
    int c = class_slot((void **)*self);
    int detailed = g_classes[c].draw == (void *)GAME_DRAW_PLAYER_CAR_FN, prev_detailed = g_detailed_car;
    ENTER(g_classes[c].kind, self);
    if (detailed) warp_player_car(self);
    g_detailed_car = detailed;
    ((draw_fn)g_classes[c].draw)(self, detail);
    g_detailed_car = prev_detailed;
    LEAVE();
}

static void __thiscall my_shadow(void **self)
{
    int c = class_slot((void **)*self);
    ENTER(VKR_KIND_SHADOW, self);
    ((this_fn)g_classes[c].shadow)(self);
    LEAVE();
}

static void __thiscall my_glow(void **self)
{
    int c = class_slot((void **)*self);
    ENTER(VKR_KIND_GLOW, self);
    ((this_fn)g_classes[c].glow)(self);
    LEAVE();
}

static void meet_class(void **vt, int standing)
{
    int c = class_slot(vt), k;
    void *fn;
    if (g_classes[c].vt || g_nclasses >= NCLASSES / 2) return;
    fn = vt[GAME_INSTANCE_VT_DRAW / 4];
    if ((DWORD)(ULONG_PTR)fn < GAME_TEXT_START || (DWORD)(ULONG_PTR)fn >= GAME_TEXT_END) return; /* not a class table of the game */
    g_classes[c].kind = standing ? VKR_KIND_STATIC : VKR_KIND_MOVING;
    for (k = 0; k < (int)(sizeof(g_known) / sizeof(g_known[0])); k++)
        if ((DWORD)(ULONG_PTR)fn == g_known[k].draw_fn) break;
    if (k < (int)(sizeof(g_known) / sizeof(g_known[0]))) g_classes[c].kind = g_known[k].kind;
    log_printf("scene: object class %p (%s; first met among the %s objects): draw %p, shadow %p, glow %p", (void *)vt,
               k < (int)(sizeof(g_known) / sizeof(g_known[0])) ? g_known[k].name : standing ? "not in the table: counts as a standing object" : "NOT IN THE TABLE: counts as a moving object of no known class",
               standing ? "standing" : "moving",
               fn, vt[GAME_INSTANCE_VT_SHADOW / 4], vt[GAME_INSTANCE_VT_GLOW / 4]);
    /* the entry must be complete before the first slot is replaced */
    g_classes[c].draw = fn;
    g_classes[c].shadow = vt[GAME_INSTANCE_VT_SHADOW / 4];
    g_classes[c].glow = vt[GAME_INSTANCE_VT_GLOW / 4];
    g_classes[c].vt = vt;
    g_nclasses++;
    patch_vtable(vt, GAME_INSTANCE_VT_DRAW / 4, my_draw);
    patch_vtable(vt, GAME_INSTANCE_VT_SHADOW / 4, my_shadow);
    patch_vtable(vt, GAME_INSTANCE_VT_GLOW / 4, my_glow);
}

/* The weather's particles (rain), drawn at the end of DrawRooms through the second
 * virtual function of the object the game keeps at GAME_WEATHER_PARTICLES_PTR. */
static void **g_weather_vt;
static void *g_weather_cull;

static void __thiscall my_weather_cull(void **self)
{
    ENTER(VKR_KIND_EFFECT, NULL);
    ((this_fn)g_weather_cull)(self);
    LEAVE();
}

/* The level's draw function, thiscall(view, mask, list of (room number, distance), count). */
typedef void (__thiscall *draw_rooms_fn)(BYTE *level, void *view, DWORD mask, int *rooms, int count);
static draw_rooms_fn real_draw_rooms;

static void __thiscall my_draw_rooms(BYTE *level, void *view, DWORD mask, int *rooms, int count)
{
    BYTE **room_table = *(BYTE ***)(level + GAME_LEVEL_ROOMS);
    int i;
    for (i = 0; i < count && room_table; i++) {
        BYTE *room = room_table[rooms[i * 2]];
        void **obj, **first_standing;
        int guard = 0, standing = 0;
        if (!room) continue;
        /* one list per room: the moving objects, then (from the second pointer on) the standing ones */
        first_standing = *(void ***)(room + GAME_ROOM_STANDING_OBJECTS);
        for (obj = *(void ***)(room + GAME_ROOM_OBJECTS); obj && guard < 20000; obj = (void **)obj[GAME_INSTANCE_NEXT / 4], guard++) {
            if (obj == first_standing) standing = 1;
            meet_class((void **)*obj, standing);
        }
    }
    {
        void ***weather = *(void ****)GAME_WEATHER_PARTICLES_PTR;
        if (weather && !g_weather_vt) {
            void *fn = (*weather)[1];
            if ((DWORD)(ULONG_PTR)fn >= GAME_TEXT_START && (DWORD)(ULONG_PTR)fn < GAME_TEXT_END) {
                g_weather_cull = fn;
                g_weather_vt = *weather;
                patch_vtable(g_weather_vt, 1, my_weather_cull);
                log_printf("scene: weather particles: class %p, draw function %p", (void *)g_weather_vt, fn);
            }
        }
    }
    real_draw_rooms(level, view, mask, rooms, count);
}

static int wrap_call(DWORD site, const BYTE *expect, void *wrapper)
{
    BYTE code[5];
    LONG rel = (LONG)((BYTE *)wrapper - ((BYTE *)(ULONG_PTR)site + 5));
    if (memcmp((void *)(ULONG_PTR)site, expect, 5) != 0) { log_printf("scene: unexpected code at %p", (void *)(ULONG_PTR)site); return 0; }
    code[0] = 0xE8;
    memcpy(code + 1, &rel, 4);
    return patch_bytes((void *)(ULONG_PTR)site, code, 5) != 0;
}

static int all_as_expected(const DWORD *sites, const BYTE (*expects)[5], int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (memcmp((void *)(ULONG_PTR)sites[i], expects[i], 5) != 0) { log_printf("scene: unexpected code at %p, nothing patched", (void *)(ULONG_PTR)sites[i]); return 0; }
    return 1;
}

static void init(void)
{
    g_survey = cfg_int("scene", "Survey", 1);
    /* push ebp; mov ebp, esp; sub esp, 0x748 */
    static const BYTE prologue_expect[GAME_LEVEL_DRAW_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x48, 0x07, 0x00, 0x00 }; /* GAME_LEVEL_DRAW_FN */

    static const BYTE terrain_expect[5] = { 0xE8, 0x59, 0x29, 0x00, 0x00 }; /* GAME_LEVEL_DRAW_TERRAIN_CALL: call 0x448330 */

    static const BYTE flush_expect[5] = { 0xE8, 0x96, 0x01, 0x06, 0x00 }; /* GAME_LEVEL_DRAW_TERRAIN_FLUSH_CALL: call 0x4A5B80 */

    static const BYTE effects1_expect[5] = { 0xE8, 0xBC, 0xF8, 0x01, 0x00 }; /* GAME_LEVEL_DRAW_EFFECTS1_CALL: call 0x465630 */

    static const BYTE late_expect[5] = { 0xE8, 0xB5, 0xCA, 0xFF, 0xFF }; /* GAME_LEVEL_DRAW_LATE_OBJECTS_CALL: call 0x442B50 */

    static const BYTE effects2_expect[5] = { 0xE8, 0x14, 0xF4, 0x01, 0x00 }; /* GAME_LEVEL_DRAW_EFFECTS2_CALL: call 0x465630 */

    static const BYTE sky_expect[5] = { 0xE8, 0xEA, 0xFA, 0x01, 0x00 }; /* GAME_SKY_DRAW_CALL: call 0x464FB0 */

    static const DWORD sites[6] = { GAME_LEVEL_DRAW_TERRAIN_CALL, GAME_LEVEL_DRAW_TERRAIN_FLUSH_CALL, GAME_LEVEL_DRAW_EFFECTS1_CALL,
                                    GAME_LEVEL_DRAW_LATE_OBJECTS_CALL, GAME_LEVEL_DRAW_EFFECTS2_CALL, GAME_SKY_DRAW_CALL };
    BYTE expects[6][5];
    memcpy(expects[0], terrain_expect, 5); memcpy(expects[1], flush_expect, 5); memcpy(expects[2], effects1_expect, 5);
    memcpy(expects[3], late_expect, 5); memcpy(expects[4], effects2_expect, 5); memcpy(expects[5], sky_expect, 5);
    /* all or nothing: check every site before the first change */
    if (memcmp((void *)GAME_LEVEL_DRAW_FN, prologue_expect, sizeof(prologue_expect)) != 0) {
        log_printf("scene: unexpected code at %p, nothing patched", (void *)GAME_LEVEL_DRAW_FN);
        return;
    }
    if (!all_as_expected(sites, (const BYTE (*)[5])expects, 6)) return;
    *(void **)&real_draw_rooms = hook_function((void *)GAME_LEVEL_DRAW_FN, my_draw_rooms, GAME_LEVEL_DRAW_PROLOGUE);
    if (!real_draw_rooms) { log_printf("scene: could not hook the level's draw function"); return; }
    g_installed = wrap_call(sites[0], expects[0], w_terrain) & wrap_call(sites[1], expects[1], w_terrain_flush) &
                  wrap_call(sites[2], expects[2], w_effects) & wrap_call(sites[3], expects[3], w_late_objects) &
                  wrap_call(sites[4], expects[4], w_effects) & wrap_call(sites[5], expects[5], w_sky);
    log_printf("scene: %s", g_installed ? "the game's drawing is followed: sky, ground and buildings, objects, shadows, glows, effects"
                                        : "some call sites could not be patched");
}

const mm2_module mod_scene = { "scene", 0, init, NULL };
