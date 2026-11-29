/* mm2fix: fixes for Midtown Madness 2 (build 3393), loaded into the game process.
 *
 * The core gives modules a log, a config file, memory patch helpers and a few known game
 * addresses. Every fix or diagnostic is a module: one file in src/modules, one entry in
 * the table in core/main.c, one switch in mm2fix.ini. */
#ifndef MM2FIX_H
#define MM2FIX_H

#include <windows.h>

/* ---- log: mm2fix.log next to the game exe ---- */
void log_open(void);
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* ---- config: mm2fix.ini next to the game exe, [section] key=value ---- */
int cfg_int(const char *section, const char *key, int fallback);
const char *game_dir(void); /* with trailing backslash */
int freeze_active(void); /* module freeze: 1 while it holds the game (research 98) */
int mem_read(void *dst, const void *src, size_t n); /* a copy out of the game's memory; 0 instead of a fault when it cannot be read */
int mem_read_under_way(void);                      /* this thread is inside mem_read right now */
long mem_read_refused(void);                       /* how often that happened */

/* ---- patching the game's memory ---- */
BOOL patch_bytes(void *addr, const void *bytes, size_t len);
/* Replace an import of the game exe; returns the previous function or NULL. */
void *patch_import(const char *dll, const char *func, void *replacement);
/* Divert a game function to `replacement`. `stolen` is the length of the whole instructions
 * at its start that get overwritten (at least 5 bytes, no relative jumps or calls among
 * them). Returns a trampoline that runs the original function. */
void *hook_function(void *target, void *replacement, size_t stolen);
/* Hook one slot of a COM vtable. Returns the function to call next, or NULL when this
 * replacement is already installed in that slot (keep the pointer you got the first time). */
/* 1 = installed now, 0 = was installed already, below 0 = not installed (logged). The slot's previous content goes to
 * *original (a `real_...` function pointer; NULL: not wanted) before the slot is changed. A NULL vtable is refused. */
int hook_vtable(void **vtable, int index, void *replacement, void *original);
int game_has_focus(void); /* a window of the game's process is in front: only then are keys read from the system's state ours */
void **com_vtable(void *object); /* a COM object's vtable, read with the guard; NULL when it cannot be read */

/* Describe an address as "module+offset" for logs. */
const char *describe_addr(const void *addr, char *buf, size_t len);

/* ---- modules ---- */
typedef struct mm2_module {
    const char *name;        /* also the [section] name in mm2fix.ini */
    int enabled_by_default;
    void (*init)(void);      /* called once at load, before the game's entry point */
    void (*tick)(void);      /* optional: called from the watcher thread every 50 ms */
} mm2_module;

/* From the telemetry module: frames drawn so far and the thread that draws them. */
LONG telemetry_frames(void);
void telemetry_camera(float pos[3], float forward_xz[2]); /* of the last view set */
void d3dtrace_request_dump(const char *file_name);      /* next frame's draw stream to this file in the game folder */
/* Called at the end of every Direct3D scene with the device (an IDirectDraw7-era
 * IDirect3DDevice7 *), for drawing on top. One user at a time. Needs module telemetry. */
void telemetry_set_overlay(void (*draw)(void *d3d_device));
/* Translate a point in the game window's client area to the game's own picture
 * coordinates (they differ when the display module scales the picture). */
void display_window_to_picture(POINT *pt, int *pic_w, int *pic_h);
DWORD telemetry_render_thread(void);
/* Microseconds the display module's frame limiter has waited since the last call (0 when
 * the module is off). For the perf module. */
LONG display_take_limiter_us(void);
/* The race's size (research 106): w, h as [display] Width/Height mean them (0 = the screen's,
 * -1 = the game's own setting), from the next race on. From module vkr's F9 menu. */
void display_set_race_size(int w, int h);
/* 1 between the game's switch to a race and its switch to a menu, 0 otherwise; -1 while
 * module display is off (then nobody here knows). */
int display_in_race(void);
/* The frame limit as [display] MaxFps means it (-1 the screen's refresh rate, 0 none), at
 * once. From module vkr's F9 menu. Nothing while module display is off. */
void display_set_max_fps(int fps);
/* 1 while the next race would get another size than the race being driven (the F9 menu's
 * line was changed in it): the menu says so. */
int display_race_pending(void);
/* Where the game's picture sits in the window's client area (left, top, right, bottom; the
 * rest are bars): 0 while module display is off or before the first frame. */
int display_picture_rect(int out[4]);
/* From the scene module: what the game is drawing right now, as a VKR_KIND_ value of
 * src/vkr/vkr.h (0 = not known) and the address of the game object (0 = none). */
int scene_weather(void);
const char *scene_texture_name(const void *surface, const void *source, unsigned long stamp);
void scene_current(unsigned int *kind, unsigned int *object);
int scene_in_bridges(void);            /* inside the lifting bridges' or the ships' draw (research 104): drawn with fog left off */
unsigned int scene_bridges_paused(void); /* frames the bridges were drawn by us while the game was paused */
void scene_block(unsigned int *block, unsigned int *detail); /* the city's block being drawn and its version (research 94); 0 0 outside */
void scene_pages_info(int *last_frame, int *ever);
void scene_walk_info(long *walks, long *nodes, long *refused); /* the texture list: times walked, objects read, reads refused */
void scene_want_survey(int wanted);   /* the renderer casts sun shadows now: blocks out of sight are drawn once (not otherwise) */
int scene_survey_count(void);          /* blocks out of sight that module scene had drawn once */
unsigned int scene_level_stamp(void);  /* changes when another city is loaded */
int scene_model_name(unsigned int object, char *name, int size); /* the model of the game instance drawn as `object` (research 100): its name, 0 when not known */
int scene_prop_standing(unsigned int object); /* the game instance drawn as `object` stands where it was placed: 1, knocked over: 0, not known: -1 (research 101) */
int scene_detailed_car(void); /* the current draw belongs to a car of the player's class */
typedef struct { float placement[12]; /* three axes, then the position */ unsigned int object; /* the number its draws carry */ int siren; /* its light bar is switched on */ float head_exponent[2]; /* its headlamps' (0: not read) */ } scene_car;
int scene_car_states(scene_car *out, int max); /* the cars of the player's class drawn so far, as they are now */
void scene_forget_cars(void);
/* Module hud to module vkr: this piece of the HUD, which the game is about to copy to
 * sx,sy (w x h), shall be shown at dx,dy as dw x dh. Returns 1 if our renderer will show
 * this frame and takes care of it (the game's copy is then made as it is), 0 if the
 * caller has to enlarge it itself. */
int vkr_hud_piece(int sx, int sy, int w, int h, int dx, int dy, int dw, int dh);
/* The lamps of the light bars that are switched on, of the cars of the player's class met so
 * far (police cars are of that class), read from the game: also of cars not drawn now. */
typedef struct { float pos[3], dir[3], rgb[3], exponent; unsigned int object; /* the number its draws carry */ } scene_bar_lamp;
int scene_bar_lamps(scene_bar_lamp *out, int max);
typedef struct { float placement[12]; /* three axes, then the position */ int drawn; /* drawn since the last look */ } scene_traffic_car;
int scene_traffic_cars(scene_traffic_car *out, int max); /* the traffic cars on the map now, drawn or not (research 78) */
long scene_traffic_refused(void); /* looks at them that found the list of free cars not as known (no cars given then) */
void vkr_forget_frame(void); /* a race or the menus are being set up: the renderer's last frame is no longer the picture */
void warp_player_car(void *model); /* module warp: called while the player's car is drawn */

extern const mm2_module mod_lod, mod_crashlog, mod_gamelog, mod_d3dtrace, mod_zbuffer, mod_display, mod_telemetry, mod_hangwatch, mod_heap, mod_focus, mod_pad, mod_hud, mod_audio, mod_music, mod_perf, mod_vkr, mod_where, mod_cpuspeed, mod_traffic, mod_hitch, mod_scene, mod_warp, mod_racesetup, mod_freeze, mod_worldguard;

#endif
