/* vkr: a renderer of our own. This header is the seam: the renderer is handed a plain
 * description of a frame (vertices, triangles, draws with their material and state,
 * lights, camera) and knows nothing about the game or Direct3D. Today the frame comes
 * from capturing the game's Direct3D 7 calls (modules/vkr.c); later it can come from
 * hooks higher up in the engine, or from our own game code.
 *
 * Conventions follow the game's: row-vector matrices as 16 floats (v' = v * M), depth
 * 0..1, colours in display (gamma) space, vertex colour bytes in b, g, r, a order. */
#ifndef VKR_H
#define VKR_H
#include <stdint.h>

typedef struct { float pos[3]; float normal[3]; uint8_t bgra[4]; float uv[2]; } vkr_vertex;

enum {
    VKR_LIT = 1,          /* light the vertex from normal, material and the draw's light set; a zero normal
                           * takes no light from any direction, only the ambient light */
    VKR_TEXTURED = 2,     /* multiply by the texture */
    VKR_ALPHATEST = 4,    /* drop pixels whose alpha is not above alpha_ref */
    VKR_BLEND_ALPHA = 8,
    VKR_BLEND_ADD = 16,
    VKR_NO_ZTEST = 32,
    VKR_NO_ZWRITE = 64,
    VKR_CULL_CW = 128,    /* drop triangles that are clockwise on screen */
    VKR_CULL_CCW = 256,
    VKR_CLAMP_U = 512,
    VKR_CLAMP_V = 1024,
    VKR_PLANT = 16384,    /* a palm or tree: sways in the wind (modern mode); plant_foot and plant_height say where it stands and how tall it is */
    VKR_LINES = 4096,     /* the indices are pairs: line segments one pixel wide (the game's sparks) */
    VKR_FOG = 2048,       /* fade to the frame's fog colour with distance */
    VKR_VERTEX_DIFFUSE = 8192, /* with VKR_LIT: the vertex colour takes the place of the material's diffuse colour */
};

/* What a draw belongs to, where the source of the frame knows it. */
enum {
    VKR_KIND_UNKNOWN,
    VKR_KIND_SKY,
    VKR_KIND_WORLD,      /* ground and buildings of the city */
    VKR_KIND_STATIC,     /* an object that stands still */
    VKR_KIND_VEHICLE,
    VKR_KIND_PEDESTRIAN,
    VKR_KIND_PROP,       /* an object that can be knocked over */
    VKR_KIND_MOVING,     /* a moving object of no known class */
    VKR_KIND_SHADOW,     /* the game's own flat shadow of an object */
    VKR_KIND_GLOW,       /* the glow of a lamp or light */
    VKR_KIND_EFFECT,     /* particles and other transparent effects */
    VKR_KIND_COUNT
};

typedef struct {
    uint32_t first_index, index_count; /* into the frame's index list; triangles, or line segments with VKR_LINES */
    uint32_t texture;                  /* from vkr_texture_set, 0 = none */
    uint32_t flags;
    float world[16];
    float plant_foot, plant_height; /* a plant (VKR_PLANT): the height of its foot in its own coordinates, and how tall it is */
    float diffuse[4], ambient[3], alpha_ref, emissive[3];
    /* Depth range this draw is mapped into (0..1 = the whole range). The game layers things
     * that lie on other surfaces by giving them a slightly nearer range. */
    float depth_min, depth_max;
    uint32_t layer;                    /* 0, or 1..3: lies in the plane of something drawn before and must cover it */
    uint32_t pass;                     /* index into the frame's passes; never decreases from draw to draw */
    uint32_t lights;                   /* with VKR_LIT: index into the frame's light sets */
    uint32_t kind;                     /* VKR_KIND_ */
    uint32_t object;                   /* the same number for every draw of one object, 0 = none or not known */
    uint32_t block;                    /* the city (VKR_KIND_WORLD): the game's block (room) the piece belongs to, 0 = none or not known (research 94) */
    uint32_t detail;                   /* with block: the version the game drew the block in, 0 coarsest .. 3 finest */
    uint32_t material;                 /* VKR_MAT_: what the surface is made of, where that is known */
    float bound[4];                    /* a sphere around it in the world: centre, radius; radius < 0 = not known (never left out of a view) */
    uint32_t prev;                     /* 0, or 1 + an index into the frame's prev_worlds: it moved, and that is where it stood in the last frame */
} vkr_draw;

enum { VKR_MAT_NONE, VKR_MAT_WATER, VKR_MAT_LACQUER /* a detailed car: the player's class */, VKR_MAT_GLASS /* a see-through pane of a building */, VKR_MAT_GROUND /* road, pavement, grass */, VKR_MAT_PLANT /* tree: trunk and leaves */, VKR_MAT_PALM /* palm: the same, its trunk has rings */,
       VKR_MAT_METAL /* bare or galvanized metal: poles, rails (enhanced option Materials, research 89) */, VKR_MAT_PAINTED /* painted street furniture and signs (the same) */,
       VKR_MAT_EARTH /* unpaved ground: mud, dirt, gravel; ground without road paint (research 109) */ };

typedef struct { float dir[3], color[3]; } vkr_light; /* directional; dir = the way the light travels */

/* A light at a place in the scene: a street lamp, a headlight. Modern mode only. */
#define VKR_MAX_LOCAL_LIGHTS 80 /* the frame's own lights are chosen up to 64; the rest is room for lights going out (research 91). modern.frag's Local block has the same size (static test) */
typedef struct {
    float pos[3], range;   /* nothing of it beyond this distance */
    float color[3], size;  /* linear light, 1 = shows a white surface as white; size: the distance at which it is down to half */
    float dir[3], cone;    /* the way it shines; cone = cosine of half its opening angle, -1 = all round */
    float soft;            /* 0..1: how much a surface it meets at a flat angle still takes (a low lamp over rough ground: 1) */
    float edge;            /* 0..1: how much of the cone its side fades over, from the cone's angle towards straight ahead (0: 0.4, as at first) */
} vkr_local_light;

/* The lights one draw is lit by. The game changes them within a frame: sunlight for most
 * things, only ambient light of some strength for others. */
#define VKR_MAX_LIGHTSETS 64
typedef struct { float ambient[3]; int nlights; vkr_light lights[4]; } vkr_lightset;

/* One camera drawing into one rectangle of the picture. A frame has one for the ordinary
 * view and more when the game shows several views at once (the map under the road view);
 * a renderer with two eyes would have one per eye. */
#define VKR_MAX_PASSES 16
typedef struct {
    float view[16], proj[16];
    float x, y, w, h;                       /* rectangle as fractions of the picture, y down */
    float fog_color[3], fog_start, fog_end; /* linear, by distance along the view direction */
    int clear_depth;                        /* forget the depth of what was drawn there before */
    int clear_color; float color[3];        /* fill the rectangle first */
    float prev_view[16], prev_proj[16];     /* with the frame's `motion`: this view's camera in the last frame */
    int prev_valid;                         /* 0: not known (a new view, a cut): nothing in it is taken to have a past */
} vkr_pass;

typedef struct {
    const vkr_pass *passes; uint32_t npasses;
    const vkr_lightset *lightsets; uint32_t nlightsets;
    const vkr_vertex *verts; uint32_t nverts;
    const uint32_t *indices; uint32_t nindices;
    const vkr_draw *draws; uint32_t ndraws;
    /* 2D layer over the picture (HUD, menus): 8-bit r, g, b, a rows of the picture's size,
     * alpha 0 = see-through. Only the listed row ranges hold content and are drawn. */
    const uint8_t *overlay; int overlay_w, overlay_h;
    int show_kinds;                    /* debugging: tint every draw by its kind */
    /* Modern mode: linear light, headroom above white, a tone curve at the end. Off = the
     * original look, display values as the game made them. */
    int modern;
    float exposure;                    /* 1 = as made */
    float glow_gain;                   /* strength of additive draws (glows) in linear light */
    /* Modern mode: shadows cast by the sun, from a depth picture of the scene as the sun
     * sees it. Where they reach, and as far as they are strong, the draws of kind
     * VKR_KIND_SHADOW (the game's own flat ones) fade out. Needs the kinds: without them none are drawn. */
    float sun_dir[3];                  /* the way sunlight travels */
    float shadow_strength;             /* 0 = no sun shadows, 1 = full */
    float shadow_distance;             /* how far from the camera they reach, in the scene's units */
    /* Modern mode: ambient occlusion, worked out from the finished scene's depth. */
    float ao_strength;                 /* 0 = none, 1 = full */
    float ao_radius;                   /* how near something must be to shut a surface in, in the scene's units */
    float ao_distance;                 /* how far from the camera it reaches */
    int ao_show;                       /* test view: the occlusion alone, in grey */
    /* Modern mode: reflections of what is on screen, on car paint and glass (kind
     * VKR_KIND_VEHICLE) and on wet ground. */
    float reflections;                 /* 0 = none, 1 = full */
    float wetness;                     /* 0 = dry, 1 = raining: ground that faces up mirrors */
    float rain_rings;                  /* 0 = none, 1 = full: the rings of rain drops on puddles and water */
    int render_w, render_h;            /* the size the picture is worked out at; 0, or the window's size: at the window's size.
                                        * Otherwise: worked out at this size and copied into the window at the end, larger or smaller */
    int present[4];                    /* where in the window that copy goes: left, top, right, bottom (the rest is black);
                                        * all 0: the whole window (research 106: a race size of another shape keeps its shape) */
    float ground_detail;               /* 0 = none, 1 = full: fine grain on roads, pavements and grass, made up by the shader */
    float joints;                      /* metres: how deep the joints between pavement slabs are; 0 = flat */
    float tyre_wear;                   /* 0 = none, 1 = full: the lanes' wheel tracks on asphalt */
    float puddles;                     /* 0 = anywhere as before, 1 = rain water gathers in wheel tracks, joints and along kerbs */
    float grass_depth;                 /* 0 = none, 1 = full: grass blades with height near the camera */
    float wind;                        /* 0 = still, 1 = full: palms and trees sway */
    float plant_detail;                /* 0 = none, 1 = full: made-up detail on trunks and fronds */
    float relief;                      /* metres: how far the windows the maps mark sit back in the wall (the picture is shifted by the angle of view); 0 = flat */
    float detail;                      /* 0 = none, 1 = full: what the textures' surface-detail maps add (glass mirrors, relief takes light) */
    int refl_show;                     /* test view: the reflections alone */
    uint32_t city;                     /* changes when another city is loaded: what was kept of the old one is dropped */
    int keep_casters;                  /* still draw into the shadow map what the game drew earlier and leaves out now */
    float time;                        /* seconds, running on: for what moves by itself (water) */
    /* Modern mode: lights at places (lamps). They light what is near them, on top of the
     * game's own lighting; no shadows of their own. */
    const vkr_local_light *local_lights; uint32_t nlocal_lights; /* at most VKR_MAX_LOCAL_LIGHTS are used */
    float local_strength;              /* 0 = none, 1 = as given */
    int hide_shine;                    /* leave out the game's own shine on vehicles (a fixed picture added over the
                                          body: additive draws of kind VKR_KIND_VEHICLE that write depth) */
    int overlay_nruns;
    struct { int y0, y1; } overlay_runs[32];
    /* Enhanced options (research 84 on; all 0 = off, today's modern look). */
    int motion;                        /* work out how far each pixel moved since the last frame (passes' prev_*, draws' prev) */
    const float (*prev_worlds)[16]; uint32_t nprev_worlds; /* where draws that moved stood in the last frame */
    int motion_show;                   /* test view: the motion as colour (red across, green up and down) */
    float taa;                         /* temporal smoothing (research 86): 0 = off, 1 = on; needs `motion` */
    float taa_sharpen;                 /* 0 = none, 1 = full: sharpening of the smoothed picture */
    /* the camera effects (research 87): 0 = off; each its own strength */
    float motion_blur;                 /* motion blur: the shutter, 1 = open for the whole frame; needs `motion` */
    float bloom;                       /* bloom: 1 = the default share of light spread around */
    float auto_exposure;               /* automatic exposure: 1 = the full way towards the target brightness (within limits) */
    /* the sky (research 88) and the fog (research 95): 0 = off */
    float sky;                         /* a physically based clear sky in the sky's coloured parts (kind VKR_KIND_SKY): 1 = all of them */
    float fog;                         /* the game's distance fog reshaped (src/vkr/fog.h): 1 = the default, clear longer, closing in at its end */
    float fog_low;                     /* with fog: the share of it that lies low (0..1): the hills clearer than the water */
    float volumetric;                  /* volumetric light in fog and rain (research 96, src/vkr/volume.h): 1 = the default strength; 0 = off */
    float volumetric_reach;            /* how far its lights' glows show, a multiple of the fog's end (research 102; 1 = up to it) */
    float flare;                       /* the lens flare (research 97, src/vkr/flare.h): 1 = the default strength; 0 = off */
    float sun_travel[3], sun_color[3]; /* the light the frame takes for the sun (the brightest travelling downward), whatever the
                                          shadows: the way it travels, its colour (display values); 0 0 0: none */
    int weather;                       /* 0 clear, 1 cloudy, 2 foggy, 3 raining, -1 not known */
    float materials;                   /* physical materials (research 89): 0 = off; 1 = the specular as the model gives it (MaterialShine) */
} vkr_frame;

typedef void (*vkr_log_fn)(const char *fmt, ...);

typedef struct {
    int msaa;       /* samples per pixel for edge smoothing: 1, 2, 4 or 8 */
    int anisotropy; /* texture filtering at flat angles: 1 (off) to 16 */
    int copy_to_window; /* the finished picture is always copied into the window's image, never drawn into it */
} vkr_options;

/* Start rendering into a window (Win32: HINSTANCE and HWND). Returns 0 on failure. */
int vkr_local_drawn(void); /* how many lights at places the last frame was drawn with */

int vkr_start(void *instance_handle, void *window_handle, const vkr_options *options, vkr_log_fn log);
/* What the device offers beyond today's needs (logged at start as "what this device offers"). */
enum { VKR_CAP_ACCEL_STRUCT = 1, VKR_CAP_RAY_QUERY = 2, VKR_CAP_RT_PIPELINE = 4, VKR_CAP_MULTI_DRAW = 8, VKR_CAP_FIRST_INSTANCE = 16,
       VKR_CAP_DRAW_PARAMS = 32, VKR_CAP_BINDLESS = 64 };
unsigned vkr_capabilities(void);
void vkr_stop(void);
/* Create (handle 0) or replace a texture from 8-bit r, g, b, a pixels. Returns its handle, 0 on failure. */
uint32_t vkr_texture_set(uint32_t handle, int width, int height, const uint8_t *rgba);
void vkr_texture_free(uint32_t handle);
void vkr_test_invalid(int on); /* test aid: one harmless invalid call, for the test that the validation layer listens */
void vkr_cull(int on); /* 1 (default): the shadow map and the reflection probe leave out draws that cannot show in them */
void vkr_test_refuse(int on); /* test aid: new 64x64 textures are refused */
void vkr_push_repeats(int on); /* 1: every draw's block is sent, also when it repeats the one before (as before research 77) */
void vkr_test_twice(int on);
void vkr_batch_city(int on); /* enhanced option: the city's pieces drawn in groups of one state each (research 83) */
void vkr_test_skip_city(int which); /* test aid: bits 1 main pass, 2 shadow map, 4 probe: draws of kind VKR_KIND_WORLD are left out there (the picture is wrong) */ /* test aid: each draw's data sent twice in the main pass */
void vkr_test_nan(int on); /* test aid: show pixels whose colour is NaN or infinite as magenta (modern look) */
void vkr_test_depth16(int on); /* test aid: a depth buffer of 16 bits, as the game asked for; call before the window is made */
void vkr_test_fail(int every); /* test aid: every n-th frame fails on purpose (0: never) */
/* The textures' graphics memory: blocks reserved, their size and what of it is in use (kB). */
void vkr_texture_memory(unsigned *blocks, unsigned *reserved_kb, unsigned *in_use_kb);
void vkr_texture_slots(unsigned *in_use, unsigned *all); /* the texture table: slots in use, of how many (a full table draws new textures white) */
/* Surface detail for a texture (modern mode): another texture of the same picture whose
 * red and green say which way the surface faces (128 = straight out), blue its height
 * (255 = the face, lower = set back) and alpha where it is glass. 0 = none. Only right
 * after vkr_texture_set made the texture (before the next vkr_render); returns 0 when it
 * is too late for that: free the texture and make it again. */
int vkr_texture_maps(uint32_t handle, uint32_t maps);
/* Draw and present one frame at the window's current size. Returns 0 if nothing was presented. */
/* The last frame's sun shadows, for the log: drawn or not, the view they were made for, the draws that cast. */
void vkr_shadow_info(int *on, int *view, int *casters);
void vkr_keep_info(int *pieces, int *verts, int *drawn, int *other); /* shadow casters kept from earlier frames; how many of them the last frame drew, and left out as another version of their block (research 94) */
int vkr_ao_drawn(void); /* the last frame had ambient occlusion */
int vkr_refl_drawn(void); /* the last frame had reflections */
int vkr_shine_hidden(void); /* draws of the game's shine left out of the last frame */
int vkr_env_drawn(void); /* the last frame had the sky map */
int vkr_motion_drawn(void); /* the last frame had motion vectors (research 84) */
int vkr_taa_drawn(void); /* the last frame was smoothed with the earlier ones (research 86) */
/* The camera effects the last frame had (research 87): bits of VKR_ENH_... */
enum { VKR_ENH_MOTION_BLUR = 1, VKR_ENH_BLOOM = 4, VKR_ENH_EXPOSURE = 8 };
unsigned vkr_enhanced_drawn(void);
/* Automatic exposure: the light meter's last reading and the eye's state (log2 of the scene's
 * luminance), and the factor the picture is multiplied by (1 = none). */
void vkr_exposure_info(float *measured, float *adapted, float *factor);
/* The sky and the fog in the road view of the last frame (research 88, 95): the model's share
 * in the sky's clear parts (0 = the sky off or not by day), the sun's disc (0 = none), the
 * fog's strength (0 = the game's fog as it is), its low share. */
void vkr_sky_info(float *sky, float *sun, float *fog, float *low);
void vkr_volume_info(float *sun, float *lights, float *fog_end, float *far_); /* volumetric light in the road view of the last frame (volume.h): how far the lights are followed (research 102); the sun's and the lights' factors (0 = none), the fog's end */
void vkr_flare_info(float *strength, float *u, float *v); /* the lens flare in the road view of the last frame (flare.h): its strength (0 = none), the sun's place on the picture */
/* The physical materials in the road view of the last frame (research 89): strength (0 = off),
 * the sun's share (daylight and weather), the sun's light for the specular (red, green, blue; linear). */
void vkr_material_info(float m[5]);
int vkr_render(const vkr_frame *frame, int width, int height);

#endif
