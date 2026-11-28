/* Plain logic: lights of cars fade in and out instead of popping (research 91). The lights
 * the renderer makes from what the game draws come and go from one frame to the next: a
 * car comes into the game's range or out from behind a building, another car becomes one
 * of the nearest and takes a place in the list. Each light is followed from frame to frame
 * (the same kind, near where it was, pointing about the same way); a new one starts dark
 * and comes up over the fade-in time; one that is gone stays where it was last and goes
 * out over the fade-out time. No allocation: the caller hands in the tracks.
 * Not all lights fade (research 103; the owner: "break lights should not fade and when
 * destroying a street light ... it should also instant off"): a light marked `instant` (a
 * brake light: it switches) is at full strength at once and gone at once, and lf_drop takes
 * a lamp knocked over out at once. */
#ifndef VKR_LIGHTFADE_H
#define VKR_LIGHTFADE_H
#include <stdint.h>
#include <string.h>

enum { LF_HEAD, LF_SMALL, LF_LAMP };

/* A light as the renderer has it this frame, and the fields the tracker needs. `extra` is
 * carried unchanged (the caller's own description of the light). */
typedef struct { float pos[3], dir[3], color[3]; int kind, instant; float extra[8]; } lf_light;
typedef struct { lf_light last; float level; int seen; } lf_track;
/* left: after an update, how strong (r + g + b, as it would be drawn) the strongest light
 * going out was that found no room in the output; 0 = none */
typedef struct { lf_track *t; uint32_t n, cap; float fade_in, fade_out, reach, left; } lf_tracker;

/* A frame step counts for at most this much when a light comes up: the first frame after a
 * pause (a race loaded) would otherwise bring new lights up at full strength at once. */
#define LF_MAX_STEP 0.05f

static inline void lf_init(lf_tracker *t, lf_track *tracks, uint32_t cap, float fade_in, float fade_out, float reach)
{
    t->t = tracks; t->cap = cap; t->n = 0; t->fade_in = fade_in; t->fade_out = fade_out; t->reach = reach; t->left = 0.0f;
}

/* The light's strength as it fades: slow at both ends. */
static inline float lf_ease(float x) { x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; return x * x * (3.0f - 2.0f * x); }

static inline float lf_drawn(const lf_track *tr) /* how strong it is drawn: r + g + b */
{
    return (tr->last.color[0] + tr->last.color[1] + tr->last.color[2]) * lf_ease(tr->level);
}

static inline void lf_put(const lf_track *tr, lf_light *out)
{
    float s = lf_ease(tr->level);
    *out = tr->last;
    out->color[0] *= s; out->color[1] *= s; out->color[2] *= s;
}

/* This frame's lights in, the lights to draw out (at most `room`); dt: seconds since the
 * last frame. The frame's lights come out first, in the caller's order (the nearest first:
 * the list is cut at its end); lights going out get only the room that is left. */
static inline int lf_update(lf_tracker *t, const lf_light *in, int nin, float dt, lf_light *out, int room)
{
    uint32_t i;
    int k, nout = 0;
    for (i = 0; i < t->n; i++) t->t[i].seen = 0; /* seen: 1 + the light's place in this frame's list */
    t->left = 0.0f;
    for (k = 0; k < nin; k++) {
        const lf_light *l = &in[k];
        int best = -1;
        float best_d = t->reach * t->reach;
        for (i = 0; i < t->n; i++) {
            const lf_light *o = &t->t[i].last;
            float dx = o->pos[0] - l->pos[0], dy = o->pos[1] - l->pos[1], dz = o->pos[2] - l->pos[2], d = dx * dx + dy * dy + dz * dz;
            float facing = o->dir[0] * l->dir[0] + o->dir[1] * l->dir[1] + o->dir[2] * l->dir[2];
            float lens = (o->dir[0] * o->dir[0] + o->dir[1] * o->dir[1] + o->dir[2] * o->dir[2]) * (l->dir[0] * l->dir[0] + l->dir[1] * l->dir[1] + l->dir[2] * l->dir[2]);
            if (t->t[i].seen || o->kind != l->kind || d >= best_d) continue;
            if (lens > 1e-6f && facing < 0.5f * (float)__builtin_sqrtf(lens)) continue; /* pointing elsewhere: another light (the oncoming car) */
            best = (int)i; best_d = d;
        }
        if (best < 0) {
            if (t->n < t->cap) best = (int)t->n++;
            else { /* full: the dimmest light going out gives its place up */
                for (i = 0; i < t->n; i++) if (!t->t[i].seen && (best < 0 || t->t[i].level < t->t[best].level)) best = (int)i;
                if (best < 0) continue; /* all are this frame's lights: not drawn (the caller's list is ordered, the nearest first) */
            }
            t->t[best].level = 0.0f;
        }
        t->t[best].last = *l; t->t[best].seen = 1 + k;
        t->t[best].level += l->instant ? 1.0f : (dt < LF_MAX_STEP ? dt : LF_MAX_STEP) / t->fade_in;
        if (t->t[best].level > 1.0f) t->t[best].level = 1.0f;
    }
    for (i = 0; i < t->n; ) { /* lights going out: fainter, and gone at nothing */
        lf_track *tr = &t->t[i];
        if (!tr->seen) tr->level -= tr->last.instant ? 1.0f : dt / t->fade_out;
        if (tr->level <= 0.0f && !tr->seen) { *tr = t->t[--t->n]; continue; }
        i++;
    }
    for (k = 0; k < nin && nout < room; k++) /* this frame's lights in their order */
        for (i = 0; i < t->n; i++)
            if (t->t[i].seen == 1 + k) { lf_put(&t->t[i], &out[nout++]); break; }
    for (;;) { /* then those going out, the strongest first, in what room is left */
        int pick = -1;
        for (i = 0; i < t->n; i++)
            if (!t->t[i].seen && (pick < 0 || lf_drawn(&t->t[i]) > lf_drawn(&t->t[pick]))) pick = (int)i;
        if (pick < 0) break;
        if (nout >= room) { t->left = lf_drawn(&t->t[pick]); break; }
        lf_put(&t->t[pick], &out[nout++]);
        t->t[pick].seen = -1; /* (out already) */
    }
    for (i = 0; i < t->n; i++) if (t->t[i].seen < 0) t->t[i].seen = 0;
    return nout;
}

/* A light of this kind within `radius` of `pos` is gone at once, not faded (a lamp knocked
 * over: research 103). */
static inline int lf_drop(lf_tracker *t, const float pos[3], int kind, float radius)
{
    uint32_t i;
    int gone = 0;
    for (i = 0; i < t->n; ) {
        const lf_light *o = &t->t[i].last;
        float dx = o->pos[0] - pos[0], dy = o->pos[1] - pos[1], dz = o->pos[2] - pos[2];
        if (o->kind == kind && dx * dx + dy * dy + dz * dz < radius * radius) { t->t[i] = t->t[--t->n]; gone++; continue; }
        i++;
    }
    return gone; /* how many lights were taken out */
}

#endif
