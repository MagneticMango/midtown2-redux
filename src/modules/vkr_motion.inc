/* Part of module vkr (included by vkr.c, which holds what all parts share): what the frame
 * needs for motion vectors (research 84): each view's camera in the last frame, and for
 * each draw with a placement of its own that moved, where it stood (src/vkr/motion.h). Only
 * worked out while something wants it (temporal smoothing, motion blur, the test view). */
#include "../vkr/motion.h"

#define MOTION_RECS 32768u
#define MOTION_SLOTS 65536u
static motion_sets g_mo;
static motion_rec *g_mo_rec[2]; static int32_t *g_mo_tab[2];
static float (*g_prev_worlds)[16]; static uint32_t g_prev_cap;
static vkr_pass g_last_pass[VKR_MAX_PASSES]; static uint32_t g_last_npasses;
static int g_motion_show;      /* [vkr] MotionShow=1: the test view (diagnostic) */
static int g_motion_on;        /* the last frame had motion worked out: its sets and cameras are this frame's past */
static LONG st_moved, st_jumped, st_cuts; /* per statistics line: draws that moved, jumped; views cut */

static int motion_wanted(void) { return g_motion_show || g_taa || g_mblur; }

static void camera_of(const float *view, float *cam, float *fwd)
{
    int k;
    for (k = 0; k < 3; k++) {
        cam[k] = -(view[12] * view[k * 4] + view[13] * view[k * 4 + 1] + view[14] * view[k * 4 + 2]);
        fwd[k] = view[k * 4 + 2];
    }
}

static void motion_frame(void)
{
    uint32_t i, n = 0, last_object = 0, first = 0;
    f_frame.motion = 0; f_frame.motion_show = 0; f_frame.prev_worlds = NULL; f_frame.nprev_worlds = 0;
    if (!f_frame.modern || !motion_wanted()) { g_motion_on = 0; return; }
    if (!g_mo_rec[0]) {
        g_mo_rec[0] = calloc(MOTION_RECS, sizeof(motion_rec)); g_mo_rec[1] = calloc(MOTION_RECS, sizeof(motion_rec));
        g_mo_tab[0] = calloc(MOTION_SLOTS, sizeof(int32_t)); g_mo_tab[1] = calloc(MOTION_SLOTS, sizeof(int32_t));
        if (!g_mo_rec[0] || !g_mo_rec[1] || !g_mo_tab[0] || !g_mo_tab[1]) { log_printf("vkr: no memory for motion vectors"); g_motion_show = 0; return; }
        motion_init(&g_mo, g_mo_rec[0], g_mo_rec[1], MOTION_RECS, g_mo_tab[0], g_mo_tab[1], MOTION_SLOTS);
    }
    if (f_ndraws > g_prev_cap) {
        float (*q)[16] = realloc(g_prev_worlds, (f_ndraws + 1024) * sizeof(*q));
        if (!q) return;
        g_prev_worlds = q; g_prev_cap = f_ndraws + 1024;
    }
    if (!g_motion_on) motion_next(&g_mo); /* (coming back on: what the sets held is older than one frame) */
    motion_next(&g_mo);
    for (i = 0; i < f_ndraws; i++) {
        static const float ident[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
        vkr_draw *d = &f_draws[i];
        uint32_t key[4];
        const float *was;
        d->prev = 0;
        if (!d->object) continue;
        if (d->object != last_object) { last_object = d->object; first = i; }
        if ((d->flags & (VKR_PLANT | VKR_NO_ZWRITE | VKR_BLEND_ADD | VKR_LINES)) || !memcmp(d->world, ident, 64)) continue; /* (vertices in the world: no placement to follow) */
        motion_key(key, d->object, i - first, d->index_count, d->texture | d->kind << 24);
        if (motion_put(&g_mo, key, d->world) < 0) continue;
        if (!(was = motion_find(&g_mo, key))) continue;
        switch (motion_compare(was, d->world, 20.0f)) { /* 20 m in a frame: 1,200 m/s at 60 fps; more is a jump (put back, warped) */
        case MOTION_MOVED: memcpy(g_prev_worlds[n], was, 64); d->prev = ++n; st_moved++; break;
        case MOTION_JUMP: st_jumped++; break;
        default: break;
        }
    }
    for (i = 0; i < f_npasses; i++) { /* each view's last camera: the view on the same part of the picture */
        vkr_pass *p = &f_passes[i];
        uint32_t k;
        p->prev_valid = 0;
        memcpy(p->prev_view, p->view, 64); memcpy(p->prev_proj, p->proj, 64);
        for (k = 0; g_motion_on && k < g_last_npasses; k++) {
            const vkr_pass *q = &g_last_pass[k];
            float a[3], fa[3], b[3], fb[3], dd;
            if (q->x != p->x || q->y != p->y || q->w != p->w || q->h != p->h) continue;
            camera_of(p->view, a, fa); camera_of(q->view, b, fb);
            dd = (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
            if (dd > 25.0f * 25.0f || fa[0] * fb[0] + fa[1] * fb[1] + fa[2] * fb[2] < 0.85f) { st_cuts++; break; } /* a cut: another camera, a jump */
            memcpy(p->prev_view, q->view, 64); memcpy(p->prev_proj, q->proj, 64); p->prev_valid = 1;
            break;
        }
    }
    g_last_npasses = f_npasses < VKR_MAX_PASSES ? f_npasses : VKR_MAX_PASSES;
    memcpy(g_last_pass, f_passes, g_last_npasses * sizeof(vkr_pass));
    g_motion_on = 1;
    f_frame.motion = 1; f_frame.motion_show = g_motion_show;
    f_frame.prev_worlds = (const float (*)[16])g_prev_worlds; f_frame.nprev_worlds = n;
}
