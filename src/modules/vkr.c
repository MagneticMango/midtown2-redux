/* vkr: prototype of a renderer of our own behind the game's Direct3D calls. Off by default
 * and experimental; needs [display] Enabled=1 and Vulkan.
 *
 * While active, in a race:
 *   - the game's Direct3D state changes are passed on and also remembered here;
 *   - its draw calls are not passed on. Each is turned into a plain draw record
 *     (src/vkr/vkr.h): vertices in one layout, triangles, world matrix, material, state;
 *   - at the end of the scene the frame is drawn by our Vulkan renderer into a child
 *     window lying over the game's picture.
 * The game's own 2D output (HUD, pause menu, messages) still lands on its render surface.
 * That surface is filled with a key colour instead of the 3D picture; when the game
 * presents it, everything that is not the key colour is laid over our picture. Toggle with F10 or by creating "mm2fix.vkr" in the game folder: off
 * shows the game's own picture again.
 *
 * [vkr] Swallow=1 only drops the draw calls (no renderer): the measurement of what a
 * frame costs below the Direct3D interface. */
#define COBJMACROS
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "../vkr/vkr.h"
#include "vkr_menu.h"
#include "vkr_ground.h"
#include "vkr_texmaps.h"
#include "vkr_texnames.h"
#include "sirenglow.h"
#include "smalllights.h"
#include "carlamps.h"
#include "lampmodels.h"
#include "../vkr/volume.h" /* VOL_REACH_DEFAULT */
#include "hudpieces.h"
#include "ovscan.h"
#include <x86intrin.h> /* __rdtsc */
#include "../vkr/cull.h"
#include "../mapgen/mapgen.h"
#include <d3d.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int g_swallow_only, g_verify_frames;
static vkr_options g_options;
static int g_started_msaa, g_started_aniso; /* what the renderer was started with: the menu's notice compares (research 106) */
static int g_report_at, g_frame_no; /* [vkr] Report=N: at frame N log every distinct state combination with its draw count */
static struct { DWORD v[14]; int n; } g_report[64];
static int g_nreport;
static volatile LONG g_want_active; /* set by the watcher thread, read at BeginScene */
static int g_active;                /* latched for the current scene */
static int g_failed;                /* the renderer could not start: stay off */
static IDirect3DDevice7 *g_dev;     /* device whose vtable is hooked */
static IDirect3DDevice7 *g_state_dev; /* device the remembered state belongs to */
static HWND g_child;

/* ---- remembered Direct3D state ---- */
static DWORD s_rs[256], s_tss0[40], s_tss1[40];
static IDirectDrawSurface7 *s_tex0;
static D3DMATRIX s_world, s_view, s_proj, s_texmat;
static D3DMATERIAL7 s_mat;
static D3DLIGHT7 s_light[8];
static BOOL s_light_on[8];
static int s_lights_changed; /* lights or ambient changed since the frame's lights were taken */

/* ---- the frame being captured ---- */
static vkr_vertex *f_verts; static uint32_t f_nverts, f_cap_verts;
static uint32_t *f_idx; static uint32_t f_nidx, f_cap_idx;
static vkr_draw *f_draws; static uint32_t f_ndraws, f_cap_draws;
static vkr_frame f_frame;
static vkr_lightset f_sets[VKR_MAX_LIGHTSETS]; static uint32_t f_nsets, f_cur_set; /* the light sets of the frame; the one in force */
static LONG st_sets_full;
static LONG st_kind[VKR_KIND_COUNT]; /* draws by what they belong to (module scene) */
static int g_show_kinds;
static int g_modern; static float g_exposure = 1.0f, g_glow_gain = 1.5f;
static int g_shadows = 1; static float g_shadow_strength = 1.0f, g_shadow_distance = 120.0f;
static int g_keep_casters = 1, g_test_rename;
static int g_lights = 1; static float g_light_strength = 1.0f; /* [vkr] Lights, LightStrength: the modern mode's lamps */
/* Which light a glow texture of the game's belongs to (by the game's name for it). */
enum { GLOW_NONE, GLOW_LAMP /* s_yel_glow: street lamps, and the amber of signals */, GLOW_SIGNAL /* walk signs: s_red_glow_..., s_grn_glow_... */, GLOW_HEAD /* lt_glow */, GLOW_TAIL /* fxltglowred */,
       GLOW_LAMP_WHITE /* fxltglow, s_fxltglow, s_ltglow, glowcircle: lamps with white light */, GLOW_SIG_RED /* s_red_glow */, GLOW_SIG_GRN /* s_grn_glow */ };
#define MAX_FRAME_GLOWS 1024
static struct { uint32_t draw; int cls; } f_glows[MAX_FRAME_GLOWS]; static uint32_t f_nglows; /* the frame's glow draws of a known class */
static int g_tex_retry = 60; /* a texture the renderer refused is tried again after this many frames; [vkr] TestRetryEveryUse=1: at its next use, as before research 74 */
#define TEX_RETRY_FRAMES g_tex_retry
static LONGLONG st_tex_refused, st_tex_waiting; /* textures refused by the renderer; uses of one while it waits for its next try */
static int g_taa; static float g_taa_sharpen = 0.5f; /* enhanced options: temporal smoothing and its sharpening (research 86) */
/* enhanced options, the camera effects (research 87): each a switch and a strength (vkr_settings.inc) */
static int g_mblur, g_bloom, g_autoexp; static float g_mblur_strength = 0.5f, g_bloom_strength = 1.0f, g_autoexp_strength = 0.7f; /* (the lens was dropped: research 87) */
static int g_sky, g_fog; static float g_sky_strength = 1.0f, g_fog_strength = 1.0f, g_fog_low = 0.0f; /* enhanced options: the sky (research 88) and the fog reshaped (research 95; the haze before it was dropped) */
static int g_vol; static float g_vol_strength = 1.0f, g_vol_reach = 1.0f; /* enhanced option: volumetric light in fog and rain (research 96); how far its glows show (research 102) */
static uint32_t st_bridge_fog; /* draws of the lifting bridges given fog by us since the last statistics line (research 104) */
static int g_flare; static float g_flare_strength = 1.0f; /* enhanced option: the lens flare (research 97) */
static int g_materials; static float g_material_shine = 1.0f; /* enhanced option: physical materials (research 89) */
static int g_batch_city = 1; /* [vkr] BatchCity=0: the city's pieces drawn one by one as before research 83 (no menu line: the picture is the same) */
static int g_report_car; /* [vkr] ReportCar=n: list what we make of each piece of the car nearest the camera, n times (diagnostic) */
static int g_report_additive; /* [vkr] ReportAdditive=1: the glow report also lists small draws that add their light and are not of the glow kind */
static int g_report_glows; /* [vkr] ReportGlows=n: list the glows of n statistics frames (diagnostic) */
static int g_refl = 1, g_refl_show, g_game_shine; static float g_refl_strength = 0.7f;
static int g_ao = 1, g_ao_show; static float g_ao_strength = 1.0f, g_ao_radius = 1.2f, g_ao_distance = 150.0f;
static LONG st_lines;
static vkr_pass f_passes[VKR_MAX_PASSES]; static uint32_t f_npasses;
/* per view: the fog range of its first and last fogged draw, how many fogged draws, how often the range changed among them */
typedef struct { float first[2], last[2]; uint32_t draws, ranges; } pass_fog;
static pass_fog f_pass_fog[VKR_MAX_PASSES];
static D3DVIEWPORT7 f_pass_vp;   /* the viewport the current pass was opened with */
static int f_clear_depth, f_clear_color; static D3DCOLOR f_clear_argb; /* clears since the last draw */
static int g_pic_w, g_pic_h;     /* size of the picture, for viewport rectangles */
static int f_new_scene; /* the lists still hold the previous frame; cleared at the first draw of a scene */
/* The game's picture is filled with the key colour only while we have a frame of our own to
 * show under it. Without one (the loading picture before a race: a scene with 2D content
 * and no draws) the game's picture is what is shown, and the key colour filled the screen
 * around the loading picture (seen by the owner: bright pink). */
static int f_keyed;
static int g_test_key_always; /* [vkr] TestKeyAlways=1: as it was before (to show the fault) */
void vkr_forget_frame(void) { f_nverts = f_nidx = f_ndraws = 0; f_nglows = 0; f_npasses = 0; f_nsets = 0; f_keyed = 0; }

/* ---- the game's 2D layer, read back from its render surface ---- */
#define KEY_ARGB 0xFFFF00FFu /* magenta: the render surface is filled with it where nothing 2D is drawn */
#define BAND 16              /* rows examined and uploaded together */
static uint8_t *g_ov; static int g_ov_w, g_ov_h;
/* The HUD's pieces of this frame, noted by module hud; enlarged in g_ov when it has been read (research 73). */
static hud_piece g_hudp[HUD_MAX_PIECES]; static int g_nhudp;
static int g_hud_ours = 1; /* [vkr] HudPieces=0: module hud enlarges with DirectDraw's stretching copy, as before */
static LONGLONG st_pieces;
int vkr_hud_piece(int sx, int sy, int w, int h, int dx, int dy, int dw, int dh)
{
    hud_piece *p;
    if (!g_hud_ours || !g_active || g_nhudp >= HUD_MAX_PIECES) return 0;
    p = &g_hudp[g_nhudp++];
    p->sx = sx; p->sy = sy; p->w = w; p->h = h; p->dx = dx; p->dy = dy; p->dw = dw; p->dh = dh;
    return 1;
}
static LONGLONG st_overlay;

/* ---- statistics, logged every few seconds ---- */
static LARGE_INTEGER g_qpf;
static LONGLONG st_capture, st_render;
static LONGLONG mx_tex, mx_vb, mx_capture_frame, mx_overlay, mx_render; /* worst single cases, microseconds */
static unsigned long long cur_capture_ticks; /* this frame's capture so far, in fast_ticks */
/* The capture is timed in one frame of CAPTURE_TIMED_EVERY (the cycle counter is a slow
 * instruction on some processors: two reads per draw were 0.2 to 0.3 ms per frame here). */
#define CAPTURE_TIMED_EVERY 8
static int g_capture_timed = 1;
static LONGLONG st_capture_frames; /* frames whose capture was timed */
static LONG st_frames, st_draws, st_skipped, st_tex_uploads, st_vb_copies, st_camera_changes, st_mismatch;
static DWORD st_last_log, g_stats_every = 10000; /* the statistics lines' interval, ms; [vkr] TestStatsEvery (seconds, a test aid: the race tests wait for lines, not a fixed time) */

static float as_float(DWORD v) { float f; memcpy(&f, &v, 4); return f; } /* some render states hold floats */
static LONGLONG now_us(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * 1000000 / g_qpf.QuadPart; }
/* For timing what happens per draw: the processor's cycle counter, which is read without
 * leaving the process. The system's clock costs 114 ns a read under Wine here, and the
 * capture read it three times per draw: 2.7 ms per frame in a race with 8,000 draws
 * (research 76). Microseconds through the counter's rate, measured against the clock at
 * start; until then (or if that failed) the clock itself. */
static double g_tsc_per_us;
/* Raw counts, added up per frame and turned into microseconds once a frame (no division per draw). */
static unsigned long long fast_ticks(void) { return g_tsc_per_us > 0.0 ? __rdtsc() : (unsigned long long)now_us(); }
static LONGLONG ticks_us(unsigned long long t) { return g_tsc_per_us > 0.0 ? (LONGLONG)((double)t / g_tsc_per_us) : (LONGLONG)t; }

static HRESULT (WINAPI *real_BeginScene)(IDirect3DDevice7 *);
static HRESULT (WINAPI *real_EndScene)(IDirect3DDevice7 *);
static HRESULT (WINAPI *real_SetRenderState)(IDirect3DDevice7 *, D3DRENDERSTATETYPE, DWORD);
static HRESULT (WINAPI *real_SetTextureStageState)(IDirect3DDevice7 *, DWORD, D3DTEXTURESTAGESTATETYPE, DWORD);
static HRESULT (WINAPI *real_SetTexture)(IDirect3DDevice7 *, DWORD, IDirectDrawSurface7 *);
static HRESULT (WINAPI *real_SetTransform)(IDirect3DDevice7 *, D3DTRANSFORMSTATETYPE, D3DMATRIX *);
static HRESULT (WINAPI *real_MultiplyTransform)(IDirect3DDevice7 *, D3DTRANSFORMSTATETYPE, D3DMATRIX *);
static HRESULT (WINAPI *real_SetMaterial)(IDirect3DDevice7 *, D3DMATERIAL7 *);
static HRESULT (WINAPI *real_SetLight)(IDirect3DDevice7 *, DWORD, D3DLIGHT7 *);
static HRESULT (WINAPI *real_LightEnable)(IDirect3DDevice7 *, DWORD, BOOL);
static HRESULT (WINAPI *real_SetViewport)(IDirect3DDevice7 *, D3DVIEWPORT7 *);
static D3DVIEWPORT7 s_viewport; static LONG st_viewports, st_zclears;
static HRESULT (WINAPI *real_Clear)(IDirect3DDevice7 *, DWORD, D3DRECT *, DWORD, D3DCOLOR, D3DVALUE, DWORD);
static HRESULT (WINAPI *real_Load)(IDirect3DDevice7 *, IDirectDrawSurface7 *, POINT *, IDirectDrawSurface7 *, RECT *, DWORD);
static HRESULT (WINAPI *real_DrawPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitive)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, void *, DWORD, WORD *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveVB)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, IDirect3DVertexBuffer7 *, DWORD, DWORD, WORD *, DWORD, DWORD);

/* The module's parts, one job each. They are included here, not built on their own: they
 * share the state above, and the capture of a draw call stays in one piece for the compiler. */
#include "vkr_cache.inc"
#include "vkr_maps.inc"
#include "vkr_state.inc"
#include "vkr_walls.inc"
#include "vkr_capture.inc"
#include "vkr_window.inc"
#include "vkr_lights.inc"
#include "vkr_motion.inc"

static int present_frame(IDirectDrawSurface7 *rend)
{
    HWND hwnd = *(HWND *)GAME_HWND_ADDR;
    RECT rc;
    LONGLONG t0, t1;
    int shown;
    if (!g_active || g_swallow_only || !g_child || !f_ndraws || !hwnd || !GetClientRect(hwnd, &rc) || rc.right <= 0) {
        show_child(0);
        return 0;
    }
    t0 = now_us();
    {   /* frames in each full second, for the menu */
        static LONGLONG since; static int n;
        n++;
        if (!since) since = t0;
        if (t0 - since >= 1000000) { g_fps = (int)((LONGLONG)n * 1000000 / (t0 - since)); n = 0; since = t0; }
    }
    read_overlay(rend);
    menu_over();
    t1 = now_us();
    f_frame.verts = f_verts; f_frame.nverts = f_nverts;
    f_frame.indices = f_idx; f_frame.nindices = f_nidx;
    f_frame.draws = f_draws; f_frame.ndraws = f_ndraws;
    f_frame.passes = f_passes; f_frame.npasses = f_npasses;
    f_frame.lightsets = f_sets; f_frame.nlightsets = f_nsets;
    collect_lights();
    f_frame.local_lights = g_local; f_frame.nlocal_lights = g_nlocal; f_frame.local_strength = g_lights ? g_light_strength : 0.0f;
    f_frame.show_kinds = g_show_kinds;
    f_frame.modern = g_modern && !g_plain; f_frame.exposure = g_exposure; f_frame.glow_gain = g_glow_gain;
    f_frame.ao_strength = g_ao ? g_ao_strength : 0.0f; f_frame.ao_radius = g_ao_radius; f_frame.ao_distance = g_ao_distance; f_frame.ao_show = g_ao_show;
    f_frame.reflections = g_refl ? g_refl_strength : 0.0f; f_frame.refl_show = g_refl_show; f_frame.hide_shine = !g_game_shine; f_frame.keep_casters = g_keep_casters; f_frame.city = scene_level_stamp();
    {   /* Seconds of play since our first frame, starting anew every four hours: a float then
         * still tells milliseconds apart. (It used to be the clock's time within the hour:
         * rain rings and wind jumped at every full hour, whenever one had started playing.)
         * It stands while the game is paused (its menu, or module freeze: research 98), so
         * that water, wind and rain rings stand with the game and a frozen picture with an
         * effect on and off is the same moment. */
        static LONGLONG last, played;
        LONGLONG now = now_us();
        if (last && !*(volatile BYTE *)GAME_ROOT_PAUSED) played += now - last;
        last = now;
        f_frame.time = (float)((played / 1000) % 14400000) / 1000.0f;
    }
    f_frame.wetness = scene_weather() == 3 ? 1.0f : 0.0f; /* the game's weather: raining */
    f_frame.rain_rings = g_rain_rings;
    if (!g_maps_live && maps_wanted()) { /* switched on while playing: from here on textures get their maps */
        unsigned i;
        make_maps();
        g_maps_live = 1;
        for (i = 0; i < NCACHE; i++) if (g_texs[i].key) { g_texs[i].named = 0; g_texs[i].name_tries = 0; } /* asked again at their next use */
        log_printf("vkr: surface-detail maps in use from now on (window glass or ground detail was switched on)");
    }
    f_frame.detail = g_detail ? g_detail_strength : 0.0f;
    f_frame.relief = g_relief;
    f_frame.ground_detail = g_ground_detail;
    f_frame.render_w = g_pic_w; f_frame.render_h = g_pic_h;
    if (!display_picture_rect(f_frame.present)) memset(f_frame.present, 0, sizeof(f_frame.present)); /* (the bars where module display puts them) */
    if (!g_ground_on) f_frame.ground_detail = 0.0f;
    f_frame.joints = g_ground_on ? g_joints : 0.0f; f_frame.tyre_wear = g_ground_on ? g_tyre_wear : 0.0f; f_frame.puddles = g_ground_on ? g_puddles : 0.0f; f_frame.grass_depth = g_ground_on ? g_grass_depth : 0.0f;
    scene_want_survey(g_modern && g_shadows && !g_plain);
    f_frame.wind = g_plants_on ? g_wind : 0.0f; f_frame.plant_detail = g_plants_on ? g_plant_detail : 0.0f;
    {   /* The sun: the brightest light travelling downward in the first light set that has
         * lights. The game lights with three (seen at noon: the sun and two weaker fill
         * lights; at night one of them shines upward). How strong its shadows are follows
         * the weather: under a closed sky there is no sun to cast them. */
        static const float by_weather[4] = { 1.0f, 0.45f, 0.25f, 0.0f }; /* clear, cloudy, foggy, raining */
        uint32_t k; int b, best = -1, weather = scene_weather();
        static int said;
        f_frame.shadow_strength = 0.0f;
        f_frame.shadow_distance = g_shadow_distance;
        for (k = 0; k < f_nsets && !f_sets[k].nlights; k++) {}
        if (g_modern && g_shadows && weather < 0 && !said) { said = 1; log_printf("vkr: no sun shadows: they need module scene ([scene] Enabled=1)"); }
        memset(f_frame.sun_travel, 0, 12); memset(f_frame.sun_color, 0, 12);
        if (k < f_nsets) {
            const vkr_light *l = f_sets[k].lights;
            for (b = 0; b < f_sets[k].nlights; b++)
                if (l[b].dir[1] < -0.05f && (best < 0 || l[b].color[0] + l[b].color[1] + l[b].color[2] > l[best].color[0] + l[best].color[1] + l[best].color[2])) best = b;
            if (best >= 0) { memcpy(f_frame.sun_travel, l[best].dir, 12); memcpy(f_frame.sun_color, l[best].color, 12); } /* (the sky's, whatever the shadows) */
        }
        if (g_shadows && k < f_nsets && weather >= 0 && best >= 0) {
            memcpy(f_frame.sun_dir, f_sets[k].lights[best].dir, 12);
            f_frame.shadow_strength = g_shadow_strength * by_weather[weather];
        }
        /* the sky (research 88) needs module scene: the sky's draws and the weather */
        f_frame.weather = weather;
        f_frame.sky = g_sky && weather >= 0 ? g_sky_strength : 0.0f;
        f_frame.materials = g_materials && weather >= 0 ? g_material_shine : 0.0f; /* (research 89: needs the kinds of module scene) */
    }
    f_frame.fog = g_fog ? g_fog_strength : 0.0f; f_frame.fog_low = g_fog_low; /* (research 95; without module scene the weather is not known: as clear) */
    f_frame.volumetric = g_vol ? g_vol_strength : 0.0f; f_frame.volumetric_reach = g_vol_reach; /* (research 96, 102) */
    f_frame.flare = g_flare ? g_flare_strength : 0.0f; /* (research 97) */
    plant_extents();
    f_frame.taa = g_taa ? 1.0f : 0.0f; f_frame.taa_sharpen = g_taa_sharpen;
    f_frame.motion_blur = g_mblur ? g_mblur_strength : 0.0f; f_frame.bloom = g_bloom ? g_bloom_strength : 0.0f; f_frame.auto_exposure = g_autoexp ? g_autoexp_strength : 0.0f;
    motion_frame(); /* (vkr_motion.inc) */
    shown = vkr_render(&f_frame, rc.right, rc.bottom);
    {   /* say when the sun's shadows start or stop being drawn */
        static int was = -1;
        int on, view, casters;
        vkr_shadow_info(&on, &view, &casters);
        if (shown && on != was) {
            was = on;
            log_printf("vkr: sun shadows %s: weather %d, view %d of %lu, %d draws cast, strength %.2f, reach %.0f, sunlight travels %.2f %.2f %.2f", on ? "drawn" : "not drawn", scene_weather(), view, (unsigned long)f_npasses, casters,
                       (double)f_frame.shadow_strength, (double)f_frame.shadow_distance, (double)f_frame.sun_dir[0], (double)f_frame.sun_dir[1], (double)f_frame.sun_dir[2]);
        }
    }
    if (shown) show_child(1);
    st_overlay += t1 - t0;
    st_render += now_us() - t1;
    if (t1 - t0 > mx_overlay) mx_overlay = t1 - t0;
    if (now_us() - t1 > mx_render) mx_render = now_us() - t1;
    if (g_capture_timed) {
        LONGLONG cur = ticks_us(cur_capture_ticks);
        st_capture += cur; st_capture_frames++;
        if (cur > mx_capture_frame) mx_capture_frame = cur;
    }
    cur_capture_ticks = 0;
    g_capture_timed = (st_frames + 1) % CAPTURE_TIMED_EVERY == 0;
    st_frames++;
    return shown;
}

static HRESULT WINAPI my_BeginScene(IDirect3DDevice7 *d)
{
    POINT pt = { 0, 0 };
    int pw = 0, ph = 0, want = g_want_active && !g_failed;
    /* Only in a race, where the picture has the window's size. Menus are 640x480 and 2D. */
    if (want && !g_swallow_only) {
        HWND hwnd = *(HWND *)GAME_HWND_ADDR;
        RECT rc = { 0, 0, 0, 0 };
        display_window_to_picture(&pt, &pw, &ph);
        if (hwnd) GetClientRect(hwnd, &rc);
        /* A race: module display says so when it is on (research 106: a race can be 640x480,
         * the game's own setting, or larger than the window). Without it the picture is the
         * window's size, the game's own full-screen mode. Ours is worked out at the picture's
         * size and copied into the window. */
        int race = display_in_race();
        if (!hwnd || rc.right <= 0 || pw <= 0 || ph <= 0) want = 0;
        else if (race >= 0) { if (!race) want = 0; }
        else if (pw <= 640 || pw > rc.right || ph > rc.bottom) want = 0;
    }
    if (want && !g_swallow_only) {
        /* The renderer must exist before the first draw is captured: textures go to it as they are met. */
        HWND hwnd = *(HWND *)GAME_HWND_ADDR;
        RECT rc;
        GetClientRect(hwnd, &rc);
        if (!ensure_window(hwnd, &rc)) {
            g_failed = 1;
            want = 0;
            log_printf("vkr: renderer not available, the game draws by itself");
        }
    }
    g_active = want;
    if (g_active) {
        g_pic_w = pw; g_pic_h = ph;
        if (g_state_dev != d) read_state(d);
        f_new_scene = 1; /* keep the last frame until this scene brings draws: a paused game draws none */
        /* our picture replaces the 3D one: the render surface only carries the 2D layer, on the key colour */
        f_keyed = f_ndraws > 0 || g_test_key_always; /* a frame of ours to show: the last one, kept while the game draws nothing (a pause) */
        if (f_keyed) {   /* Direct3D clears the current viewport only, and with the large map that is the
             * upper half at this point: the lower half kept the last frames' 2D layer (the
             * speed digits piled up). So: the whole surface, then the game's viewport again. */
            D3DVIEWPORT7 was, whole = { 0, 0, pw, ph, 0.0f, 1.0f };
            int got = SUCCEEDED(IDirect3DDevice7_GetViewport(d, &was));
            if (got) real_SetViewport(d, &whole);
            real_Clear(d, 0, NULL, D3DCLEAR_TARGET, KEY_ARGB, 1.0f, 0);
            if (got) real_SetViewport(d, &was);
        }
    } else {
        show_child(0);
    }
    return real_BeginScene(d);
}

static HRESULT WINAPI my_EndScene(IDirect3DDevice7 *d)
{
    HRESULT hr = real_EndScene(d);
    if (g_active && !g_swallow_only) {
        if (g_verify_frames > 0) g_verify_frames--;
        if (g_report_at && g_frame_no == g_report_at) {
            int k;
            log_printf("vkr: state report, frame %d: draws | zenable zwrite zfunc zbias | blend atest afunc aref | fog lighting | colorop alphaop | filters mag/min/mip | texture", g_frame_no);
            for (k = 0; k < g_nreport; k++) {
                const DWORD *v = g_report[k].v;
                log_printf("vkr:   %5d | %lu %lu %lu %lu | %lu %lu %lu %lu | %lu %lu | %lu %lu | %lx | %lu", g_report[k].n, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13]);
            }
            log_printf("vkr:   fog: color %08lx mode table %lu vertex %lu start %g end %g density %g, shademode %lu, specular %lu, mipmap lod bias %g, zbuffer bits unknown",
                       s_rs[D3DRENDERSTATE_FOGCOLOR], s_rs[D3DRENDERSTATE_FOGTABLEMODE], s_rs[D3DRENDERSTATE_FOGVERTEXMODE],
                       (double)as_float(s_rs[D3DRENDERSTATE_FOGSTART]), (double)as_float(s_rs[D3DRENDERSTATE_FOGEND]), (double)as_float(s_rs[D3DRENDERSTATE_FOGDENSITY]),
                       s_rs[D3DRENDERSTATE_SHADEMODE], s_rs[D3DRENDERSTATE_SPECULARENABLE], (double)as_float(s_tss0[D3DTSS_MIPMAPLODBIAS]));
        }
        g_frame_no++;
    }
    if (GetTickCount() - st_last_log > g_stats_every) {
        log_printf("vkr: textures written by the game and copied %ld; loads: no source %ld, part patched %ld, no description %ld, source lock failed %ld, not followed %ld, whole copied %ld; read back: never loaded %ld, loaded %ld",
                   st_written, st_why[0], st_why[1], st_why[2], st_why[3], st_why[4], st_why[5], st_why[6], st_why[7]);
        memset(st_why, 0, sizeof(st_why));
        st_written = 0;
        {   /* the views of the last frame and their fog: the road view, the map, the mirror */
            char line[400]; int at = 0; uint32_t v;
            for (v = 0; v < f_npasses && at < 300; v++)
                at += snprintf(line + at, sizeof(line) - (size_t)at, "%s%u: %.0f%% x %.0f%% of the picture, fog %.0f to %.0f (its fogged draws: %lu, first %.0f to %.0f, %lu ranges)", v ? "; " : "", (unsigned)v,
                               (double)f_passes[v].w * 100.0, (double)f_passes[v].h * 100.0, (double)f_passes[v].fog_start, (double)f_passes[v].fog_end,
                               (unsigned long)f_pass_fog[v].draws, (double)f_pass_fog[v].first[0], (double)f_pass_fog[v].first[1], (unsigned long)f_pass_fog[v].ranges);
            if (f_npasses) log_printf("vkr: views of the last frame: %s", line);
        }
        {   /* the game's own light and haze of the last frame: what the sky is made from (research 88) */
            char line[600]; int at = 0; uint32_t k, b;
            for (k = 0; k < f_nsets && !f_sets[k].nlights; k++) {}
            if (k < f_nsets) {
                at += snprintf(line + at, sizeof(line) - (size_t)at, "ambient %.2f %.2f %.2f", (double)f_sets[k].ambient[0], (double)f_sets[k].ambient[1], (double)f_sets[k].ambient[2]);
                for (b = 0; b < (uint32_t)f_sets[k].nlights && b < 4; b++)
                    at += snprintf(line + at, sizeof(line) - (size_t)at, "; light travelling %.2f %.2f %.2f, colour %.2f %.2f %.2f", (double)f_sets[k].lights[b].dir[0], (double)f_sets[k].lights[b].dir[1],
                                   (double)f_sets[k].lights[b].dir[2], (double)f_sets[k].lights[b].color[0], (double)f_sets[k].lights[b].color[1], (double)f_sets[k].lights[b].color[2]);
            } else at += snprintf(line + at, sizeof(line) - (size_t)at, "no lights");
            for (k = 0; k < f_npasses && at < 500; k++)
                at += snprintf(line + at, sizeof(line) - (size_t)at, "; view %u fog colour %.2f %.2f %.2f", (unsigned)k, (double)f_passes[k].fog_color[0], (double)f_passes[k].fog_color[1], (double)f_passes[k].fog_color[2]);
            log_printf("vkr: the game's light in the last frame (weather %d): %s", scene_weather(), line);
        }
        if (st_tex_refused || st_tex_waiting) log_printf("vkr: TEXTURES REFUSED by the renderer since the last line: %lld (drawn white; uses while waiting to try again: %lld)", st_tex_refused, st_tex_waiting);
        st_tex_refused = st_tex_waiting = 0;
        if (st_frames) log_printf("vkr: pieces of the HUD enlarged in our own picture of the 2D layer: %.1f per frame", (double)st_pieces / (double)st_frames);
        st_pieces = 0;
        if (st_frames)
            log_printf("vkr: %ld frames, %ld draws per frame, capture %.2f ms, 2D layer %.2f ms, render %.2f ms per frame; uploads: %ld textures, %ld vertex buffers; "
                       "skipped draws %ld, line draws %ld, strided draws %ld, walls layered %ld, extra views %ld, viewport changes %ld, depth clears %ld, state mismatches %ld, draws in a state not reproduced %ld, light sets in the last frame %lu (over the limit %ld); textures changed by Lock %ld, Blt %ld, BltFast %ld, Load %ld (same source again %ld, copies %.2f ms per frame), Release %ld, read back %ld; worst: capture of a frame %.1f ms, one texture %.1f, one vertex buffer %.1f, 2D layer %.1f, render %.1f",
                       st_frames, st_draws / st_frames, st_capture_frames ? st_capture / 1000.0 / st_capture_frames : 0.0, st_overlay / 1000.0 / st_frames, st_render / 1000.0 / st_frames,
                       st_tex_uploads, st_vb_copies, st_skipped, st_lines, st_strided, st_layered, st_camera_changes, st_viewports, st_zclears, st_mismatch, st_unhandled, (unsigned long)f_nsets, st_sets_full,
                       st_by_cause[0], st_by_cause[1], st_by_cause[2], st_by_cause[3], st_same_src, st_load_time / 1000.0 / st_frames, st_by_cause[4], st_slow_reads,
                       mx_capture_frame / 1000.0, mx_tex / 1000.0, mx_vb / 1000.0, mx_overlay / 1000.0, mx_render / 1000.0);
        if (st_frames) {
            {
                int on, view, casters;
                vkr_shadow_info(&on, &view, &casters);
                log_printf("vkr: sun shadows %s, view %d of %lu, %d draws cast, sunlight travels %.2f %.2f %.2f; ambient occlusion %s; reflections %s, sky map %s, %d draws of the game's shine left out; textures with the game's name %ld, without %ld, surfaces that changed texture %ld", on ? "drawn" : "not drawn", view, (unsigned long)f_npasses, casters,
                           (double)f_frame.sun_dir[0], (double)f_frame.sun_dir[1], (double)f_frame.sun_dir[2], vkr_ao_drawn() ? "drawn" : "not drawn", vkr_refl_drawn() ? "drawn" : "not drawn", vkr_env_drawn() ? "drawn" : "not drawn", vkr_shine_hidden(), st_tex_named, st_tex_unnamed, st_tex_renamed);
                {
                    int pieces, verts, drawn, other;
                    vkr_keep_info(&pieces, &verts, &drawn, &other);
                    int blocks, blocks_ever;
                    scene_pages_info(&blocks, &blocks_ever);
                    {
                        long walks, nodes, refused;
                        scene_walk_info(&walks, &nodes, &refused);
                        log_printf("vkr: the game's texture list walked %ld times, %ld objects read, %ld reads refused", walks, nodes, refused);
                    }
                    log_printf("vkr: shadow casters kept: %d pieces of the city (%d vertices), %d of them drawn in place of what the game left out, %d left out: their block drawn in another version or a finer one known (research 94); the game drew %d blocks of the city in the last frame, %d different ones so far, %d more drawn once out of sight", pieces, verts, drawn, other, blocks, blocks_ever, scene_survey_count());
                }
            }
            if (g_report_car > 0) {
                /* diagnostic: what we make of every piece of the car nearest the camera */
                const float *vm = f_passes[0].view;
                float cx = -(vm[12] * vm[0] + vm[13] * vm[1] + vm[14] * vm[2]), cz = -(vm[12] * vm[8] + vm[13] * vm[9] + vm[14] * vm[10]), best = 1e30f;
                uint32_t i, t, object = 0;
                g_report_car--;
                for (i = 0; i < f_ndraws; i++) {
                    float dx = f_draws[i].world[12] - cx, dz = f_draws[i].world[14] - cz, dd = dx * dx + dz * dz;
                    if (f_draws[i].kind == VKR_KIND_VEHICLE && f_draws[i].object && dd < best) { best = dd; object = f_draws[i].object; }
                }
                for (i = 0; i < g_nlocal; i++) {
                    const vkr_local_light *l = &g_local[i];
                    float dx = l->pos[0] - cx, dz = l->pos[2] - cz;
                    if (dx * dx + dz * dz < 30.0f * 30.0f)
                        log_printf("vkr: light %lu near the camera (%.1f %.1f): at %.2f %.2f %.2f, colour %.2f %.2f %.2f, towards %.2f %.2f %.2f, cone %.2f, reach %.1f, size %.1f",
                                   (unsigned long)i, (double)cx, (double)cz, (double)l->pos[0], (double)l->pos[1], (double)l->pos[2], (double)l->color[0], (double)l->color[1], (double)l->color[2],
                                   (double)l->dir[0], (double)l->dir[1], (double)l->dir[2], (double)l->cone, (double)l->range, (double)l->size);
                }
                for (i = 0; i < f_ndraws && object; i++) if (f_draws[i].object == object && f_draws[i].kind == VKR_KIND_VEHICLE) {
                    log_printf("vkr: the car nearest the camera stands at %.2f %.2f %.2f, its x axis %.2f %.2f, its z axis %.2f %.2f", (double)f_draws[i].world[12], (double)f_draws[i].world[13], (double)f_draws[i].world[14],
                               (double)f_draws[i].world[0], (double)f_draws[i].world[2], (double)f_draws[i].world[8], (double)f_draws[i].world[10]);
                    break;
                }
                for (i = 0; i < f_ndraws && object; i++) {
                    const vkr_draw *d = &f_draws[i];
                    const tex_entry *e = NULL;
                    const char *name = NULL;
                    if (d->object != object) continue;
                    for (t = 0; t < NCACHE && !e; t++) if (g_texs[t].key && g_texs[t].texture == d->texture && d->texture) e = &g_texs[t];
                    if (e) name = scene_texture_name(e->key, e->last_src, (unsigned long)g_frame_no);
                    log_printf("vkr: car piece %lu: %lu indices, kind %lu, flags %lx, lights %lu, material %lu, alpha %.3f, texture %lu %s; its entry: material %lu, maps state %d, maps %lu, ground map %d, named %d",
                               (unsigned long)i, (unsigned long)d->index_count, (unsigned long)d->kind, (unsigned long)d->flags, (unsigned long)d->lights, (unsigned long)d->material, (double)d->diffuse[3],
                               (unsigned long)d->texture, name ? name : "(no name)", e ? (unsigned long)e->material : 0ul, e ? e->maps_state : -1, e ? (unsigned long)e->maps : 0ul, e ? e->ground_map : -1, e ? e->named : -1);
                }
            }
            if (g_report_glows > 0) {
                /* diagnostic for the night lights: every glow the game drew in this frame */
                uint32_t i, shown = 0, total = 0;
                g_report_glows--;
                for (i = 0; i < f_ndraws; i++) {
                    const vkr_draw *d = &f_draws[i];
                    float c[3] = { 0, 0, 0 }, col[4] = { 0, 0, 0, 0 }, ext = 0, nrm[3] = { 0, 0, 0 };
                    uint32_t k, n = 0, t;
                    const char *name = NULL;
                    if ((d->kind != VKR_KIND_GLOW && !(g_report_additive && (d->flags & VKR_BLEND_ADD) && d->index_count <= 24)) || !d->index_count) continue;
                    total++;
                    if (shown >= 400) continue;
                    for (k = 0; k < d->index_count; k++) {
                        const vkr_vertex *v = &f_verts[f_idx[d->first_index + k]];
                        const float *m = d->world;
                        c[0] += v->pos[0] * m[0] + v->pos[1] * m[4] + v->pos[2] * m[8] + m[12];
                        c[1] += v->pos[0] * m[1] + v->pos[1] * m[5] + v->pos[2] * m[9] + m[13];
                        c[2] += v->pos[0] * m[2] + v->pos[1] * m[6] + v->pos[2] * m[10] + m[14];
                        col[0] += v->bgra[2]; col[1] += v->bgra[1]; col[2] += v->bgra[0]; col[3] += v->bgra[3];
                        n++;
                    }
                    c[0] /= n; c[1] /= n; c[2] /= n;
                    for (k = 0; k < d->index_count; k++) {
                        const vkr_vertex *v = &f_verts[f_idx[d->first_index + k]];
                        const float *m = d->world;
                        float x = v->pos[0] * m[0] + v->pos[1] * m[4] + v->pos[2] * m[8] + m[12] - c[0], y = v->pos[0] * m[1] + v->pos[1] * m[5] + v->pos[2] * m[9] + m[13] - c[1],
                              z = v->pos[0] * m[2] + v->pos[1] * m[6] + v->pos[2] * m[10] + m[14] - c[2], r = sqrtf(x * x + y * y + z * z);
                        if (r > ext) ext = r;
                    }
                    if (d->index_count >= 3) { /* the first triangle's facing */
                        const vkr_vertex *a = &f_verts[f_idx[d->first_index]], *b = &f_verts[f_idx[d->first_index + 1]], *e = &f_verts[f_idx[d->first_index + 2]];
                        float u[3] = { b->pos[0] - a->pos[0], b->pos[1] - a->pos[1], b->pos[2] - a->pos[2] }, w[3] = { e->pos[0] - a->pos[0], e->pos[1] - a->pos[1], e->pos[2] - a->pos[2] };
                        float l;
                        nrm[0] = u[1] * w[2] - u[2] * w[1]; nrm[1] = u[2] * w[0] - u[0] * w[2]; nrm[2] = u[0] * w[1] - u[1] * w[0];
                        l = sqrtf(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
                        if (l > 0) { nrm[0] /= l; nrm[1] /= l; nrm[2] /= l; }
                    }
                    for (t = 0; t < NCACHE && !name; t++)
                        if (g_texs[t].key && g_texs[t].texture == d->texture && d->texture) name = scene_texture_name(g_texs[t].key, g_texs[t].last_src, (unsigned long)g_frame_no);
                    {
                        /* a vehicle's body drawn under the same object number: its heading */
                        uint32_t j; int body = 0; float hx = 0, hz = 0, bx = 0, bz = 0;
                        for (j = 0; j < f_ndraws && !body; j++)
                            if (f_draws[j].object == d->object && d->object && f_draws[j].kind == VKR_KIND_VEHICLE) { body = 1; hx = f_draws[j].world[8]; hz = f_draws[j].world[10]; bx = f_draws[j].world[12]; bz = f_draws[j].world[14]; }
                        if (body) log_printf("vkr:   glow %lu's object has a vehicle body at %.1f %.1f, its z axis %.2f %.2f", (unsigned long)i, (double)bx, (double)bz, (double)hx, (double)hz);
                        if (!body) { /* what else is drawn under its object (a lamp's post: where it stands; research 100) */
                            int post = 0; float px = 0, py = 0, pz = 0;
                            for (j = 0; j < f_ndraws && !post; j++)
                                if (f_draws[j].object == d->object && d->object && f_draws[j].kind != VKR_KIND_GLOW) { post = f_draws[j].kind; px = f_draws[j].world[12]; py = f_draws[j].world[13]; pz = f_draws[j].world[14]; }
                            DWORD vt = 0, fields[8] = { 0 };   /* its class (the game's instance: its first word), and what follows it */
                            if (d->object) { mem_read(&vt, (const void *)(ULONG_PTR)d->object, 4); mem_read(fields, (const void *)(ULONG_PTR)(d->object + 4), sizeof(fields)); }
                            char model[48];
                            if (scene_model_name(d->object, model, sizeof(model))) log_printf("vkr:   glow %lu's object is a %s", (unsigned long)i, model);
                            if (post) log_printf("vkr:   glow %lu's object (class %08lx; %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx) has a draw of kind %d standing at %.1f %.1f %.1f", (unsigned long)i, vt, fields[0], fields[1], fields[2], fields[3], fields[4], fields[5], fields[6], fields[7], post, (double)px, (double)py, (double)pz);
                            else log_printf("vkr:   glow %lu's object (class %08lx; %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx) has nothing else drawn", (unsigned long)i, vt, fields[0], fields[1], fields[2], fields[3], fields[4], fields[5], fields[6], fields[7]);
                        }
                    }
                    log_printf("vkr: glow %lu: object %lu, %lu indices, at %.1f %.1f %.1f, reach %.2f, facing %.2f %.2f %.2f, colour %.0f %.0f %.0f alpha %.0f, texture %s, flags %lx, pass %lu, kind %d",
                               (unsigned long)i, (unsigned long)d->object, (unsigned long)d->index_count, (double)c[0], (double)c[1], (double)c[2], (double)ext,
                               (double)nrm[0], (double)nrm[1], (double)nrm[2], (double)(col[0] / n), (double)(col[1] / n), (double)(col[2] / n), (double)(col[3] / n),
                               name ? name : "(no name)", (unsigned long)d->flags, (unsigned long)d->pass, (int)d->kind);
                    shown++;
                }
                {
                    const float *m = f_passes[0].view;
                    log_printf("vkr: glows in this frame: %lu (%lu listed); camera at %.1f %.1f %.1f looking along %.2f %.2f %.2f", (unsigned long)total, (unsigned long)shown,
                               (double)-(m[12] * m[0] + m[13] * m[1] + m[14] * m[2]), (double)-(m[12] * m[4] + m[13] * m[5] + m[14] * m[6]), (double)-(m[12] * m[8] + m[13] * m[9] + m[14] * m[10]),
                               (double)m[2], (double)m[6], (double)m[10]);
                }
            }
            { unsigned nb, res, use, sl, all; vkr_texture_memory(&nb, &res, &use); vkr_texture_slots(&sl, &all); log_printf("vkr: texture memory: %u blocks, %u MB reserved, %u MB in use; texture slots in use %u of %u, given back at the game's Release %ld", nb, res >> 10, use >> 10, sl, all, st_tex_given_back); }
            if (g_modern) log_printf("vkr: surface detail %s: %ld textures drawn with a map, %ld without one (%ld times a map was refused by a .none note, %ld times a surface with a map got another picture)", g_detail ? "on" : "off", st_maps_loaded, st_maps_missing, st_maps_none, st_maps_changed);
            if (g_modern) lights_statistics(); /* (vkr_lights.inc) */
            if (g_motion_on || (g_modern && (g_mblur || g_bloom || g_autoexp))) {
                unsigned e = vkr_enhanced_drawn();
                log_printf("vkr: enhanced passes drawn in the last frame: motion vectors %d, temporal smoothing %d, motion blur %d, bloom %d, automatic exposure %d",
                           vkr_motion_drawn(), vkr_taa_drawn(), (e & VKR_ENH_MOTION_BLUR) != 0, (e & VKR_ENH_BLOOM) != 0, (e & VKR_ENH_EXPOSURE) != 0);
                if (e & VKR_ENH_EXPOSURE) { float m, a, x; vkr_exposure_info(&m, &a, &x); log_printf("vkr: automatic exposure: the meter reads %.2f, the eye %.2f (log2 of the luminance), the picture times %.3f", (double)m, (double)a, (double)x); }
            }
            if (g_modern && (g_sky || g_fog)) {
                float s, d, h, a;
                vkr_sky_info(&s, &d, &h, &a);
                log_printf("vkr: sky %s, fog %s in the last frame: the model's share in the sky %.2f, the sun's disc %.2f, the fog's strength %.2f, its low share %.2f; the game's sun travels %.2f %.2f %.2f, colour %.2f %.2f %.2f; weather %d",
                           g_sky ? "on" : "off", g_fog ? "on" : "off", (double)s, (double)d, (double)h, (double)a, (double)f_frame.sun_travel[0], (double)f_frame.sun_travel[1], (double)f_frame.sun_travel[2],
                           (double)f_frame.sun_color[0], (double)f_frame.sun_color[1], (double)f_frame.sun_color[2], f_frame.weather);
            }
            if (g_modern && g_vol) {
                float s, l, e, far_;
                vkr_volume_info(&s, &l, &e, &far_);
                log_printf("vkr: volumetric light %s in the last frame: the sun's factor %.3f, the lights' %.6f per metre, the fog's end %.0f m, the weather %d (research 96); the lamps' glows followed to %.0f m (research 102)",
                           s > 0.0f || l > 0.0f ? "on" : "off (only in fog and rain)", (double)s, (double)l, (double)e, f_frame.weather, (double)far_);
            }
            log_printf("vkr: lifting bridges and ships: draws given the fog the game leaves off %lu, frames the game was paused and module scene drew them %u (research 104)",
                       (unsigned long)st_bridge_fog, scene_bridges_paused());
            st_bridge_fog = 0;
            if (g_modern && g_flare) {
                float k, u, v;
                vkr_flare_info(&k, &u, &v);
                log_printf("vkr: lens flare %s in the last frame: strength %.2f, the sun on the picture at %.2f %.2f (research 97)",
                           k > 0.0f ? "on" : "off (no sun in view, night, fog or rain)", (double)k, (double)u, (double)v);
            }
            if (g_modern && g_materials) {
                float m[5]; vkr_material_info(m);
                log_printf("vkr: materials on in the last frame: shine %.2f, the sun's share %.2f, its light %.2f %.2f %.2f; textures named metal %ld, painted %ld",
                           (double)m[0], (double)m[1], (double)m[2], (double)m[3], (double)m[4], st_tex_metal, st_tex_painted);
            }
            if (g_motion_on) log_printf("vkr: motion vectors: %ld draws per frame moved, %ld jumps, %ld cuts", st_moved / st_frames, st_jumped, st_cuts);
            st_moved = st_jumped = st_cuts = 0;
            log_printf("vkr: draws per frame by kind: not known %ld, sky %ld, ground and buildings %ld, standing objects %ld, vehicles %ld, pedestrians %ld, props %ld, "
                       "other moving objects %ld, the game's shadows %ld, glows %ld, effects %ld",
                       st_kind[0] / st_frames, st_kind[1] / st_frames, st_kind[2] / st_frames, st_kind[3] / st_frames, st_kind[4] / st_frames, st_kind[5] / st_frames,
                       st_kind[6] / st_frames, st_kind[7] / st_frames, st_kind[8] / st_frames, st_kind[9] / st_frames, st_kind[10] / st_frames);
        }
        memset(st_kind, 0, sizeof(st_kind));
        st_viewports = st_zclears = 0; st_unhandled = 0; st_sets_full = 0; st_layered = 0; st_strided = 0; st_lines = 0;
        st_frames = st_draws = st_skipped = st_tex_uploads = st_vb_copies = st_camera_changes = 0;
        st_capture = st_render = st_overlay = 0; st_capture_frames = 0;
        memset(st_by_cause, 0, sizeof(st_by_cause));
        st_slow_reads = st_same_src = 0; st_load_time = 0;
        mx_tex = mx_vb = mx_capture_frame = mx_overlay = mx_render = 0;
        st_last_log = GetTickCount();
    }
    return hr;
}

/* Trees for the wind: the game draws a tree in several pieces (trunk, crown, leaves) about
 * the tree's own middle. All pieces placed at the same spot are one tree; its lowest point
 * and its height go into the pieces' world matrices (see VKR_PLANT). Modern mode only: the
 * original shaders take the matrix as it is. */
static void plant_extents(void)
{
    static struct { float at[3], lo, hi; } trees[256];
    static float lo_of[4096], hi_of[4096]; static uint32_t draw_of[4096];
    int ntrees = 0, nplants = 0, i, t;
    uint32_t k, j;
    if (!f_frame.modern) return;
    for (k = 0; k < f_ndraws && nplants < 4096; k++) {
        const vkr_draw *d = &f_draws[k];
        float lo = 1e9f, hi = -1e9f;
        if (!(d->flags & VKR_PLANT)) continue;
        for (j = 0; j < d->index_count; j++) { float y = f_verts[f_idx[d->first_index + j]].pos[1]; if (y < lo) lo = y; if (y > hi) hi = y; }
        if (lo > hi) continue;
        draw_of[nplants] = k; lo_of[nplants] = lo; hi_of[nplants] = hi; nplants++;
        for (t = 0; t < ntrees; t++) if (!memcmp(trees[t].at, &d->world[12], 12)) break;
        if (t == ntrees) { if (ntrees == 256) continue; memcpy(trees[t].at, &d->world[12], 12); trees[t].lo = lo; trees[t].hi = hi; ntrees++; }
        if (lo < trees[t].lo) trees[t].lo = lo;
        if (hi > trees[t].hi) trees[t].hi = hi;
    }
    for (i = 0; i < nplants; i++) {
        vkr_draw *d = &f_draws[draw_of[i]];
        float lo = lo_of[i], hi = hi_of[i];
        for (t = 0; t < ntrees; t++) if (!memcmp(trees[t].at, &d->world[12], 12)) { lo = trees[t].lo; hi = trees[t].hi; break; }
        d->plant_foot = lo; d->plant_height = hi - lo;
        /* A trunk is a prism of a few flat sides: its corners get the mean direction of the
         * sides meeting there, so that light runs round it smoothly. */
        if (!(d->flags & VKR_ALPHATEST) && d->index_count <= 600 && d->index_count % 3 == 0) {
            static float sum[600][3];
            uint32_t a, b;
            memset(sum, 0, sizeof(float) * 3 * d->index_count);
            for (a = 0; a + 2 < d->index_count; a += 3) {
                const float *p0 = f_verts[f_idx[d->first_index + a]].pos, *p1 = f_verts[f_idx[d->first_index + a + 1]].pos, *p2 = f_verts[f_idx[d->first_index + a + 2]].pos;
                float e1[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] }, e2[3] = { p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2] };
                float fn[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
                const float *old = f_verts[f_idx[d->first_index + a]].normal;
                if (fn[0] * old[0] + fn[1] * old[1] + fn[2] * old[2] < 0.0f) { fn[0] = -fn[0]; fn[1] = -fn[1]; fn[2] = -fn[2]; } /* the way the game's own normal points */
                for (b = 0; b < d->index_count; b++) { /* every corner at one of this side's three places */
                    const float *q = f_verts[f_idx[d->first_index + b]].pos;
                    if (!memcmp(q, p0, 12) || !memcmp(q, p1, 12) || !memcmp(q, p2, 12)) { sum[b][0] += fn[0]; sum[b][1] += fn[1]; sum[b][2] += fn[2]; }
                }
            }
            for (b = 0; b < d->index_count; b++) {
                float len = (float)sqrt(sum[b][0] * sum[b][0] + sum[b][1] * sum[b][1] + sum[b][2] * sum[b][2]);
                float *nrm = f_verts[f_idx[d->first_index + b]].normal;
                if (len > 1e-9f && (nrm[0] != 0.0f || nrm[1] != 0.0f || nrm[2] != 0.0f)) { nrm[0] = sum[b][0] / len; nrm[1] = sum[b][1] / len; nrm[2] = sum[b][2] / len; }
            }
        }
    }
}

/* ---- the settings menu (F9; vkr_menu.c) ---- */
#include "vkr_settings.inc" /* the menu's table and the settings read from mm2fix.ini */
#define N_MENU ((int)(sizeof(g_menu) / sizeof(g_menu[0])))

/* The panel goes into the picture of the game's 2D layer. read_overlay leaves rows without
 * content as they were (they are not sent): with the menu open they are cleared and the
 * whole picture is sent. */
static void menu_over(void)
{
    int nb, b, i;
    static unsigned char has[512];
    if (!menu_open() || !g_ov || g_ov_w <= 0 || g_ov_h <= 0) return;
    nb = (g_ov_h + BAND - 1) / BAND;
    if (nb > (int)sizeof(has)) return;
    memset(has, 0, sizeof(has));
    if (f_frame.overlay)
        for (i = 0; i < f_frame.overlay_nruns; i++)
            for (b = f_frame.overlay_runs[i].y0 / BAND; b * BAND < f_frame.overlay_runs[i].y1 && b < nb; b++) has[b] = 1;
    for (b = 0; b < nb; b++)
        if (!has[b]) {
            int y0 = b * BAND, y1 = y0 + BAND < g_ov_h ? y0 + BAND : g_ov_h;
            memset(g_ov + (size_t)y0 * g_ov_w * 4, 0, (size_t)(y1 - y0) * g_ov_w * 4);
        }
    {   /* the mouse: where it is in the game's window, in the 2D layer's pixels */
        HWND hwnd = *(HWND *)GAME_HWND_ADDR;
        POINT pt;
        int mx = -1, my = -1, pw = 0, ph = 0;
        /* (through module display's placement: with bars beside or above the picture the window is not the picture, research 106) */
        if (hwnd && GetForegroundWindow() == hwnd && GetCursorPos(&pt) && ScreenToClient(hwnd, &pt)) {
            display_window_to_picture(&pt, &pw, &ph);
            if (pw > 0 && ph > 0 && pt.x >= 0 && pt.y >= 0 && pt.x < pw && pt.y < ph) { mx = (int)((long long)pt.x * g_ov_w / pw); my = (int)((long long)pt.y * g_ov_h / ph); }
        }
        menu_mouse(g_menu, N_MENU, g_ov_w, g_ov_h, mx, my, (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0, (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
    }
    {
        char status[32];
        snprintf(status, sizeof(status), "%d FRAMES PER SECOND", g_fps);
        {   /* the notice: what was changed and applies only later (the owner, 2026-11-29) */
            int restart = g_options.msaa != g_started_msaa || g_options.anisotropy != g_started_aniso, race = display_race_pending();
            static int was = -1;
            char notice[200];
            snprintf(notice, sizeof(notice), "%s%s%s", restart ? "RESTART THE GAME FOR THE NEW EDGE SMOOTHING OR FILTERING (SAVED)" : "",
                     restart && race ? "\n" : "", race ? "NEW RACE RESOLUTION: QUIT TO THE RACE MENU AND START A RACE (SAVE TO KEEP IT)" : "");
            menu_set_notice(restart || race ? notice : NULL);
            if ((restart | race << 1) != was) {
                if (restart || race) log_printf("vkr: menu: notice: %s%s", restart ? "restart the game for edge smoothing or filtering; " : "", race ? "the race resolution changes at the next race" : "");
                was = restart | race << 1;
            }
        }
        menu_draw(g_ov, g_ov_w, g_ov_h, g_menu, N_MENU, g_plain ? "F8: EFFECTS ARE OFF FOR THE MOMENT" : NULL, g_fps > 0 ? status : NULL);
    }
    f_frame.overlay = g_ov; f_frame.overlay_w = g_ov_w; f_frame.overlay_h = g_ov_h;
    f_frame.overlay_nruns = 1; f_frame.overlay_runs[0].y0 = 0; f_frame.overlay_runs[0].y1 = g_ov_h;
}

/* Watcher thread. This module is last in the table, so its hooks are installed last and
 * called first: a swallowed draw never reaches the other modules or Direct3D. */
static void tick(void)
{
    static int key_was_down;
    IDirect3DDevice7 *dev = *(IDirect3DDevice7 **)GAME_LPD3DDEV_ADDR;
    char path[MAX_PATH];
    int down = game_has_focus() && (GetAsyncKeyState(VK_F10) & 0x8000) != 0; /* (keys only while the game has the keyboard) */
    {
        /* Keys: F10 our renderer or the game's, F9 the menu, F8 all effects off for the
         * moment (the original look; the settings stay). Everything else is in the menu;
         * the files mm2fix.<name> still switch single parts (scripts/ctl.sh). */
        static int f8_was;
        int f8 = game_has_focus() && (GetAsyncKeyState(VK_F8) & 0x8001) != 0; /* (the low bit: pressed and let go between two looks) */
        char plain[MAX_PATH];
        snprintf(plain, sizeof(plain), "%smm2fix.plain", game_dir());
        if ((f8 && !f8_was) || DeleteFileA(plain)) { g_plain = !g_plain; log_printf("vkr: effects %s", g_plain ? "off for the moment (F8)" : "back on"); }
        f8_was = f8;
        menu_tick(g_menu, N_MENU);
        apply_race_size();
        {
            char kinds[MAX_PATH];
            snprintf(kinds, sizeof(kinds), "%smm2fix.kinds", game_dir());
            if (DeleteFileA(kinds)) { g_show_kinds = !g_show_kinds; log_printf("vkr: tint by kind %s", g_show_kinds ? "on" : "off"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.modern", game_dir());
            if (DeleteFileA(file)) { g_modern = !g_modern; log_printf("vkr: %s", g_modern ? "modern mode (linear light, tone curve)" : "original look"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.ground", game_dir());
            if (DeleteFileA(file)) { g_ground_on = !g_ground_on; log_printf("vkr: ground detail (grain, joints, wheel tracks, grass) %s (modern mode only)", g_ground_on ? "on" : "off"); }
            snprintf(file, sizeof(file), "%smm2fix.relief", game_dir());
            if (DeleteFileA(file)) { static float kept = 0.2f; float t = g_relief; g_relief = kept; kept = t; log_printf("vkr: relief %s (modern mode only)", g_relief > 0.0f ? "on" : "off"); }
            snprintf(file, sizeof(file), "%smm2fix.layerwalls", game_dir()); /* (for the depth experiment, research 64) */
            if (DeleteFileA(file)) { g_layer_walls = !g_layer_walls; log_printf("vkr: walls in one plane are %s", g_layer_walls ? "layered" : "left as the game draws them"); }
            snprintf(file, sizeof(file), "%smm2fix.detail", game_dir());
            if (DeleteFileA(file)) { g_detail = !g_detail; log_printf("vkr: surface detail %s (modern mode only)", g_detail ? "on" : "off"); }
        }
        lights_files(); /* (vkr_lights.inc) */
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.reflections", game_dir());
            if (DeleteFileA(file)) { g_refl = !g_refl; log_printf("vkr: reflections %s (modern mode only)", g_refl ? "on" : "off"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.ao", game_dir());
            if (DeleteFileA(file)) { g_ao = !g_ao; log_printf("vkr: ambient occlusion %s (modern mode only)", g_ao ? "on" : "off"); }
        }
        {
            char file[MAX_PATH];
            snprintf(file, sizeof(file), "%smm2fix.shadows", game_dir());
            if (DeleteFileA(file)) { g_shadows = !g_shadows; log_printf("vkr: sun shadows %s (modern mode only)", g_shadows ? "on" : "off"); }
            enhanced_files(); /* (vkr_settings.inc) */
            snprintf(file, sizeof(file), "%smm2fix.batch", game_dir()); /* (to compare the picture, research 83) */
            if (DeleteFileA(file)) { g_batch_city = !g_batch_city; vkr_batch_city(g_batch_city); log_printf("vkr: the city's draws %s", g_batch_city ? "joined" : "one by one"); }
        }
    }
    snprintf(path, sizeof(path), "%smm2fix.vkr", game_dir());
    if (DeleteFileA(path) || (down && !key_was_down)) {
        InterlockedExchange(&g_want_active, !g_want_active);
        log_printf("vkr: %s", g_want_active ? "on" : "off (the game's own picture)");
    }
    key_was_down = down;
    {   /* follow texture writes from the start: every DirectDraw surface shares the render surface's vtable */
        IDirectDrawSurface7 *rend = *(IDirectDrawSurface7 **)GAME_LPDSREND_ADDR;
        if (rend) hook_surface_vtable(rend);
    }
    if (dev && dev != g_dev) {
        void **vt = com_vtable(dev);
        if (vt) g_dev = dev; /* (a vtable that could not be read: try again at the next tick) */
#define HOOK(method, mine, real) \
    hook_vtable(vt, (int)(offsetof(IDirect3DDevice7Vtbl, method) / sizeof(void *)), mine, &real);
        HOOK(BeginScene, my_BeginScene, real_BeginScene)
        HOOK(EndScene, my_EndScene, real_EndScene)
        HOOK(SetRenderState, my_SetRenderState, real_SetRenderState)
        HOOK(SetTextureStageState, my_SetTextureStageState, real_SetTextureStageState)
        HOOK(SetTexture, my_SetTexture, real_SetTexture)
        HOOK(SetTransform, my_SetTransform, real_SetTransform)
        HOOK(MultiplyTransform, my_MultiplyTransform, real_MultiplyTransform)
        HOOK(SetMaterial, my_SetMaterial, real_SetMaterial)
        HOOK(SetLight, my_SetLight, real_SetLight)
        HOOK(LightEnable, my_LightEnable, real_LightEnable)
        HOOK(Load, my_Load, real_Load)
        HOOK(Clear, my_Clear, real_Clear)
        HOOK(SetViewport, my_SetViewport, real_SetViewport)
        HOOK(DrawPrimitive, my_DrawPrimitive, real_DrawPrimitive)
        HOOK(DrawIndexedPrimitive, my_DrawIndexedPrimitive, real_DrawIndexedPrimitive)
        HOOK(DrawPrimitiveStrided, my_DrawPrimitiveStrided, real_DrawPrimitiveStrided)
        HOOK(DrawIndexedPrimitiveStrided, my_DrawIndexedPrimitiveStrided, real_DrawIndexedPrimitiveStrided)
        HOOK(DrawPrimitiveVB, my_DrawPrimitiveVB, real_DrawPrimitiveVB)
        HOOK(DrawIndexedPrimitiveVB, my_DrawIndexedPrimitiveVB, real_DrawIndexedPrimitiveVB)
#undef HOOK
        g_state_dev = NULL; /* a new device starts from its own defaults: read them at the next scene */
        log_printf("vkr: hooked Direct3D device %p", (void *)dev);
    }
}

static void init(void)
{
    read_settings(); /* (vkr_settings.inc) */
    menu_load(g_menu, N_MENU); /* what the player saved in the menu wins over mm2fix.ini */
    apply_race_size();
    log_printf("vkr: starts in the %s; parts switched on: shadows %d, ambient occlusion %d, reflections %d, night lights %d, window glass %d, ground detail %d",
               g_modern ? "modern look" : "original look", g_shadows, g_ao, g_refl, g_lights, g_detail, g_ground_on);
    vkr_keys_init(); /* the menu's keys stay the menu's while it is open (vkr_keys.c) */
    QueryPerformanceFrequency(&g_qpf);
    {   /* What one clock read costs here (research 76: the capture read it three times per draw):
         * under Wine each is a crossing into the system. Logged so that every machine's log says.
         * Then the cycle counter's rate, over 20 ms of the clock. */
        LONGLONG a = now_us(), b, c0, c;
        unsigned long long t0, t1;
        volatile LONGLONG sink = 0;
        int k;
        for (k = 0; k < 100000; k++) sink += now_us();
        b = now_us();
        c0 = now_us(); t0 = __rdtsc();
        do c = now_us(); while (c - c0 < 20000);
        t1 = __rdtsc();
        if (t1 > t0 && c > c0) g_tsc_per_us = (double)(t1 - t0) / (double)(c - c0);
        log_printf("vkr: one clock read costs %.0f ns (check %d); per-draw timing by the cycle counter at %.0f MHz; our DLL is at %p",
                   (double)(b - a) * 1000.0 / 100000.0, (int)(sink & 1), g_tsc_per_us, (void *)GetModuleHandleA("mm2fix.dll"));
    }
    if (!g_swallow_only && !cfg_int("display", "Enabled", 0)) {
        log_printf("vkr: needs [display] Enabled=1; staying off");
        g_failed = 1;
    }
    log_printf("vkr: experimental renderer %s%s (F10 or the file mm2fix.vkr toggles)", g_want_active ? "on" : "off",
               g_swallow_only ? ", swallow only" : "");
}

const mm2_module mod_vkr = { "vkr", 0, init, tick };
