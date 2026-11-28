/* Part of module vkr (included by vkr.c, which holds what all parts share): night lights: street lamps, signals, headlights. */

/* ---- night lights: the street lamps ----
 * The game draws a glow at every lit lamp in view and lights nothing with it. The glows
 * tell where the lamps are. The game leaves out those behind the camera (seen: none of 43
 * to 45 lamp glows per frame lay behind it), and a lamp behind the car still lights the
 * road in front of it, so each lamp is kept once seen, until another city is loaded.
 * After the picture has stopped for a while (a race being loaded: it may be day next
 * time; a pause) they stay dark until the game draws a lamp's glow again.
 * A signal's amber uses the lamps' texture: an object that also shows red or green is a
 * signal, and its entries are left out. */
#define LAMP_SLOTS 8192
#define SIGNAL_SLOTS 1024
static struct { float pos[3]; uint32_t object; int used, white, round, knocked_told; } g_lamps[LAMP_SLOTS];
static float g_knocked_at[16][3]; static uint32_t g_nknocked_at, st_dropped, st_brakes; /* lamps of this frame knocked over: their lights dropped at once, not faded (research 103) */
static uint32_t st_lamps_room, st_lamps_chosen; static float st_lamp_cut; /* the last frame: places left for lamps, lamps lit, the distance where the list was cut (research 102) */
static uint32_t st_knocked_told; static uint32_t st_knocked; /* lamps near enough to light that were knocked over: dark (research 101), most in one frame */
static uint32_t g_nround, g_nround_model; /* lamps that shine all round: all, and of those told by their model (research 100) */
static uint32_t g_lamp_list[LAMP_SLOTS], g_nlamps;
static uint32_t g_signals[SIGNAL_SLOTS];
static vkr_local_light g_local[VKR_MAX_LOCAL_LIGHTS];
#define LIGHTS_CHOSEN 64 /* the frame's own lights, the nearest; the places above them are for lights going out (research 91) */
static uint32_t g_nlocal, g_nheads, st_head_cars, st_head_nobody, st_head_single, st_head_unseen;
/* The game lights its street lamps at night only; at dusk the cars drive with headlights
 * under unlit lamps (measured: evening, any weather: 6 to 12 beams, 0 lamps). The scene is
 * much brighter then, and beams of full strength washed walls out to white. */
static int g_lamps_lit; /* several lamp glows drawn in one frame since the picture last stopped */
static float g_dusk_beams = 0.35f; /* [vkr] DuskHeadlights: the beams' strength while the lamps are not lit */
static int g_night; /* a lamp's or a headlight's glow has been drawn since the picture last stopped: it is night */
static uint32_t st_night_asked;
static int g_headlights = 1; static float g_head_strength = 1.0f; /* [vkr] Headlights, HeadlightStrength */
static int g_siren_unseen = 1; /* [vkr] SirenBehind: light bars of cars that are not drawn (behind the camera) are read from the game */
static uint32_t st_siren_unseen; /* lamps of such bars made lights at once, at most, since the last statistics line */
static int g_soft_beams = 1; /* [vkr] SoftBeams: headlight beams with soft sides (research 80); 0 = the first shape, hard edges from beside the roof */
#include "../vkr/lightfade.h"
/* Lights fade in and out instead of popping (research 91; [vkr] LightFade, on): every light
 * of the frame passes a tracker that follows it from frame to frame (lightfade.h). */
static int g_light_fade = 1;
static lf_track g_lf_tracks[160]; /* (well above the 64 chosen plus those going out: a full tracker gives up one going out, and could take one not yet matched this frame) */ static lf_tracker g_lf; static int g_lf_ready; static LONGLONG g_lf_last_us;
static uint32_t st_lf_fading; /* lights fading in or out, at most in one frame since the last statistics line */
static float st_lf_first; /* the strongest a light was drawn in the frame it first appeared (r + g + b), since the last statistics line */
static float st_lf_left; /* the strongest light going out that got no place in the frame (r + g + b as it would be drawn), since the last statistics line */
static int g_traffic_unseen = 1; /* [vkr] TrafficBehind: headlights and tail lights of traffic cars that are not drawn (behind the camera) are read from the game */
#define MAX_TRAFFIC_READ 512
#define TRAFFIC_TAIL_VIEW 0xFFFEu /* the "view" of tail lights made for traffic not drawn (small_add tells views apart) */
static scene_traffic_car g_traffic[MAX_TRAFFIC_READ];
static int g_ntraffic; /* traffic cars in this frame that are not drawn and out of view (read at night only) */
static uint32_t st_traffic_cars, st_traffic_hidden, st_traffic_beams, st_traffic_tails; /* at most in one frame since the last statistics line: cars on the map, those not drawn though in view (hidden), beams and tail lights made for those not drawn and out of view */
static uint32_t st_head_twice; /* headlight glows left out because the lamp was already taken from another view */
static uint32_t st_strobe_beams, st_strobe_unseen; static float st_strobe; /* beams of police cars with strobing headlights since the last statistics line, and the strongest flash */
static int g_report_siren; /* [vkr] ReportSiren=n: for n frames, every headlight-texture glow within 12 m of the camera and the lights we make there (diagnostic) */
static float g_siren_strength = 1.0f; /* [vkr] SirenLights, percent: the light a police car's flashing lamps throw; 0 = none */
static float g_tail_strength = 0.3f; /* [vkr] TailLights, percent: how much red the cars' tail lights throw on what is near */
static int g_small_lights = 1; /* [vkr] SmallLights: signals and tail lights */
static float g_rain_rings = 0.25f; /* [vkr] RainRings: percent */
#define MAX_HEAD_CARS 96
#define MAX_HEADLIGHTS 16
#define HEADLIGHT_REACH 160.0f /* cars farther from the camera than this get no beam */
static unsigned int g_lamp_city;
static LONGLONG g_lamp_seen_us;

static int is_signal(uint32_t object)
{
    uint32_t h = (object * 2654435761u) >> 22, n;
    for (n = 0; n < SIGNAL_SLOTS && g_signals[(h + n) & (SIGNAL_SLOTS - 1)]; n++)
        if (g_signals[(h + n) & (SIGNAL_SLOTS - 1)] == object) return 1;
    return 0;
}

static void note_signal(uint32_t object)
{
    uint32_t h = (object * 2654435761u) >> 22, n;
    if (!object) return;
    for (n = 0; n < SIGNAL_SLOTS - 1; n++) {
        uint32_t *e = &g_signals[(h + n) & (SIGNAL_SLOTS - 1)];
        if (*e == object) return;
        if (!*e) { *e = object; return; }
    }
}

static void note_lamp(const float *pos, uint32_t object, int white)
{
    /* the same lamp is found again by its place (half a metre); a new one is added */
    uint32_t i;
    for (i = 0; i < g_nlamps; i++)
        if (fabsf(g_lamps[i].pos[0] - pos[0]) < 0.5f && fabsf(g_lamps[i].pos[2] - pos[2]) < 0.5f && fabsf(g_lamps[i].pos[1] - pos[1]) < 0.5f) return;
    if (g_nlamps >= LAMP_SLOTS) {
        static int said;
        if (!said) { said = 1; log_printf("vkr: night lights: the list of lamps is full (%d): lamps met from now on stay dark", LAMP_SLOTS); }
        return;
    }
    memcpy(g_lamps[g_nlamps].pos, pos, 12); g_lamps[g_nlamps].object = object; g_lamps[g_nlamps].used = 1; g_lamps[g_nlamps].white = white;
    {   /* A lantern or a head on an arm? The lamp's post is drawn under the same object
         * number: a glow straight above where the post stands is a lantern and shines all
         * round (Chinatown: 4.3 m up); one out to the side hangs from an arm and shines down. */
        uint32_t j;
        g_lamps[g_nlamps].round = 0;
        for (j = 0; j < f_ndraws && object; j++) {
            const vkr_draw *d = &f_draws[j];
            float dx, dz;
            if (d->object != object || d->kind == VKR_KIND_GLOW) continue;
            dx = pos[0] - d->world[12]; dz = pos[2] - d->world[14];
            if (dx * dx + dz * dz < 0.6f * 0.6f && pos[1] - d->world[13] > 1.0f && pos[1] - d->world[13] < 6.0f) { g_lamps[g_nlamps].round = 1; g_nround++; }
            break;
        }
        {   /* a point light by its model: the bridge's cable lights, the lanterns (lampmodels.h, research 100) */
            char model[48];
            if (scene_model_name(object, model, sizeof(model)) && lamp_model_round(model)) {
                if (!g_lamps[g_nlamps].round) g_nround++;
                g_lamps[g_nlamps].round = 1; g_nround_model++;
            }
        }
    }
    g_lamp_list[g_nlamps] = g_nlamps; g_nlamps++;
    return;
}

/* The middle of one square (six indices from `first`) of a draw, in the world. */
static void square_middle(const vkr_draw *d, uint32_t first, uint32_t count, float *c)
{
    const float *m = d->world;
    uint32_t j;
    c[0] = c[1] = c[2] = 0.0f;
    for (j = 0; j < count; j++) {
        const vkr_vertex *v = &f_verts[f_idx[d->first_index + first + j]];
        c[0] += v->pos[0] * m[0] + v->pos[1] * m[4] + v->pos[2] * m[8] + m[12];
        c[1] += v->pos[0] * m[1] + v->pos[1] * m[5] + v->pos[2] * m[9] + m[13];
        c[2] += v->pos[0] * m[2] + v->pos[1] * m[6] + v->pos[2] * m[10] + m[14];
    }
    c[0] /= (float)count; c[1] /= (float)count; c[2] /= (float)count;
}

/* Something of a vehicle is drawn under this object number in the frame. */
static int is_vehicle(uint32_t object)
{
    uint32_t i;
    for (i = 0; i < f_ndraws; i++) if (f_draws[i].object == object && f_draws[i].kind == VKR_KIND_VEHICLE) return 1;
    return 0;
}

/* A glow's colour (the mean of its first square's corners, 0..255) and its size: the
 * largest distance of a corner from the square's middle, in the world. */
static void square_look(const vkr_draw *d, uint32_t first, const float *mid, float *rgb, float *size)
{
    const float *m = d->world;
    uint32_t j;
    rgb[0] = rgb[1] = rgb[2] = 0.0f; *size = 0.0f;
    for (j = 0; j < 6; j++) {
        const vkr_vertex *v = &f_verts[f_idx[d->first_index + first + j]];
        float x = v->pos[0] * m[0] + v->pos[1] * m[4] + v->pos[2] * m[8] + m[12] - mid[0], y = v->pos[0] * m[1] + v->pos[1] * m[5] + v->pos[2] * m[9] + m[13] - mid[1],
              z = v->pos[0] * m[2] + v->pos[1] * m[6] + v->pos[2] * m[10] + m[14] - mid[2], r = sqrtf(x * x + y * y + z * z);
        if (r > *size) *size = r;
        rgb[0] += (float)v->bgra[2] / 6.0f; rgb[1] += (float)v->bgra[1] / 6.0f; rgb[2] += (float)v->bgra[0] / 6.0f;
    }
}

/* Is this headlight-texture glow a lamp of a police car's light bar (research 68)? */
static int siren_of(const vkr_draw *d, float *mid, float *pulse)
{
    float rgb[3], size;
    int which;
    square_middle(d, 0, 6, mid);
    square_look(d, 0, mid, rgb, &size);
    which = siren_colour(rgb[0], rgb[1], rgb[2]);
    if (pulse) *pulse = siren_pulse(size);
    return which;
}

#define SMALL_LIGHT_REACH 90.0f
static small_light g_small[MAX_SMALL_LIGHTS + 1];
static uint32_t g_nsmall, st_small, st_siren, st_small_twice;
static uint32_t g_small_view; /* the view of the glow in hand */
static void note_small(const float *pos, const float *cam, float r, float g, float b, float range, int siren)
{
    uint32_t before = g_nsmall, j;
    if (!small_add(g_small, &g_nsmall, SMALL_LIGHT_REACH, pos, cam, r, g, b, range, siren, g_small_view) && before == g_nsmall)
        for (j = 0; j < g_nsmall; j++) if (g_small[j].view != g_small_view && same_place(g_small[j].pos, pos)) { st_small_twice++; break; }
}

/* How strong a light bar's lamps are by the hour: against daylight they are faint, at dusk in between (set by eye, research 68, 70). */
static float siren_by_hour(void) { return g_lamps_lit ? 0.5f : g_night ? 0.12f : 0.025f; }

/* The headlamps of police cars of the player's class, turned with the siren by the game's
 * own rule while the game does not turn them (it does so only while it draws the car):
 * each car's two angles, kept by its number (research 78). */
static struct { unsigned int object; float a[2]; } g_turn[8];
static float g_frame_seconds; /* the game's, as last read */
static void turn_headlamps(const scene_car *sc, int n)
{
    float rate[2] = { *(const float *)GAME_SIREN_TURN_A, *(const float *)GAME_SIREN_TURN_B }, dt = 0.0f; /* (the exe's own constants) */
    int q, k;
    if (!(fabsf(rate[0]) > 1.0f && fabsf(rate[0]) < 1000.0f) || !(fabsf(rate[1]) > 1.0f && fabsf(rate[1]) < 1000.0f)) { rate[0] = SIREN_TURN; rate[1] = -SIREN_TURN; }
    if (!mem_read(&dt, (const void *)GAME_FRAME_SECONDS, 4) || !(dt >= 0.0f && dt <= 0.25f)) dt = 0.0f;
    g_frame_seconds = dt;
    for (q = 0; q < n; q++) {
        for (k = 0; k < 8 && g_turn[k].object != sc[q].object; k++) ;
        if (k == 8) { for (k = 0; k < 8 && g_turn[k].object; k++) ; if (k == 8) k = q & 7; g_turn[k].object = sc[q].object; g_turn[k].a[0] = g_turn[k].a[1] = 0.0f; }
        if (!sc[q].siren) { g_turn[k].a[0] = g_turn[k].a[1] = 0.0f; continue; } /* off: both ahead */
        g_turn[k].a[0] = fmodf(g_turn[k].a[0] + rate[0] * dt, 6.2831853f);
        g_turn[k].a[1] = fmodf(g_turn[k].a[1] + rate[1] * dt, 6.2831853f);
    }
}
static const float *headlamp_angles(unsigned int object)
{
    static const float none[2] = { 0.0f, 0.0f };
    int k;
    for (k = 0; k < 8; k++) if (g_turn[k].object == object) return g_turn[k].a;
    return none;
}

static void fade_lights(LONGLONG now, uint32_t heads, uint32_t smalls);
static void collect_lights(void)
{
    uint32_t i, k, main_pass = 0, ncand = 0, single_lamps = 0, nsiren = 0;
    int reported = 0;
    static int siren_seen;
    float cam[3], cut = 1e30f;
    struct { float d; uint32_t at; } near_[LIGHTS_CHOSEN + 1];
    LONGLONG now = now_us();
    unsigned int city = scene_level_stamp();
    g_nlocal = 0;
    if (city != g_lamp_city) {
        if (g_nlamps) log_printf("vkr: night lights: %lu lamps forgotten (another city)", (unsigned long)g_nlamps);
        memset(g_lamps, 0, sizeof(g_lamps)); memset(g_signals, 0, sizeof(g_signals)); g_nlamps = 0; g_nround = 0; g_nround_model = 0;
        g_night = g_lamps_lit = 0; scene_forget_cars();
        g_lamp_city = city;
    } else if (now - g_lamp_seen_us > 1500000 && g_night) {
        g_night = g_lamps_lit = 0; /* it may be day now: dark until a lamp's or a headlight's glow is drawn again */
        st_night_asked++;
    }
    g_lamp_seen_us = now;
    if (!g_modern || g_plain || !g_lights) return;
    for (i = 0; i < f_nglows; i++) /* the signals first, so that one showing amber and red in the same frame is known */
        if ((f_glows[i].cls == GLOW_SIGNAL || f_glows[i].cls == GLOW_SIG_RED || f_glows[i].cls == GLOW_SIG_GRN) && f_glows[i].draw < f_ndraws && f_draws[f_glows[i].draw].kind == VKR_KIND_GLOW)
            note_signal(f_draws[f_glows[i].draw].object);
    for (i = 0; i < f_nglows; i++) {
        const vkr_draw *d;
        int white = f_glows[i].cls == GLOW_LAMP_WHITE;
        if (f_glows[i].draw >= f_ndraws) continue;
        d = &f_draws[f_glows[i].draw];
        if (d->kind != VKR_KIND_GLOW) continue;
        if ((f_glows[i].cls != GLOW_LAMP && !white) || is_signal(d->object)) continue;
        if (white && (!d->object || is_vehicle(d->object))) continue; /* (the white glow is also a car's: only what stands still is a lamp) */
        for (k = 0; k + 6 <= d->index_count; k += 6) { /* one square per lamp; a draw may hold several */
            float c[3];
            square_middle(d, k, 6, c);
            note_lamp(c, d->object, white);
            if (d->index_count == 6) single_lamps++;
        }
    }
    /* Night is told by the glows the game draws only then: headlights (below), or several
     * lamps in one frame (a signal's amber, drawn by day as well, comes two to a draw). */
    if (single_lamps >= 4) g_night = g_lamps_lit = 1;
    {   /* the road view, as the renderer picks it: the one with the most draws that does not look straight down (the map does) */
        uint32_t per[VKR_MAX_PASSES], most = 0;
        memset(per, 0, sizeof(per));
        for (i = 0; i < f_ndraws; i++) if (f_draws[i].pass < VKR_MAX_PASSES) per[f_draws[i].pass]++;
        for (i = 0; i < f_npasses; i++) if (per[i] > most && fabsf(f_passes[i].view[6]) < 0.95f) { most = per[i]; main_pass = i; }
    }
    {
        const float *m = f_passes[main_pass < f_npasses ? main_pass : 0].view;
        for (k = 0; k < 3; k++) cam[k] = -(m[12] * m[k * 4] + m[13] * m[k * 4 + 1] + m[14] * m[k * 4 + 2]);
    }
    /* the traffic cars on the map, drawn or not (research 78): at night, when their lamps are lit */
    g_ntraffic = g_night && g_traffic_unseen && (g_headlights || g_small_lights) ? scene_traffic_cars(g_traffic, MAX_TRAFFIC_READ) : 0;
    if ((uint32_t)g_ntraffic > st_traffic_cars) st_traffic_cars = (uint32_t)g_ntraffic;
    {   /* kept: those not drawn because they are out of the camera's view (behind it, beside
         * it). One not drawn although in view is hidden behind a building: no light through the walls. */
        const vkr_pass *mp = &f_passes[main_pass < f_npasses ? main_pass : 0];
        int q, kept = 0;
        uint32_t hidden = 0;
        for (q = 0; q < g_ntraffic; q++) {
            if (g_traffic[q].drawn) continue;
            if (in_view(mp->view, mp->proj, &g_traffic[q].placement[9])) { hidden++; continue; }
            g_traffic[kept++] = g_traffic[q];
        }
        g_ntraffic = kept;
        if (hidden > st_traffic_hidden) st_traffic_hidden = hidden;
    }
    /* Headlights: the game draws a glow at each of a car's two lamps (a square that shrinks
     * to nothing seen from behind, but is drawn). One beam per car, from between them,
     * along the line from the middle of the car's body (drawn under the same object
     * number) to the lamps. The nearest cars only. */
    g_nheads = 0;
    if (g_headlights) {
        struct { uint32_t object; float lamp[2][3]; int n; float body[3]; int nbody; float pulse[2]; /* each lamp's glow, as siren_pulse */ } cars[MAX_HEAD_CARS];
        struct { float d; float pos[3], dir[3]; float strobe; /* a police car with its siren on: how far its headlights' flash is at this moment (0..1); -1 = an ordinary beam */ } best[MAX_HEADLIGHTS];
        uint32_t ncars = 0, nbest = 0, c, sirens[8], nsir = 0;
        for (i = 0; i < f_nglows; i++) {
            const vkr_draw *d;
            const float *m;
            float p[3] = { 0, 0, 0 };
            uint32_t j;
            if (f_glows[i].cls != GLOW_HEAD || f_glows[i].draw >= f_ndraws) continue;
            d = &f_draws[f_glows[i].draw];
            if (d->kind != VKR_KIND_GLOW || !d->object || d->index_count < 6) continue;
            { float mid[3]; if (siren_of(d, mid, NULL)) { /* a light bar's lamp, not a headlight */
                uint32_t q; for (q = 0; q < nsir && sirens[q] != d->object; q++) ;
                if (q == nsir && nsir < 8) sirens[nsir++] = d->object;
                continue; } }
            m = d->world;
            for (j = 0; j < 6; j++) {
                const vkr_vertex *v = &f_verts[f_idx[d->first_index + j]];
                p[0] += v->pos[0] * m[0] + v->pos[1] * m[4] + v->pos[2] * m[8] + m[12];
                p[1] += v->pos[0] * m[1] + v->pos[1] * m[5] + v->pos[2] * m[9] + m[13];
                p[2] += v->pos[0] * m[2] + v->pos[1] * m[6] + v->pos[2] * m[10] + m[14];
            }
            for (c = 0; c < ncars && cars[c].object != d->object; c++) ;
            if (c == ncars) { if (ncars == MAX_HEAD_CARS) continue; memset(&cars[c], 0, sizeof(cars[c])); cars[c].object = d->object; ncars++; }
            p[0] /= 6.0f; p[1] /= 6.0f; p[2] /= 6.0f;
            /* a lamp the mirror's view shows as well comes twice (research 71): the first glow stands */
            if ((cars[c].n >= 1 && same_place(cars[c].lamp[0], p)) || (cars[c].n >= 2 && same_place(cars[c].lamp[1], p))) { st_head_twice++; continue; }
            if (cars[c].n < 2) {
                float rgb[3], size;
                memcpy(cars[c].lamp[cars[c].n], p, 12);
                square_look(d, 0, p, rgb, &size);
                cars[c].pulse[cars[c].n] = siren_pulse(size);
            }
            cars[c].n++;
        }
        /* where each of those cars is: the mean of where its parts are drawn (body, wheels) */
        for (i = 0; i < f_ndraws && ncars; i++) {
            const vkr_draw *d = &f_draws[i];
            if (d->kind != VKR_KIND_VEHICLE || !d->object) continue;
            for (c = 0; c < ncars && cars[c].object != d->object; c++) ;
            if (c == ncars) continue;
            cars[c].body[0] += d->world[12]; cars[c].body[1] += d->world[13]; cars[c].body[2] += d->world[14]; cars[c].nbody++;
        }
        st_head_cars = ncars; st_head_nobody = st_head_single = 0;
        for (c = 0; c < ncars; c++) {
            float mid[3], ax, az, fx, fz, len, dist;
            uint32_t j;
            if (!cars[c].nbody) { st_head_nobody++; continue; }
            if (cars[c].n < 2) { st_head_single++; continue; }
            /* the beam runs across the line between the two lamps, away from the car's middle */
            for (k = 0; k < 3; k++) mid[k] = (cars[c].lamp[0][k] + cars[c].lamp[1][k]) * 0.5f;
            ax = cars[c].lamp[1][0] - cars[c].lamp[0][0]; az = cars[c].lamp[1][2] - cars[c].lamp[0][2];
            len = sqrtf(ax * ax + az * az);
            if (len < 0.2f || len > 4.0f) { st_head_single++; continue; }
            fx = -az / len; fz = ax / len;
            if (fx * (mid[0] - cars[c].body[0] / (float)cars[c].nbody) + fz * (mid[2] - cars[c].body[2] / (float)cars[c].nbody) < 0.0f) { fx = -fx; fz = -fz; }
            dist = sqrtf((mid[0] - cam[0]) * (mid[0] - cam[0]) + (mid[1] - cam[1]) * (mid[1] - cam[1]) + (mid[2] - cam[2]) * (mid[2] - cam[2]));
            if (dist > HEADLIGHT_REACH || (nbest == MAX_HEADLIGHTS && dist >= best[nbest - 1].d)) continue;
            j = nbest < MAX_HEADLIGHTS ? nbest++ : nbest - 1;
            for (; j > 0 && best[j - 1].d > dist; j--) best[j] = best[j - 1];
            best[j].d = dist; memcpy(best[j].pos, mid, 12); best[j].dir[0] = fx; best[j].dir[1] = -0.10f; best[j].dir[2] = fz;
            { uint32_t q; for (q = 0; q < nsir && sirens[q] != cars[c].object; q++) ; best[j].strobe = q < nsir ? 0.5f * (cars[c].pulse[0] + cars[c].pulse[1]) : -1.0f; } /* each lamp gives half the beam: a car of the game's flashes them in turn, the player's together */
        }
        /* Cars of the player's class that are not drawn now (the player's own, seen from its
         * bumper; one behind the camera): their beams from where the game has them, while
         * it is night (headlight glows have been seen since the race was loaded). */
        /* a police car flashes its headlights with its siren, by day as well: those say nothing about the hour */
        { uint32_t q, plain = 0; for (c = 0; c < ncars; c++) { for (q = 0; q < nsir && sirens[q] != cars[c].object; q++) ; if (q == nsir) plain++; }
          if (plain) g_night = 1; }
        st_head_unseen = 0;
        {
            scene_car sc[8];
            int np = scene_car_states(sc, 8), q;
            uint32_t from_traffic = 0;
            turn_headlamps(sc, np);
            /* then the traffic cars not drawn (research 78): drawn ones have their beams from their glows */
            for (q = 0; q < np + g_ntraffic; q++) {
                float mid[3], dir[3], dist, strobe = -1.0f;
                uint32_t j;
                int have = 0, traffic = q >= np;
                if (!traffic && !g_night && !(sc[q].siren && g_siren_unseen)) continue; /* by day only a police car's flashing headlights */
                if (traffic ? g_traffic[q - np].drawn || !car_lamp(g_traffic[q - np].placement, TRAFFIC_LAMP_AHEAD, TRAFFIC_LAMP_UP, mid, dir)
                            : !car_lamp(sc[q].placement, 1.8f, 0.6f, mid, dir)) continue; /* drawn, or standing on its nose */
                if (!traffic && sc[q].siren && g_siren_unseen) { /* its headlights turn with the siren as a drawn one's (research 78) */
                    float to[3] = { cam[0] - mid[0], cam[1] - mid[1], cam[2] - mid[2] };
                    strobe = siren_headlamps(dir[0], dir[2], headlamp_angles(sc[q].object), sc[q].head_exponent, to);
                }
                if (traffic && !beam_in_view(f_passes[main_pass < f_npasses ? main_pass : 0].view, f_passes[main_pass < f_npasses ? main_pass : 0].proj, mid, dir)) continue; /* its beam lights nothing in the picture */
                for (j = 0; j < nbest; j++)
                    if (fabsf(best[j].pos[0] - mid[0]) < 3.5f && fabsf(best[j].pos[1] - mid[1]) < 3.5f && fabsf(best[j].pos[2] - mid[2]) < 3.5f) have = 1;
                if (have) continue; /* drawn: its beam is there already */
                dist = sqrtf((mid[0] - cam[0]) * (mid[0] - cam[0]) + (mid[1] - cam[1]) * (mid[1] - cam[1]) + (mid[2] - cam[2]) * (mid[2] - cam[2]));
                if (dist > HEADLIGHT_REACH || (nbest == MAX_HEADLIGHTS && dist >= best[nbest - 1].d)) continue;
                if (traffic && nbest == MAX_HEADLIGHTS && best[nbest - 1].strobe != -2.0f) continue; /* it never pushes out the beam of a car drawn (or of the player's class) */
                j = nbest < MAX_HEADLIGHTS ? nbest++ : nbest - 1;
                for (; j > 0 && best[j - 1].d > dist; j--) best[j] = best[j - 1];
                best[j].d = dist; memcpy(best[j].pos, mid, 12); memcpy(best[j].dir, dir, 12); best[j].strobe = traffic ? -2.0f : strobe;
                st_head_unseen++;
                if (strobe >= 0.0f) { st_strobe_unseen++; if (g_report_siren > 0) reported = 1; } /* (ReportSiren: the lights near the camera of this frame are listed) */
            }
            for (c = 0; c < nbest; c++) if (best[c].strobe == -2.0f) { best[c].strobe = -1.0f; from_traffic++; } /* (marked to be counted: a later car may have pushed one out) */
            if (from_traffic > st_traffic_beams) st_traffic_beams = from_traffic;
        }
        for (i = 0; i < nbest; i++) {
            vkr_local_light *l = &g_local[g_nlocal++]; memset(l, 0, sizeof(*l));
            float fade = (HEADLIGHT_REACH - best[i].d) / (0.25f * HEADLIGHT_REACH), n = sqrtf(1.0f + 0.10f * 0.10f);
            if (fade > 1.0f) fade = 1.0f;
            l->dir[0] = best[i].dir[0] / n; l->dir[1] = best[i].dir[1] / n; l->dir[2] = best[i].dir[2] / n;
            l->pos[0] = best[i].pos[0] + l->dir[0] * 0.3f; l->pos[1] = best[i].pos[1]; l->pos[2] = best[i].pos[2] + l->dir[2] * 0.3f;
            l->range = 80.0f; l->size = 20.0f; l->soft = 1.0f;
            headlight_cone(g_soft_beams, &l->cone, &l->edge); /* (carlamps.h) */
            if (best[i].strobe >= 0.0f) { /* a police car's strobing headlights (research 70) */
                fade *= g_head_strength * siren_beam(best[i].strobe, g_night) * (g_lamps_lit || !g_night ? 1.0f : g_dusk_beams);
                if (best[i].strobe > st_strobe) st_strobe = best[i].strobe;
                st_strobe_beams++;
            } else
            fade *= g_head_strength * (g_lamps_lit ? 1.0f : g_dusk_beams);
            l->color[0] = 16.0f * fade; l->color[1] = 15.2f * fade; l->color[2] = 13.4f * fade; /* brightness set by eye (research 50) */
        }
        g_nheads = nbest;
    }
    /* Small coloured lights: each lit head of a signal (red, green, its amber), and each
     * car's tail lights (one light for the pair). The nearest dozen. */
    g_nsmall = 0; nsiren = 0;
    if (g_small_lights) {
        for (i = 0; i < f_nglows; i++) {
            const vkr_draw *d;
            float c[3];
            int cls = f_glows[i].cls;
            if (f_glows[i].draw >= f_ndraws) continue;
            d = &f_draws[f_glows[i].draw];
            if (d->kind != VKR_KIND_GLOW || d->index_count < 6) continue;
            g_small_view = d->pass;
            if (cls == GLOW_HEAD) {
                /* the lamps of a police car's light bar flash by day as well */
                float pulse, s;
                int which = siren_of(d, c, &pulse);
                if (which) siren_seen = 1; /* the report starts with the first lamp of a light bar */
                if (g_report_siren > 0 && siren_seen && (c[0] - cam[0]) * (c[0] - cam[0]) + (c[2] - cam[2]) * (c[2] - cam[2]) < 2500.0f) {
                    float rgb[3], size;
                    square_look(d, 0, c, rgb, &size);
                    log_printf("vkr: siren report, frame %lu: %s glow at %.2f %.2f %.2f, size %.2f, colour %.0f %.0f %.0f, view %lu of %lu, object %lu", (unsigned long)g_frame_no,
                               which == SIREN_RED ? "red" : which == SIREN_BLUE ? "blue" : "white", (double)c[0], (double)c[1], (double)c[2], (double)size, (double)rgb[0], (double)rgb[1], (double)rgb[2], (unsigned long)d->pass, (unsigned long)f_npasses, (unsigned long)d->object);
                    reported = 1;
                }
                /* against daylight the lamps are faint; at dusk in between (set by eye, research 68) */
                s = pulse * g_siren_strength * siren_by_hour();
                if (!which || s <= 0.0f) continue;
                if (which == SIREN_RED) note_small(c, cam, 14.0f * s, 0.6f * s, 0.5f * s, 30.0f, 1);
                else note_small(c, cam, 0.8f * s, 2.0f * s, 16.0f * s, 30.0f, 1);
                continue;
            }
            if (!g_night) continue;
            if (cls == GLOW_TAIL) { /* the game draws this glow while the car brakes: on and off at once, not faded (research 103) */
                square_middle(d, 0, d->index_count - d->index_count % 6, c); note_small(c, cam, 5.0f * g_tail_strength, 0.35f * g_tail_strength, 0.2f * g_tail_strength, 14.0f, 0);
                for (k = 0; k < g_nsmall; k++) if (g_small[k].view == g_small_view && !memcmp(g_small[k].pos, c, 12)) g_small[k].instant = 1;
                continue;
            }
            if (cls != GLOW_SIG_RED && cls != GLOW_SIG_GRN && !(cls == GLOW_LAMP && is_signal(d->object))) continue;
            for (k = 0; k + 6 <= d->index_count; k += 6) {
                square_middle(d, k, 6, c);
                if (cls == GLOW_SIG_RED) note_small(c, cam, 7.0f, 0.5f, 0.3f, 14.0f, 0);
                else if (cls == GLOW_SIG_GRN) note_small(c, cam, 0.5f, 6.0f, 2.2f, 14.0f, 0);
                else note_small(c, cam, 6.5f, 3.8f, 0.5f, 14.0f, 0);
            }
        }
        /* Tail lights of traffic cars that are not drawn now (research 78), as from their glows */
        if (g_night && g_ntraffic) {
            int q;
            g_small_view = TRAFFIC_TAIL_VIEW;
            for (q = 0; q < g_ntraffic; q++) {
                float c[3], dir[3];
                if (g_nsmall >= MAX_SMALL_LIGHTS) break; /* only into free places: they never push out a light of what is drawn */
                if (g_traffic[q].drawn || !car_lamp(g_traffic[q].placement, -TRAFFIC_LAMP_AHEAD, TRAFFIC_LAMP_UP, c, dir)) continue;
                small_add(g_small, &g_nsmall, SMALL_LIGHT_REACH, c, cam, 5.0f * g_tail_strength, 0.35f * g_tail_strength, 0.2f * g_tail_strength, 14.0f, 0, g_small_view);
            }
        }
        /* Light bars of cars that are not drawn now (behind the camera: the game draws
         * nothing there unless the mirror is up), read from the game (research 72). */
        if (g_siren_unseen) {
            scene_bar_lamp bl[4 * GAME_LIGHTBAR_MAX];
            int nb = scene_bar_lamps(bl, 4 * GAME_LIGHTBAR_MAX), q;
            uint32_t unseen = 0;
            g_small_view = 0xFFFFu;
            for (q = 0; q < nb; q++) {
                float to[3] = { cam[0] - bl[q].pos[0], cam[1] - bl[q].pos[1], cam[2] - bl[q].pos[2] }, s;
                int which = siren_colour(bl[q].rgb[0] * 255.0f, bl[q].rgb[1] * 255.0f, bl[q].rgb[2] * 255.0f);
                if (!which || is_vehicle(bl[q].object)) continue; /* drawn: its glows have made its lights */
                s = siren_facing(bl[q].dir, to, bl[q].exponent) * g_siren_strength * siren_by_hour();
                if (s <= 0.0f) continue;
                if (which == SIREN_RED ? small_add(g_small, &g_nsmall, SMALL_LIGHT_REACH, bl[q].pos, cam, 14.0f * s, 0.6f * s, 0.5f * s, 30.0f, 1, g_small_view)
                                       : small_add(g_small, &g_nsmall, SMALL_LIGHT_REACH, bl[q].pos, cam, 0.8f * s, 2.0f * s, 16.0f * s, 30.0f, 1, g_small_view)) unseen++;
            }
            if (unseen > st_siren_unseen) st_siren_unseen = unseen;
        }
        for (i = 0; i < g_nsmall && g_nlocal < LIGHTS_CHOSEN; i++) {
            vkr_local_light *l = &g_local[g_nlocal++]; memset(l, 0, sizeof(*l));
            float fade = (SMALL_LIGHT_REACH - g_small[i].d) / (0.25f * SMALL_LIGHT_REACH);
            if (fade > 1.0f) fade = 1.0f;
            if (!g_small[i].siren && !g_lamps_lit) fade *= g_dusk_beams;
            memcpy(l->pos, g_small[i].pos, 12);
            l->range = g_small[i].range; l->size = 0.25f * g_small[i].range; l->soft = 0.5f;
            l->color[0] = g_small[i].color[0] * fade; l->color[1] = g_small[i].color[1] * fade; l->color[2] = g_small[i].color[2] * fade;
            l->dir[0] = 0.0f; l->dir[1] = -1.0f; l->dir[2] = 0.0f; l->cone = -1.0f; /* all round */
        }
    }
    { uint32_t tails = 0;
      for (i = 0; i < g_nsmall; i++) { if (g_small[i].siren) nsiren++; /* lamps taken, each once */ if (g_small[i].view == TRAFFIC_TAIL_VIEW) tails++; }
      if (tails > st_traffic_tails) st_traffic_tails = tails; }
    st_small = g_nsmall; if (nsiren > st_siren) st_siren = nsiren;
    if (reported) {
        g_report_siren--;
        for (i = 0; i < g_nlocal; i++) if ((g_local[i].pos[0] - cam[0]) * (g_local[i].pos[0] - cam[0]) + (g_local[i].pos[2] - cam[2]) * (g_local[i].pos[2] - cam[2]) < 144.0f)
            log_printf("vkr: siren report, frame %lu: light at %.2f %.2f %.2f, colour %.2f %.2f %.2f, cone %.2f", (unsigned long)g_frame_no, (double)g_local[i].pos[0], (double)g_local[i].pos[1], (double)g_local[i].pos[2],
                       (double)g_local[i].color[0], (double)g_local[i].color[1], (double)g_local[i].color[2], (double)g_local[i].cone);
    }
    /* The lamps: the nearest ones; those about to drop out of the list fade first, so that none goes out at once. */
    {
        uint32_t room = LIGHTS_CHOSEN - g_nlocal;
        uint32_t knocked = 0;
        g_nknocked_at = 0;
        for (i = 0; i < g_nlamps; i++) {
            uint32_t at = g_lamp_list[i], j;
            float dx = g_lamps[at].pos[0] - cam[0], dy = g_lamps[at].pos[1] - cam[1], dz = g_lamps[at].pos[2] - cam[2], dist = sqrtf(dx * dx + dy * dy + dz * dz);
            if (is_signal(g_lamps[at].object)) continue;
            if (ncand == room + 1 && dist >= near_[ncand - 1].d) continue;
            if (scene_prop_standing(g_lamps[at].object) == 0) { /* run over: its light goes out (research 101), at once (research 103) */
                knocked++;
                if (g_nknocked_at < 16) memcpy(g_knocked_at[g_nknocked_at++], g_lamps[at].pos, 12);
                if (!g_lamps[at].knocked_told && st_knocked_told < 40) {   /* each one named once: which lamp, so that a wrong one shows */
                    char model[48]; WORD fl = 0;
                    g_lamps[at].knocked_told = 1; st_knocked_told++;
                    if (!scene_model_name(g_lamps[at].object, model, sizeof(model))) strcpy(model, "(no name)");
                    mem_read(&fl, (const void *)(ULONG_PTR)(g_lamps[at].object + GAME_INSTANCE_FLAGS), 2);
                    log_printf("vkr: night lights: lamp at %.1f %.1f %.1f (%s, flags %04x) knocked over: dark, %.0f m from the camera", (double)g_lamps[at].pos[0], (double)g_lamps[at].pos[1], (double)g_lamps[at].pos[2], model, (unsigned)fl, (double)dist);
                }
                continue;
            }
            j = ncand < room + 1 ? ncand++ : ncand - 1;
            for (; j > 0 && near_[j - 1].d > dist; j--) near_[j] = near_[j - 1];
            near_[j].d = dist; near_[j].at = at;
        }
        if (ncand == room + 1) { cut = near_[room].d; ncand = room; }
        st_lamps_room = room; st_lamps_chosen = ncand; st_lamp_cut = cut < 1e29f ? cut : 0.0f;
        if (knocked > st_knocked) st_knocked = knocked;
        if (!g_lamps_lit) ncand = 0;
    }
    for (i = 0; i < ncand; i++) {
        vkr_local_light *l = &g_local[g_nlocal++]; memset(l, 0, sizeof(*l));
        float fade = cut < 1e29f ? (cut - near_[i].d) / (0.2f * cut) : 1.0f;
        if (fade > 1.0f) fade = 1.0f;
        if (fade < 0.0f) fade = 0.0f;
        memcpy(l->pos, g_lamps[near_[i].at].pos, 12);
        l->pos[1] -= 0.4f; /* just under the lamp's head */
        l->range = 45.0f; l->size = 10.0f; l->soft = 0.0f;
        if (g_lamps[near_[i].at].white) { l->color[0] = 13.0f * fade; l->color[1] = 12.3f * fade; l->color[2] = 10.6f * fade; } /* a white lamp */
        else { l->color[0] = 17.0f * fade; l->color[1] = 12.0f * fade; l->color[2] = 6.2f * fade; } /* sodium light, as the game's glow shows it; brightness set by eye (research 50) */
        l->dir[0] = 0.0f; l->dir[1] = -1.0f; l->dir[2] = 0.0f; l->cone = -0.05f; /* downwards and to the sides, nothing upwards */
        if (g_lamps[near_[i].at].round) { /* a lantern: all round, from its middle, a smaller light */
            l->cone = -1.0f; l->pos[1] += 0.4f; l->range = 30.0f; l->size = 7.0f;
            l->color[0] *= 0.8f; l->color[1] *= 0.8f; l->color[2] *= 0.8f;
        }
    }
    fade_lights(now, g_nheads, g_nheads + g_nsmall);
}

/* All of the frame's lights through the tracker (lightfade.h): the first `heads` are
 * headlight beams, up to `smalls` small lights, the rest lamps. A light seen for the first
 * time comes up over half a second; one that is gone goes out over 0.4 s where it was. */
static void fade_lights(LONGLONG now, uint32_t heads, uint32_t smalls)
{
    static lf_light in[VKR_MAX_LOCAL_LIGHTS], out[VKR_MAX_LOCAL_LIGHTS];
    float dt = g_lf_last_us ? (float)(now - g_lf_last_us) * 1e-6f : 0.0f, first = 0.0f;
    uint32_t i, fading = 0, brakes = 0;
    int n;
    g_lf_last_us = now;
    if (!g_lf_ready) { lf_init(&g_lf, g_lf_tracks, sizeof(g_lf_tracks) / sizeof(g_lf_tracks[0]), 0.5f, 0.4f, 3.0f); g_lf_ready = 1; }
    for (i = 0; i < g_nlocal; i++) {
        const vkr_local_light *l = &g_local[i];
        memcpy(in[i].pos, l->pos, 12); memcpy(in[i].dir, l->dir, 12); memcpy(in[i].color, l->color, 12);
        in[i].kind = i < heads ? LF_HEAD : i < smalls ? LF_SMALL : LF_LAMP;
        in[i].instant = in[i].kind == LF_SMALL && i - heads < g_nsmall ? g_small[i - heads].instant : 0;
        brakes += (uint32_t)in[i].instant;
        in[i].extra[0] = l->range; in[i].extra[1] = l->size; in[i].extra[2] = l->cone; in[i].extra[3] = l->soft; in[i].extra[4] = l->edge;
    }
    for (i = 0; i < g_nknocked_at; i++) st_dropped += (uint32_t)lf_drop(&g_lf, g_knocked_at[i], LF_LAMP, 1.0f); /* knocked over: out at once (the light sits 0.4 m under the lamp's head) */
    /* (followed whether or not the fading is on: the statistics say how hard lights come on either way) */
    if (brakes > st_brakes) st_brakes = brakes;
    n = lf_update(&g_lf, in, (int)g_nlocal, dt, out, VKR_MAX_LOCAL_LIGHTS);
    for (i = 0; i < g_lf.n; i++) {
        const lf_track *t = &g_lf.t[i];
        if (t->level < 1.0f) fading++;
        if (t->seen && t->level <= (dt < LF_MAX_STEP ? dt : LF_MAX_STEP) / g_lf.fade_in + 1e-4f) { /* new in this frame: how strong it is drawn now */
            float c = t->last.color[0] + t->last.color[1] + t->last.color[2];
            if (g_light_fade) c *= lf_ease(t->level);
            if (c > first) first = c;
        }
    }
    if (fading > st_lf_fading) st_lf_fading = fading;
    if (g_lf.left > st_lf_left) st_lf_left = g_lf.left;
    if (first > st_lf_first) st_lf_first = first;
    if (!g_light_fade) return;
    for (i = 0; i < (uint32_t)n; i++) {
        vkr_local_light *l = &g_local[i];
        memcpy(l->pos, out[i].pos, 12); memcpy(l->dir, out[i].dir, 12); memcpy(l->color, out[i].color, 12);
        l->range = out[i].extra[0]; l->size = out[i].extra[1]; l->cone = out[i].extra[2]; l->soft = out[i].extra[3]; l->edge = out[i].extra[4];
    }
    g_nlocal = (uint32_t)n;
}

/* The statistics lines of the night lights (modern mode), and the counters started anew. */
static void lights_statistics(void)
{
    log_printf("vkr: night lights %s: %lu lamps known, %d lit in the last frame, %lu of them headlights (cars with headlight glows %lu, of them without a body drawn %lu, with one lamp %lu; beams of cars not drawn %lu); the picture stopped %lu times; street lamps %s (%lu of those known are lanterns); signals and tail lights %lu; lamps of police light bars lit at once, at most %lu; strobing police beams %lu (strongest flash %.2f); glows of a lamp already taken from another view, left out: %lu small, %lu headlights; lamps of light bars of cars not drawn %lu", g_lights ? "on" : "off", (unsigned long)g_nlamps, vkr_local_drawn(), (unsigned long)g_nheads, (unsigned long)st_head_cars, (unsigned long)st_head_nobody, (unsigned long)st_head_single, (unsigned long)st_head_unseen, (unsigned long)st_night_asked, g_lamps_lit ? "lit" : "not lit", (unsigned long)g_nround, (unsigned long)st_small, (unsigned long)st_siren, (unsigned long)st_strobe_beams, (double)st_strobe, (unsigned long)st_small_twice, (unsigned long)st_head_twice, (unsigned long)st_siren_unseen);
    log_printf("vkr: night lights: %lu of the lamps known shine all round by their model (lampmodels.h, research 100)", (unsigned long)g_nround_model);
    log_printf("vkr: night lights: lamps knocked over and dark, at most %lu in a frame (research 101)", (unsigned long)st_knocked);
    st_knocked = 0;
    log_printf("vkr: night lights switched at once, not faded: brake lights, at most %lu in a frame; lights of lamps knocked over taken out %lu (research 103)", (unsigned long)st_brakes, (unsigned long)st_dropped);
    st_brakes = 0; st_dropped = 0;
    log_printf("vkr: night lights: places for lamps in the last frame %lu, lamps lit %lu, the list cut at %.0f m (0: not cut; research 102)", (unsigned long)st_lamps_room, (unsigned long)st_lamps_chosen, (double)st_lamp_cut);
    st_strobe_beams = 0; st_strobe = 0.0f; st_small_twice = 0; st_head_twice = 0; st_siren_unseen = 0;
    log_printf("vkr: police cars not drawn: beams strobing with the siren %lu (research 79); the game's frame time as last read %.4f s", (unsigned long)st_strobe_unseen, (double)g_frame_seconds);
    st_strobe_unseen = 0;
    st_siren = 0;
    log_printf("vkr: traffic not drawn %s: cars on the map, at most %lu; not drawn though in view (hidden: no light), at most %lu; beams made for those out of view, at most %lu; tail lights, at most %lu; looks refused (the list of free cars not as known) %ld",
               g_traffic_unseen ? "on" : "off", (unsigned long)st_traffic_cars, (unsigned long)st_traffic_hidden, (unsigned long)st_traffic_beams, (unsigned long)st_traffic_tails, scene_traffic_refused());
    st_traffic_cars = st_traffic_hidden = st_traffic_beams = st_traffic_tails = 0;
    log_printf("vkr: lights fading in or out %s: at most %lu at once; the strongest light in the frame it came on %.2f; the strongest going out without a place %.2f (research 91)", g_light_fade ? "on" : "off", (unsigned long)st_lf_fading, (double)st_lf_first, (double)st_lf_left);
    st_lf_fading = 0; st_lf_first = 0.0f; st_lf_left = 0.0f;
}

/* The files that switch parts of the night lights while the game runs (scripts/ctl.sh <run> lights, traffic, beam). */
static void lights_files(void)
{
    char file[MAX_PATH];
    snprintf(file, sizeof(file), "%smm2fix.lights", game_dir());
    if (DeleteFileA(file)) { g_lights = !g_lights; log_printf("vkr: night lights %s (modern mode only)", g_lights ? "on" : "off"); }
    snprintf(file, sizeof(file), "%smm2fix.beam", game_dir());
    if (DeleteFileA(file)) { g_soft_beams = !g_soft_beams; log_printf("vkr: headlight beams with %s sides (modern mode only)", g_soft_beams ? "soft" : "hard"); }
    snprintf(file, sizeof(file), "%smm2fix.traffic", game_dir());
    if (DeleteFileA(file)) { g_traffic_unseen = !g_traffic_unseen; log_printf("vkr: lights of traffic not drawn %s (modern mode only)", g_traffic_unseen ? "on" : "off"); }
    snprintf(file, sizeof(file), "%smm2fix.lightfade", game_dir());
    if (DeleteFileA(file)) { g_light_fade = !g_light_fade; log_printf("vkr: lights fading in and out %s (modern mode only)", g_light_fade ? "on" : "off"); }
}
