/* scene: tells our renderer (module vkr) what each draw belongs to. Off by default and
 * experimental, like vkr.
 *
 * Direct3D only sees triangles. Shadows, reflections and better lighting need to know
 * whether a triangle is road, a car, the sky or one of the game's own fake shadows. The
 * game knows: it draws a frame of the city in one function (0x445820,
 * cityLevel::draw_frame in our map), in this order, for the list of rooms in view:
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
#include "../core/vtable.h" /* VHOOK_INSTALLED */
#include "../vkr/vkr.h"
#include "carlamps.h"
#include <string.h>
#include <math.h>

static uint32_t g_kind;   /* a VKR_KIND_ value; 0 outside everything we wrap */
static void *g_object;
static int g_installed;

/* The game's name for a texture, from one of its Direct3D surfaces (the one drawn with, or
 * the one it was loaded from); NULL when the game's list has neither. The list is read
 * once per `stamp` (the caller's frame number) into a table. Everything is read through
 * mem_read: the list's objects come and go, and the pointer to the same texture at lower
 * detail (+0x2C) is not a pointer in every object (seen: -1, 0x0900020A). The name is
 * returned as a copy that the next call overwrites. */
static LONG g_walks, g_walk_nodes, g_walk_refused;
void scene_walk_info(long *walks, long *nodes, long *refused) { *walks = g_walks; *nodes = g_walk_nodes; *refused = g_walk_refused; }
const char *scene_texture_name(const void *surface, const void *source, unsigned long stamp)
{
    static struct { DWORD surface, name; } table[8192];
    static int count;
    static unsigned long read_at = ~0ul;
    static char copy[64];
    static DWORD lowest = 0xFFFFFFFFu, highest; /* where the list's own objects were found so far: a lower-detail pointer far from there is none */
    int i;
    if (!g_installed) return NULL;
    if (read_at != stamp) {
        DWORD t = 0, lo = lowest > 0x100000 ? lowest - 0x100000 : 0, hi = highest < 0xFFE00000u ? highest + 0x100000 : 0xFFFFFFFFu;
        int n = 0;
        read_at = stamp; count = 0;
        g_walks++;
        if (!mem_read(&t, (const void *)GAME_TEXTURE_LIST, 4)) return NULL;
        for (; t && n < 20000; n++) {
            BYTE node[0x30];
            DWORD next;
            int k;
            if (!mem_read(node, (const void *)(ULONG_PTR)t, sizeof(node))) { g_walk_refused++; break; }
            next = *(DWORD *)(node + GAME_TEXTURE_NEXT);
            if (t < lowest) lowest = t;
            if (t > highest) highest = t;
            for (k = 0; k < 8 && count < 8192; k++) {
                DWORD s = *(DWORD *)(node + GAME_TEXTURE_SURFACE), name = *(DWORD *)(node + GAME_TEXTURE_NAME), lod = *(DWORD *)(node + GAME_TEXTURE_NEXT_LOD);
                g_walk_nodes++;
                if (s && name) { table[count].surface = s; table[count].name = name; count++; }
                if (!lod || (lod & 3) || lod < lo || lod > hi) break;
                if (!mem_read(node, (const void *)(ULONG_PTR)lod, sizeof(node))) { g_walk_refused++; break; }
            }
            t = next;
        }
    }
    for (i = 0; i < count; i++) {
        int got = 0;
        if (table[i].surface != (DWORD)(ULONG_PTR)surface && table[i].surface != (DWORD)(ULONG_PTR)source) continue;
        /* the name, eight bytes at a time up to its end (it may stand at the very end of readable memory) */
        while (got < 56 && mem_read(copy + got, (const void *)(ULONG_PTR)(table[i].name + got), 8)) {
            int j;
            for (j = 0; j < 8 && copy[got + j]; j++) if ((unsigned char)copy[got + j] < 0x20 || (unsigned char)copy[got + j] > 0x7E) return NULL; /* not a name */
            got += j;
            if (j < 8) { copy[got] = 0; return got ? copy : NULL; }
        }
        return NULL;
    }
    return NULL;
}

/* The weather of the running session: 0 clear, 1 cloudy, 2 foggy, 3 raining; -1 when not known. */
int scene_weather(void)
{
    DWORD state = 0;
    int w = -1;
    if (!g_installed || !mem_read(&state, (const void *)GAME_STATE_PTR, 4) || !state) return -1;
    if (!mem_read(&w, (const void *)(ULONG_PTR)(state + GAME_STATE_WEATHER), 4)) return -1;
    return w >= 0 && w <= 3 ? w : -1;
}


void scene_current(unsigned int *kind, unsigned int *object)
{
    *kind = g_kind;
    *object = (unsigned int)(ULONG_PTR)g_object;
}

/* The city's block (room) being drawn and the version the game draws it in (0 coarsest .. 3
 * finest: 0x445820 by distance), 0 0 outside the blocks (research 94: module vkr keeps
 * one version of a block for the shadow map). */
static DWORD g_block, g_detail;
void scene_block(unsigned int *block, unsigned int *detail) { *block = (unsigned int)g_block; *detail = (unsigned int)g_detail; }

#define ENTER(k, obj) uint32_t prev_kind = g_kind; void *prev_object = g_object; g_kind = (k); g_object = (obj)
#define LEAVE() g_kind = prev_kind; g_object = prev_object

/* ---- the direct calls ---- */
typedef void (__thiscall *terrain_fn)(void *self, DWORD a, DWORD b);
typedef void (__cdecl *plain_fn)(void);
typedef void (__cdecl *quad_draw_fn)(char);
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
static void quads_of_block(void);
static void __thiscall w_terrain(void *self, DWORD a, DWORD b)
{
    DWORD was_block = g_block, was_detail = g_detail;
    ENTER(VKR_KIND_WORLD, NULL); note_page(self);
    g_block = (DWORD)(ULONG_PTR)self; g_detail = a; /* (a: the version, 0..3) */
    ((terrain_fn)GAME_ROOM_TERRAIN_DRAW_FN)(self, a, b);
    quads_of_block();
    g_block = was_block; g_detail = was_detail;
    LEAVE();
}
/* The survey: blocks near the camera that the game does not draw (out of sight) are drawn
 * here once, at full detail, a few per frame, right after the game's own blocks. On screen
 * they change nothing (they are out of sight); module vkr keeps what it is handed, so their
 * buildings cast shadows into the picture from then on. */
static int g_survey = 1;
/* The renderer says whether it casts sun shadows right now: only then are blocks out of
 * sight drawn (it is the one part of this module that calls a draw routine of the game's
 * by itself; nothing else should pay for it or risk it). */
static volatile LONG g_survey_wanted;
void scene_want_survey(int wanted)
{
    if (wanted && !InterlockedExchange(&g_survey_wanted, 1) && g_survey) log_printf("scene: blocks out of sight are drawn once from now on (the renderer casts sun shadows)");
    if (!wanted) g_survey_wanted = 0;
}
/* The quads a block leaves in the game's batch are drawn at the end, all blocks' together, a
 * draw per texture: what a draw holds changes with the blocks in sight, and module vkr kept
 * every mix, coarse versions of a street among them, which cast onto the street (research 94).
 * While the renderer casts sun shadows the batch is drawn after each block instead, so its
 * quads belong to the block and its version. The game's own call when its batch is full. */
static int g_block_quads = 1, g_quads_ok;
static void quads_of_block(void)
{
    if (g_block_quads && g_quads_ok && g_survey_wanted && *(volatile DWORD *)GAME_QUAD_COUNT) ((quad_draw_fn)GAME_QUAD_DRAW_FN)(0);
}
static BYTE g_surveyed[GAME_LEVEL_MAX_ROOMS / 8];
static DWORD g_survey_level, g_survey_next;
static LONG g_survey_count;
int scene_survey_count(void) { return (int)g_survey_count; }
unsigned int scene_level_stamp(void) { return (unsigned int)g_survey_level; }
/* The rooms' places and geometry objects, copied out of the game once per loaded city
 * (through mem_read) and checked each frame against five values of the game's. */
static struct { float sphere[4]; DWORD page, ambient; } g_rooms[GAME_LEVEL_MAX_ROOMS];
static DWORD g_rooms_n, g_rooms_sig[5];
static int g_test_guard;
static int load_rooms(void)
{
    static DWORD infos[GAME_LEVEL_MAX_ROOMS], pagev[GAME_LEVEL_MAX_ROOMS];
    DWORD level = 0, pages = 0, hdr[4], sig[5], r;
    if (!mem_read(&level, (const void *)GAME_LEVEL_PTR, 4) || !mem_read(&pages, (const void *)GAME_PAGE_TABLE_PTR, 4) || !level || !pages) return 0;
    if (!mem_read(hdr, (const void *)(ULONG_PTR)level, sizeof(hdr))) return 0;
    if (hdr[GAME_LEVEL_ROOM_COUNT / 4] < 2 || hdr[GAME_LEVEL_ROOM_COUNT / 4] > GAME_LEVEL_MAX_ROOMS || !hdr[GAME_LEVEL_ROOMS / 4]) return 0;
    sig[0] = level; sig[1] = pages; sig[2] = hdr[GAME_LEVEL_ROOM_COUNT / 4];
    if (!mem_read(&sig[3], (const void *)(ULONG_PTR)(hdr[GAME_LEVEL_ROOMS / 4] + 4), 4) || !mem_read(&sig[4], (const void *)(ULONG_PTR)(pages + 4), 4)) return 0;
    if (g_rooms_n && !memcmp(sig, g_rooms_sig, sizeof(sig))) return 1;
    g_rooms_n = 0; /* another city, or the first: read the tables anew */
    if (!mem_read(infos, (const void *)(ULONG_PTR)hdr[GAME_LEVEL_ROOMS / 4], sig[2] * 4) || !mem_read(pagev, (const void *)(ULONG_PTR)pages, sig[2] * 4)) return 0;
    for (r = 0; r < sig[2]; r++) {
        BYTE rec[0x20];
        g_rooms[r].page = 0;
        if (!infos[r] || !pagev[r] || !mem_read(rec, (const void *)(ULONG_PTR)infos[r], sizeof(rec))) continue;
        memcpy(g_rooms[r].sphere, rec + GAME_ROOM_SPHERE, 16);
        memcpy(&g_rooms[r].ambient, rec + GAME_ROOM_AMBIENT, 4);
        g_rooms[r].page = pagev[r];
    }
    memcpy(g_rooms_sig, sig, sizeof(sig));
    g_rooms_n = sig[2];
    g_survey_level = pages ^ (sig[2] << 20) ^ sig[3];
    memset(g_surveyed, 0, sizeof(g_surveyed));
    g_survey_next = 1;
    log_printf("scene: the city has %lu rooms; those out of sight near the camera are drawn once (for the shadows)", (unsigned long)g_rooms_n);
    return 1;
}

static void survey(void)
{
    DWORD n, tried;
    float cam[3], fwd[2];
    int budget = 2, k;
    if (g_test_guard == 1) {
        /* test aid: memory that cannot be read by construction (address space reserved but not
         * backed, a page that forbids access, a page given back, the very top and bottom of
         * the address space), and one address that can be read */
        BYTE buf[64];
        BYTE *reserved = VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
        BYTE *forbidden = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
        BYTE *gone = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        int refused, good;
        if (gone) VirtualFree(gone, 0, MEM_RELEASE);
        refused = (reserved && !mem_read(buf, reserved + 0x20A, 0x30)) + (forbidden && !mem_read(buf, forbidden + 0x14, 0x30)) + (gone && !mem_read(buf, gone + 4, 0x30)) +
                  !mem_read(buf, (const void *)0x14, 4) + !mem_read(buf, (const void *)0xFFFFFFFC, 4);
        good = mem_read(buf, (const void *)GAME_LEVEL_PTR, 4);
        if (reserved) VirtualFree(reserved, 0, MEM_RELEASE);
        if (forbidden) VirtualFree(forbidden, 0, MEM_RELEASE);
        g_test_guard = 2;
        log_printf("scene: guarded read self-test: %d of 5 unreadable addresses refused, a readable one %s; faults caught so far %ld", refused, good ? "read" : "REFUSED", mem_read_refused());
    }
    if (!g_survey || !g_survey_wanted || !load_rooms()) return;
    n = g_rooms_n;
    telemetry_camera(cam, fwd);
    for (tried = 0; tried < n && budget > 0; tried++) {
        DWORD r = g_survey_next, page_now = 0, first = 0;
        float dx, dz, within;
        g_survey_next = r + 1 < n ? r + 1 : 1;
        if ((g_surveyed[r / 8] >> (r % 8)) & 1 || !g_rooms[r].page) continue;
        dx = g_rooms[r].sphere[0] - cam[0]; dz = g_rooms[r].sphere[2] - cam[2]; within = 300.0f + g_rooms[r].sphere[3];
        if (dx * dx + dz * dz > within * within) continue;
        g_surveyed[r / 8] |= (BYTE)(1 << (r % 8));
        for (k = 0; k < g_npages_now; k++) if (g_pages_now[k] == (void *)(ULONG_PTR)g_rooms[r].page) break;
        if (k < g_npages_now) continue; /* the game drew it itself in this frame */
        /* still the game's object for this room, and still there? */
        if (!mem_read(&page_now, (const void *)(ULONG_PTR)(g_rooms_sig[1] + r * 4), 4) || page_now != g_rooms[r].page || !mem_read(&first, (const void *)(ULONG_PTR)page_now, 4)) continue;
        {
            DWORD was_ambient = *(DWORD *)GAME_ROOM_AMBIENT_NOW; BYTE was_detail = *(BYTE *)GAME_ROOM_DETAIL_NOW;
            g_block = page_now; g_detail = 3; /* (the finest version, as the game draws a block near by) */
            *(DWORD *)GAME_ROOM_AMBIENT_NOW = g_rooms[r].ambient; *(BYTE *)GAME_ROOM_DETAIL_NOW = 0; /* as the game's loop sets them: 3 - detail */
            ((terrain_fn)GAME_ROOM_TERRAIN_DRAW_FN)((void *)(ULONG_PTR)page_now, 3, g_rooms[r].ambient);
            quads_of_block();
            g_block = g_detail = 0;
            *(DWORD *)GAME_ROOM_AMBIENT_NOW = was_ambient; *(BYTE *)GAME_ROOM_DETAIL_NOW = was_detail;
        }
        g_survey_count++;
        budget--;
    }
}
static void __cdecl w_terrain_flush(void) { ENTER(VKR_KIND_WORLD, NULL); survey(); ((plain_fn)GAME_QUAD_FLUSH_FN)(); LEAVE(); }
static void __thiscall w_effects(void *self, DWORD which) { ENTER(VKR_KIND_EFFECT, NULL); ((effects_fn)GAME_EFFECTS_DRAW_FN)(self, which); LEAVE(); }
static void bridges_while_paused(void);
static void __thiscall w_late_objects(void *self) { ENTER(VKR_KIND_PROP, NULL); ((this_fn)GAME_LATE_OBJECTS_DRAW_FN)(self); LEAVE(); bridges_while_paused(); }
/* The lifting bridges (research 104): drawn by the game after the city's frame with fog off and
 * not at all while it is paused. Their draws count as standing objects and are marked, so that
 * module vkr's modern look gives them the fog the game leaves off. While the game is paused we
 * draw them ourselves at the end of the city's objects: the objects the game drew in its last
 * running frame (the list starts anew with each running frame's sky; nothing is freed while
 * paused), each checked by its class table first. [scene] Bridges=0: as the game does. */
static int g_bridges = 1, g_in_bridges;
static void *g_bridges_real, *g_bridges_obj[4];
static uint32_t g_bridges_paused; /* frames drawn by us while paused */
int scene_in_bridges(void) { return g_in_bridges; }
unsigned int scene_bridges_paused(void) { return g_bridges_paused; }
static void draw_bridges(void *self)
{
    ENTER(VKR_KIND_STATIC, NULL); g_in_bridges = 1;
    ((this_fn)g_bridges_real)(self);
    g_in_bridges = 0; LEAVE();
}
static void *g_ships_real;
static void __thiscall my_ships(void *self) /* the ships: marked for fog only (the game draws them while paused) */
{
    ENTER(VKR_KIND_MOVING, NULL); g_in_bridges = 1;
    ((this_fn)g_ships_real)(self);
    g_in_bridges = 0; LEAVE();
}
static void __thiscall my_bridges(void *self)
{
    int k;
    for (k = 0; k < 4 && g_bridges_obj[k] && g_bridges_obj[k] != self; k++) ;
    if (k < 4) g_bridges_obj[k] = self;
    draw_bridges(self);
}
static void bridges_new_frame(void) /* the sky of a running frame: the list starts anew */
{
    if (!*(volatile BYTE *)GAME_ROOT_PAUSED) memset(g_bridges_obj, 0, sizeof(g_bridges_obj));
}
static void bridges_while_paused(void)
{
    int k, drawn = 0;
    if (!g_bridges_real || !*(volatile BYTE *)GAME_ROOT_PAUSED) return;
    for (k = 0; k < 4 && g_bridges_obj[k]; k++) {
        DWORD vt = 0;
        if (!mem_read(&vt, g_bridges_obj[k], 4) || vt != GAME_BRIDGES_VT) continue; /* not as drawn: left out */
        draw_bridges(g_bridges_obj[k]); drawn = 1;
    }
    g_bridges_paused += (uint32_t)drawn;
}

static void __thiscall w_sky(void *self) { g_npages_last = g_npages_now; g_npages_now = 0; bridges_new_frame(); ENTER(VKR_KIND_SKY, NULL); ((this_fn)GAME_SKY_DRAW_FN)(self); LEAVE(); }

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

/* The cars of the player's class met so far (their models). Where each is now is read from
 * the game (through mem_read) also while it is not drawn: the player's own car is not,
 * seen from its bumper, and its headlights still light the road (module vkr). */
#define MAX_KNOWN_CARS 8
static void *g_car_models[MAX_KNOWN_CARS];
void scene_forget_cars(void) { memset(g_car_models, 0, sizeof(g_car_models)); }
int scene_car_states(scene_car *out, int max)
{
    int i, n = 0;
    for (i = 0; i < MAX_KNOWN_CARS && n < max; i++) {
        BYTE *car = NULL, *owner = NULL, *bar = NULL, *lamps = NULL, on[2] = { 0, 0 };
        float p[12];
        int k, ok = 1;
        if (!g_car_models[i]) continue;
        if (!mem_read(&car, (BYTE *)g_car_models[i] + GAME_CARMODEL_CAR, 4) || !car || !mem_read(p, car + GAME_CAR_PLACEMENT, sizeof(p))) {
            log_printf("scene: a remembered car (model %p) can no longer be read: forgotten", g_car_models[i]);
            g_car_models[i] = NULL; continue;
        }
        for (k = 0; k < 3; k++) { /* a placement: three axes of length one, a position within the world */
            float l = p[k * 3] * p[k * 3] + p[k * 3 + 1] * p[k * 3 + 1] + p[k * 3 + 2] * p[k * 3 + 2];
            if (!(l > 0.96f && l < 1.04f) || !(fabsf(p[9 + k]) < 20000.0f)) ok = 0;
        }
        if (!ok) { /* no longer a car: forgotten */
            log_printf("scene: a remembered car (model %p) no longer has a placement (%.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f at %.1f %.1f %.1f): forgotten", g_car_models[i],
                       (double)p[0], (double)p[1], (double)p[2], (double)p[3], (double)p[4], (double)p[5], (double)p[6], (double)p[7], (double)p[8], (double)p[9], (double)p[10], (double)p[11]);
            g_car_models[i] = NULL; continue;
        }
        memcpy(out[n].placement, p, sizeof(p));
        out[n].object = (unsigned int)(ULONG_PTR)g_car_models[i];
        /* the siren: its light bar switched on (as scene_bar_lamps reads it); the headlamps' exponents */
        out[n].siren = mem_read(&owner, (BYTE *)g_car_models[i] + GAME_CARMODEL_OWNER, 4) && owner && mem_read(&bar, owner + GAME_CAR_LIGHTBAR, 4) && bar &&
                       mem_read(on, bar + GAME_LIGHTBAR_HAS, 2) && on[GAME_LIGHTBAR_HAS] && on[GAME_LIGHTBAR_ON];
        out[n].head_exponent[0] = out[n].head_exponent[1] = 0.0f;
        if (mem_read(&lamps, (BYTE *)g_car_models[i] + GAME_CARMODEL_HEADLAMPS, 4) && lamps)
            for (k = 0; k < 2; k++) {
                float ex = 0.0f;
                if (mem_read(&ex, lamps + GAME_LAMP_SIZE * k + GAME_LAMP_EXPONENT, 4) && ex >= 0.0f && ex < 64.0f) out[n].head_exponent[k] = ex;
            }
        n++;
    }
    return n;
}

int scene_bar_lamps(scene_bar_lamp *out, int max)
{
    int i, n = 0;
    for (i = 0; i < MAX_KNOWN_CARS && n < max; i++) {
        BYTE *owner = NULL, *bar = NULL, *lamps = NULL, *sim = NULL, on[2] = { 0, 0 };
        float p[12];
        int count = 0, k;
        if (!g_car_models[i]) continue;
        /* every step through a pointer of the game's is a guarded read: a car can be gone */
        if (!mem_read(&owner, (BYTE *)g_car_models[i] + GAME_CARMODEL_OWNER, 4) || !owner) continue;
        if (!mem_read(&bar, owner + GAME_CAR_LIGHTBAR, 4) || !bar) continue;
        if (!mem_read(on, bar + GAME_LIGHTBAR_HAS, 2) || !on[GAME_LIGHTBAR_HAS] || !on[GAME_LIGHTBAR_ON]) continue;
        if (!mem_read(&count, bar + GAME_LIGHTBAR_COUNT, 4) || count < 1 || count > GAME_LIGHTBAR_MAX) continue;
        if (!mem_read(&lamps, bar + GAME_LIGHTBAR_LAMPS, 4) || !lamps) continue;
        if (!mem_read(&sim, (BYTE *)g_car_models[i] + GAME_CARMODEL_CAR, 4) || !sim || !mem_read(p, sim + GAME_CAR_PLACEMENT, sizeof(p))) continue;
        for (k = 0; k < count && n < max; k++) {
            float at[3], dir[3], rgb[3], ex = 0.0f, len;
            scene_bar_lamp *o = &out[n];
            if (!mem_read(at, bar + GAME_LIGHTBAR_PLACES + 12 * k, 12) || !mem_read(dir, lamps + GAME_LAMP_SIZE * k + GAME_LAMP_DIRECTION, 12) ||
                !mem_read(rgb, lamps + GAME_LAMP_SIZE * k + GAME_LAMP_COLOUR, 12) || !mem_read(&ex, lamps + GAME_LAMP_SIZE * k + GAME_LAMP_EXPONENT, 4)) break;
            len = dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2];
            /* what a lamp looks like: a place within the car, a direction of length one, a colour, a small exponent */
            if (!(fabsf(at[0]) < 20.0f && fabsf(at[1]) < 20.0f && fabsf(at[2]) < 20.0f) || !(len > 0.9f && len < 1.1f) || !(ex >= 0.0f && ex < 64.0f) ||
                !(rgb[0] >= 0.0f && rgb[0] <= 4.0f && rgb[1] >= 0.0f && rgb[1] <= 4.0f && rgb[2] >= 0.0f && rgb[2] <= 4.0f) || !(fabsf(p[9]) < 20000.0f && fabsf(p[10]) < 20000.0f && fabsf(p[11]) < 20000.0f)) continue;
            o->pos[0] = at[0] * p[0] + at[1] * p[3] + at[2] * p[6] + p[9];
            o->pos[1] = at[0] * p[1] + at[1] * p[4] + at[2] * p[7] + p[10];
            o->pos[2] = at[0] * p[2] + at[1] * p[5] + at[2] * p[8] + p[11];
            memcpy(o->dir, dir, 12); memcpy(o->rgb, rgb, 12); o->exponent = ex;
            o->object = (unsigned int)(ULONG_PTR)g_car_models[i];
            n++;
        }
    }
    return n;
}

/* The traffic cars (the AI map's array), drawn or not: where each is (research 78). The
 * array holds every car the game may use; those not on the map now are in a list of free
 * cars and keep the place and the placement they had when they were taken off (seen in a
 * drive: up to 119 such at once), so the list is walked first and its cars left out.
 * The cars drawn since the last look are marked, so that module vkr takes their lights
 * from their glows as before. */
#define MAX_TRAFFIC 1024
static unsigned long g_traffic_look = 1; /* this look's number */
static unsigned long g_traffic_drawn_at[MAX_TRAFFIC], g_traffic_free_at[MAX_TRAFFIC];
static ULONG_PTR g_traffic_base; static int g_traffic_count; /* as of the last look */
static long st_traffic_refused;
long scene_traffic_refused(void) { return st_traffic_refused; }
int scene_traffic_cars(scene_traffic_car *out, int max)
{
    BYTE *cars = NULL, *f = NULL;
    short count = 0;
    int i, n = 0, k, walked = 0;
    unsigned long look = g_traffic_look++;
    if (!mem_read(&cars, (const void *)(GAME_AIMAP_ADDR + GAME_AIMAP_VEHICLES), 4) || !cars ||
        !mem_read(&count, (const void *)(GAME_AIMAP_ADDR + GAME_AIMAP_VEHICLE_COUNT), 2) || count <= 0 || count > MAX_TRAFFIC) { g_traffic_base = 0; return 0; }
    g_traffic_base = (ULONG_PTR)cars; g_traffic_count = count;
    /* the free cars: a list through car +0x90; every step must land on a car of the array */
    if (!mem_read(&f, (const void *)(GAME_AIMAP_ADDR + GAME_AIMAP_FREE), 4)) { st_traffic_refused++; return 0; }
    while (f) {
        int at = traffic_slot((uintptr_t)cars, (uintptr_t)f, count, GAME_AICAR_SIZE);
        if (at < 0 || ++walked > count || !mem_read(&f, f + GAME_AICAR_FREE_NEXT, 4)) { st_traffic_refused++; return 0; } /* not a list of these cars as known: nothing this time */
        g_traffic_free_at[at] = look;
    }
    { short nfree = -1; if (!mem_read(&nfree, (const void *)(GAME_AIMAP_ADDR + GAME_AIMAP_FREE_COUNT), 2) || nfree != walked) { st_traffic_refused++; return 0; } } /* the list and its count agree */
    for (i = 0; i < count && n < max; i++) {
        BYTE *car = cars + (size_t)i * GAME_AICAR_SIZE, *mtx = NULL;
        float p[12];
        short kind = 0;
        if (g_traffic_free_at[i] == look) continue;
        if (!mem_read(&kind, car + GAME_AICAR_PLACE_KIND, 2) || (kind != GAME_PLACE_ROAD && kind != GAME_PLACE_INTERSECTION)) continue;
        if (!mem_read(&mtx, car + GAME_AICAR_MATRIX, 4) || !mtx || !mem_read(p, mtx, sizeof(p))) continue;
        for (k = 0; k < 3; k++) { /* a placement: three axes of length one, a position within the world */
            float l = p[k * 3] * p[k * 3] + p[k * 3 + 1] * p[k * 3 + 1] + p[k * 3 + 2] * p[k * 3 + 2];
            if (!(l > 0.96f && l < 1.04f) || !(fabsf(p[9 + k]) < 20000.0f)) break;
        }
        if (k < 3) continue;
        memcpy(out[n].placement, p, sizeof(p));
        out[n].drawn = g_traffic_drawn_at[i] == look; /* marked while this look's frame was drawn */
        n++;
    }
    return n;
}

static void __thiscall my_draw(void **self, int detail)
{
    int c = class_slot((void **)*self);
    int detailed = g_classes[c].draw == (void *)GAME_DRAW_PLAYER_CAR_FN, prev_detailed = g_detailed_car;
    if (g_classes[c].draw == (void *)GAME_DRAW_TRAFFIC_CAR_FN && g_traffic_base) { /* a traffic car: marked as drawn for the next look */
        void *car = NULL;
        int at = mem_read(&car, (BYTE *)self + GAME_TRAFFIC_INSTANCE_CAR, 4) ? traffic_slot(g_traffic_base, (uintptr_t)car, g_traffic_count, GAME_AICAR_SIZE) : -1;
        if (at >= 0) g_traffic_drawn_at[at] = g_traffic_look;
    }
    ENTER(g_classes[c].kind, self);
    if (detailed) {
        int k, free_at = -1;
        for (k = 0; k < MAX_KNOWN_CARS && g_car_models[k] != (void *)self; k++) if (!g_car_models[k] && free_at < 0) free_at = k;
        if (k == MAX_KNOWN_CARS && free_at >= 0) { g_car_models[free_at] = self; log_printf("scene: a car of the player's class is remembered (model %p)", (void *)self); }
        warp_player_car(self);
    }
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
    hook_vtable(vt, GAME_INSTANCE_VT_DRAW / 4, my_draw, NULL);
    hook_vtable(vt, GAME_INSTANCE_VT_SHADOW / 4, my_shadow, NULL);
    hook_vtable(vt, GAME_INSTANCE_VT_GLOW / 4, my_glow, NULL);
}

/* The weather's particles (rain), drawn at the end of cityLevel::draw_frame through the second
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
    /* The rooms' object lists are the game's; every step through them is read with mem_read. */
    DWORD room_table = 0;
    int i;
    if (!mem_read(&room_table, level + GAME_LEVEL_ROOMS, 4)) room_table = 0;
    for (i = 0; i < count && room_table; i++) {
        DWORD room = 0, obj = 0, first_standing = 0;
        int guard = 0, standing = 0;
        if (rooms[i * 2] < 0 || rooms[i * 2] >= GAME_LEVEL_MAX_ROOMS || !mem_read(&room, (const void *)(ULONG_PTR)(room_table + (DWORD)rooms[i * 2] * 4), 4) || !room) continue;
        /* one list per room: the moving objects, then (from the second pointer on) the standing ones */
        if (!mem_read(&first_standing, (const void *)(ULONG_PTR)(room + GAME_ROOM_STANDING_OBJECTS), 4) || !mem_read(&obj, (const void *)(ULONG_PTR)(room + GAME_ROOM_OBJECTS), 4)) continue;
        for (; obj && guard < 20000; guard++) {
            DWORD vt = 0, next = 0;
            if (!mem_read(&vt, (const void *)(ULONG_PTR)obj, 4) || !mem_read(&next, (const void *)(ULONG_PTR)(obj + GAME_INSTANCE_NEXT), 4)) break;
            if (obj == first_standing) standing = 1;
            if (vt >= GAME_TEXT_END && vt < 0x00700000) meet_class((void **)(ULONG_PTR)vt, standing); /* a class table lies in the exe's data, behind its code */
            obj = next;
        }
    }
    {
        DWORD wobj = 0, wvt = 0, wfn = 0;
        if (!g_weather_vt && mem_read(&wobj, (const void *)GAME_WEATHER_PARTICLES_PTR, 4) && wobj && mem_read(&wvt, (const void *)(ULONG_PTR)wobj, 4) &&
            wvt >= GAME_TEXT_END && wvt < 0x00700000 && mem_read(&wfn, (const void *)(ULONG_PTR)(wvt + 4), 4)) {
            void *fn = (void *)(ULONG_PTR)wfn;
            void **weather_vt = (void **)(ULONG_PTR)wvt;
            if ((DWORD)(ULONG_PTR)fn >= GAME_TEXT_START && (DWORD)(ULONG_PTR)fn < GAME_TEXT_END) {
                g_weather_cull = fn;
                g_weather_vt = weather_vt;
                hook_vtable(g_weather_vt, 1, my_weather_cull, NULL);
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
    g_block_quads = cfg_int("scene", "BlockQuads", 1); /* research 94; 0: the batch drawn once at the end, as the game does */
    {
        static const BYTE quad_expect[11] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0xA1, 0x8C, 0x2B, 0x68, 0x00 }; /* GAME_QUAD_DRAW_FN: push ebp; mov ebp, esp; sub esp, 8; mov eax, [GAME_QUAD_COUNT + 0x20] */
        g_quads_ok = memcmp((void *)GAME_QUAD_DRAW_FN, quad_expect, sizeof(quad_expect)) == 0;
        if (!g_quads_ok) log_printf("scene: unexpected code at %p: the batch of quads is drawn as the game does", (void *)GAME_QUAD_DRAW_FN);
    }
    g_test_guard = cfg_int("scene", "TestGuard", 0); /* test aid: try the guarded read on unreadable addresses, once */
    g_bridges = cfg_int("scene", "Bridges", 1); /* research 104 */
    if (g_bridges) {
        void **vt = (void **)GAME_BRIDGES_VT;
        if ((DWORD)(ULONG_PTR)vt[GAME_BRIDGES_VT_DRAW / 4] != GAME_BRIDGES_DRAW_FN)
            log_printf("scene: the bridges' class table does not hold %08x: left as the game has it", (unsigned)GAME_BRIDGES_DRAW_FN);
        else if (hook_vtable(vt, GAME_BRIDGES_VT_DRAW / 4, my_bridges, &g_bridges_real) == VHOOK_INSTALLED && g_bridges_real)
            log_printf("scene: the lifting bridges followed: standing objects, fogged in the modern look, drawn while paused (research 104)");
        else { g_bridges_real = NULL; log_printf("scene: the bridges' draw could not be hooked"); }
        vt = (void **)GAME_SHIPS_VT;
        if ((DWORD)(ULONG_PTR)vt[GAME_BRIDGES_VT_DRAW / 4] != GAME_SHIPS_DRAW_FN)
            log_printf("scene: the ships' class table does not hold %08x: left as the game has it", (unsigned)GAME_SHIPS_DRAW_FN);
        else if (hook_vtable(vt, GAME_BRIDGES_VT_DRAW / 4, my_ships, &g_ships_real) == VHOOK_INSTALLED && g_ships_real)
            log_printf("scene: the ships followed: fogged in the modern look (research 104)");
        else { g_ships_real = NULL; log_printf("scene: the ships' draw could not be hooked"); }
    }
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

/* The name of a game instance's model (research 100): its model number at +0xA (through
 * mem_read: the instance is the game's), the name's pointer from the game's table, the
 * string through mem_read a byte at a time (it may end just before an unreadable page). */
int scene_model_name(unsigned int object, char *name, int size)
{
    WORD model = 0;
    DWORD count = *(volatile DWORD *)GAME_MODEL_COUNT, at = 0;
    int i;
    if (size < 2) return 0;
    name[0] = 0;
    if (!object || !mem_read(&model, (const void *)(ULONG_PTR)(object + GAME_INSTANCE_MODEL), 2)) return 0;
    if (model == 0 || model > count || model > GAME_MODEL_MAX) return 0;
    at = *(volatile DWORD *)(GAME_MODEL_NAMES + 4 * (model - 1));
    if (!at) return 0;
    for (i = 0; i < size - 1; i++) {
        if (!mem_read(&name[i], (const void *)(ULONG_PTR)(at + i), 1)) { name[0] = 0; return 0; }
        if (!name[i]) break;
    }
    name[i] = 0;
    return name[0] != 0;
}

/* Whether a prop that can be knocked over still stands (research 101): bit 0 of the game
 * instance's flags, cleared by the game when it is hit (0x442010), read through mem_read. */
int scene_prop_standing(unsigned int object)
{
    WORD flags = 0;
    if (!object || !mem_read(&flags, (const void *)(ULONG_PTR)(object + GAME_INSTANCE_FLAGS), 2)) return -1;
    return (flags & GAME_INSTANCE_STANDING) != 0;
}
