/* sources:
 * Lights of cars fade in and out instead of popping (research 91): a light seen for the
 * first time starts dark and reaches full strength after the fade-in time; one that is
 * gone fades out where it last was; a light that moved a little between frames (a driving
 * car) is the same light and does not start again; a light of another kind or pointing
 * elsewhere at the same place is another light; a full tracker refuses new lights and
 * keeps the old ones right. A light that switches (a brake light) comes on and goes out at
 * once; a lamp knocked over is dropped at once, not faded (research 103). */
#include "../../src/vkr/lightfade.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static lf_light light(float x, float z, float dx, float dz, int kind, float strength)
{
    lf_light l;
    memset(&l, 0, sizeof(l));
    l.pos[0] = x; l.pos[2] = z; l.dir[0] = dx; l.dir[2] = dz; l.kind = kind;
    l.color[0] = l.color[1] = l.color[2] = strength;
    return l;
}

int main(void)
{
    static lf_track tracks[8];
    lf_tracker t;
    lf_light in[8], out[16];
    int n, i;
    float last = 0.0f;
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);

    /* a car drives along x at 20 m/s, 60 frames a second: its beam rises over 0.5 s, smoothly */
    for (i = 0; i < 60; i++) {
        in[0] = light(10.0f + 20.0f * (float)i / 60.0f, 0, 1, 0, LF_HEAD, 16.0f);
        n = lf_update(&t, in, 1, 1.0f / 60.0f, out, 16);
        CHECK(n == 1, "frame %d: %d lights", i, n);
        if (i == 0) CHECK(out[0].color[0] < 1.0f, "a new light starts dark: %.2f", out[0].color[0]);
        if (i > 0 && i <= 30) CHECK(out[0].color[0] >= last - 1e-4f && out[0].color[0] - last < 16.0f * 0.2f, "frame %d: %.2f after %.2f: not a smooth rise", i, out[0].color[0], last);
        if (i >= 31) CHECK(fabsf(out[0].color[0] - 16.0f) < 1e-3f, "frame %d: full strength %.2f", i, out[0].color[0]);
        CHECK(fabsf(out[0].pos[0] - in[0].pos[0]) < 1e-5f, "the light is drawn where it is now");
        last = out[0].color[0];
    }
    /* it vanishes (out of the game's range): it fades out where it was, over 0.4 s */
    {
        float x = 10.0f + 20.0f * 59.0f / 60.0f, prev = 16.0f;
        for (i = 0; i < 30; i++) {
            n = lf_update(&t, in, 0, 1.0f / 60.0f, out, 16);
            if (i < 23) {
                CHECK(n == 1, "fading frame %d: %d lights", i, n);
                if (n == 1) {
                    CHECK(out[0].color[0] < prev + 1e-4f && out[0].color[0] > 0.0f, "fading frame %d: %.2f after %.2f", i, out[0].color[0], prev);
                    CHECK(fabsf(out[0].pos[0] - x) < 1e-4f, "it fades where it last was");
                    prev = out[0].color[0];
                }
            }
            if (i >= 25) CHECK(n == 0, "after 0.4 s it is gone: %d lights", n);
        }
    }
    /* two cars side by side, one turned the other way: two lights; a tail light at a head's place: another light */
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);
    for (i = 0; i < 40; i++) {
        in[0] = light(0, 0, 1, 0, LF_HEAD, 10.0f);
        in[1] = light(1.0f, 0, -1, 0, LF_HEAD, 10.0f);
        in[2] = light(0.2f, 0, 0, 0, LF_SMALL, 5.0f);
        n = lf_update(&t, in, 3, 1.0f / 60.0f, out, 16);
    }
    CHECK(n == 3 && t.n == 3, "three lights kept apart: %d out, %u tracks", n, t.n);
    /* the order of this frame's lights changes: none starts again */
    in[0] = light(0.2f, 0, 0, 0, LF_SMALL, 5.0f); in[1] = light(0, 0, 1, 0, LF_HEAD, 10.0f); in[2] = light(1.0f, 0, -1, 0, LF_HEAD, 10.0f);
    n = lf_update(&t, in, 3, 1.0f / 60.0f, out, 16);
    for (i = 0; i < n; i++) CHECK(out[i].color[0] > 4.9f, "light %d dropped after the order changed: %.2f", i, out[i].color[0]);
    /* full: room for 8; 12 new lights: 8 kept, the rest refused; the output holds the room it is given */
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);
    for (i = 0; i < 12; i++) in[i % 8] = light(100.0f * (float)i, 0, 1, 0, LF_HEAD, 1.0f);
    {
        lf_light many[12];
        for (i = 0; i < 12; i++) many[i] = light(100.0f * (float)i, 0, 1, 0, LF_HEAD, 1.0f);
        n = lf_update(&t, many, 12, 1.0f / 60.0f, out, 16);
        CHECK(t.n == 8 && n == 8, "full tracker: %u tracks, %d out", t.n, n);
        n = lf_update(&t, many, 12, 1.0f / 60.0f, out, 5);
        CHECK(n == 5, "output room 5: %d", n);
    }
    /* the frame's list is full (at night it always is: lamps fill the room): the lights of
     * this frame keep their places in the caller's order (the nearest first), a light that
     * is going out gets only room that is left, never a place of a light of this frame */
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);
    for (i = 0; i < 4; i++) in[i] = light(50.0f * (float)i, 0, 1, 0, LF_HEAD, 10.0f);
    for (n = 0; n < 40; n++) lf_update(&t, in, 4, 1.0f / 60.0f, out, 4);
    in[1] = light(500.0f, 0, 1, 0, LF_LAMP, 7.0f);       /* the light at 50 is gone, a lamp came */
    n = lf_update(&t, in, 4, 1.0f / 60.0f, out, 4);
    CHECK(n == 4, "room 4: %d out", n);
    for (i = 0; i < n; i++) CHECK(out[i].pos[0] == in[i].pos[0] && out[i].kind == in[i].kind, "place %d holds the light at %.0f, not the frame's light at %.0f", i, out[i].pos[0], in[i].pos[0]);
    n = lf_update(&t, in, 3, 1.0f / 60.0f, out, 4);     /* one place free: the light going out is drawn there */
    CHECK(n == 4 && out[3].color[0] > 0.0f && out[3].color[0] < 10.0f, "the light going out fills the free place: %d out, %.2f", n, n == 4 ? out[3].color[0] : -1.0f);
    /* a tracker full of lights going out (the camera turned): new lights still get a track,
     * the dimmest going out gives its place up */
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);
    for (i = 0; i < 8; i++) in[i] = light(10.0f * (float)i, 0, 1, 0, LF_HEAD, 10.0f);
    for (n = 0; n < 40; n++) lf_update(&t, in, 8, 1.0f / 60.0f, out, 8);
    lf_update(&t, in, 0, 1.0f / 60.0f, out, 8);
    for (i = 0; i < 3; i++) in[i] = light(1000.0f + 10.0f * (float)i, 0, 1, 0, LF_HEAD, 10.0f);
    n = lf_update(&t, in, 3, 1.0f / 60.0f, out, 8);
    CHECK(n == 8 && t.n == 8, "full of lights going out: %d out, %u tracks", n, t.n);
    for (i = 0; i < 3; i++) CHECK(out[i].pos[0] == in[i].pos[0] && out[i].color[0] < 1.0f, "new light %d: at %.0f, %.2f", i, out[i].pos[0], out[i].color[0]);
    for (n = 0; n < 30; n++) lf_update(&t, in, 3, 1.0f / 60.0f, out, 8);
    n = lf_update(&t, in, 3, 1.0f / 60.0f, out, 8);
    for (i = 0; i < 3; i++) CHECK(fabsf(out[i].color[0] - 10.0f) < 1e-3f, "new light %d at full strength after 0.5 s: %.2f", i, out[i].color[0]);
    /* little room for lights going out: the strongest of them gets it, the tracker says how
     * strong the strongest one left out was (a far lamp leaving the list is already faint) */
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);
    in[0] = light(0, 0, 1, 0, LF_LAMP, 0.01f); in[1] = light(50, 0, 1, 0, LF_HEAD, 10.0f); in[2] = light(100, 0, 1, 0, LF_HEAD, 5.0f);
    for (n = 0; n < 40; n++) lf_update(&t, in, 3, 1.0f / 60.0f, out, 3);
    n = lf_update(&t, in, 0, 1.0f / 60.0f, out, 1);
    CHECK(n == 1 && out[0].pos[0] == 50.0f, "the strongest light going out gets the place: %d out, at %.0f", n, n ? out[0].pos[0] : -1.0f);
    CHECK(t.left > 14.0f && t.left < 15.0f, "the strongest left out: %.2f (5 of r+g+b each, nearly full)", t.left);
    n = lf_update(&t, in, 0, 1.0f / 60.0f, out, 3);
    CHECK(n == 3 && t.left == 0.0f, "room for all: %d out, left %.2f", n, t.left);
    /* the first frame after a long pause (a race loaded): a new light still starts faint */
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);
    in[0] = light(0, 0, 1, 0, LF_HEAD, 10.0f);
    n = lf_update(&t, in, 1, 3.0f, out, 8);
    CHECK(n == 1 && out[0].color[0] < 0.5f, "a new light after a frame step of 3 s: %.2f", out[0].color[0]);
    /* a long pause (a race loaded): a frame step of seconds does not leave old lights lit */
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);
    in[0] = light(0, 0, 1, 0, LF_HEAD, 10.0f);
    for (i = 0; i < 40; i++) lf_update(&t, in, 1, 1.0f / 60.0f, out, 16);
    n = lf_update(&t, in, 0, 5.0f, out, 16);
    CHECK(n == 0, "after a pause of 5 s the gone light is gone: %d", n);
    /* a brake light (instant): full at once, gone at once; a tail light beside it still fades */
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);
    in[0] = light(0, 0, 0, 0, LF_SMALL, 5.0f); in[0].instant = 1;
    n = lf_update(&t, in, 1, 1.0f / 60.0f, out, 8);
    CHECK(n == 1 && fabsf(out[0].color[0] - 5.0f) < 1e-5f, "a brake light comes on at once: %d, %.2f", n, n ? out[0].color[0] : 0.0f);
    n = lf_update(&t, in, 0, 1.0f / 60.0f, out, 8);
    CHECK(n == 0 && t.n == 0, "a brake light goes out at once: %d drawn, %u kept", n, t.n);
    in[0] = light(0, 0, 0, 0, LF_SMALL, 5.0f);
    n = lf_update(&t, in, 1, 1.0f / 60.0f, out, 8);
    CHECK(n == 1 && out[0].color[0] < 1.0f, "a light that is not instant still fades in: %.2f", out[0].color[0]);
    /* a lamp knocked over: dropped at once, where it was; another lamp 5 m off stays */
    lf_init(&t, tracks, 8, 0.5f, 0.4f, 3.0f);
    in[0] = light(0, 0, 0, -1, LF_LAMP, 17.0f); in[1] = light(5, 0, 0, -1, LF_LAMP, 17.0f);
    for (i = 0; i < 40; i++) lf_update(&t, in, 2, 1.0f / 60.0f, out, 8);
    {
        float at[3] = { 0.1f, 0.3f, 0.0f };
        lf_drop(&t, at, LF_LAMP, 1.0f);
    }
    n = lf_update(&t, in + 1, 1, 1.0f / 60.0f, out, 8);
    CHECK(n == 1 && fabsf(out[0].pos[0] - 5.0f) < 1e-5f && fabsf(out[0].color[0] - 17.0f) < 1e-3f, "the knocked lamp gone at once, the other lit: %d drawn, first at %.1f", n, out[0].pos[0]);
    {   /* dropping a lamp leaves a car light at the same place alone */
        float at[3] = { 5.0f, 0.0f, 0.0f };
        in[0] = light(5, 0, 1, 0, LF_HEAD, 16.0f);
        for (i = 0; i < 40; i++) lf_update(&t, in, 1, 1.0f / 60.0f, out, 8);
        lf_drop(&t, at, LF_LAMP, 1.0f);
        n = lf_update(&t, in, 1, 1.0f / 60.0f, out, 8);
        CHECK(n == 1 && out[0].kind == LF_HEAD, "a beam at a dropped lamp's place stays: %d", n);
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
