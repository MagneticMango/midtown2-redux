/* sources:
 * The lamps of a car known by its placement alone, and which pointers are traffic cars. */
#include "../../src/modules/carlamps.h"
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-4f)

int main(void)
{
    float pos[3], dir[3];
    /* facing -z (the game's identity), at 10 0 20 */
    float ident[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 10, 0, 20 };
    /* turned to face +x: right is +z, back is -x */
    float east[12] = { 0, 0, 1, 0, 1, 0, -1, 0, 0, -5, 3, 7 };
    /* on its nose: back points up */
    float nose[12] = { 1, 0, 0, 0, 0, -1, 0, 1, 0, 0, 0, 0 };
    /* climbing a hill: back tipped down a little */
    float hill[12] = { 1, 0, 0, 0, 0.98f, 0.2f, 0, -0.2f, 0.98f, 0, 0, 0 };

    CHECK(car_lamp(ident, 2.0f, 0.75f, pos, dir), "a level car has lamps");
    CHECK(NEAR(pos[0], 10) && NEAR(pos[1], 0.75f) && NEAR(pos[2], 18), "lamp ahead along -z: %g %g %g", pos[0], pos[1], pos[2]);
    CHECK(NEAR(dir[0], 0) && NEAR(dir[1], -0.10f) && NEAR(dir[2], -1), "beam along -z: %g %g %g", dir[0], dir[1], dir[2]);

    CHECK(car_lamp(east, 2.0f, 0.75f, pos, dir), "a turned car has lamps");
    CHECK(NEAR(pos[0], -3) && NEAR(pos[1], 3.75f) && NEAR(pos[2], 7), "lamp ahead along +x: %g %g %g", pos[0], pos[1], pos[2]);
    CHECK(NEAR(dir[0], 1) && NEAR(dir[2], 0), "beam along +x: %g %g", dir[0], dir[2]);

    CHECK(car_lamp(east, -2.2f, 0.7f, pos, dir) && NEAR(pos[0], -7.2f), "a tail lamp lies behind the middle: %g", pos[0]);

    CHECK(!car_lamp(nose, 2.0f, 0.75f, pos, dir), "a car on its nose has no level direction");

    CHECK(car_lamp(hill, 2.0f, 0.75f, pos, dir), "a car on a hill has lamps");
    CHECK(NEAR(dir[2], -1) && NEAR(pos[2], -2), "on a hill the beam stays level ahead: %g %g", dir[2], pos[2]);

    CHECK(traffic_slot(0x1000, 0x1000, 300, 0x1A0) == 0, "the first car");
    CHECK(traffic_slot(0x1000, 0x1000 + 299 * 0x1A0, 300, 0x1A0) == 299, "the last car");
    CHECK(traffic_slot(0x1000, 0x1000 + 300 * 0x1A0, 300, 0x1A0) == -1, "one past the end");
    CHECK(traffic_slot(0x1000, 0x1000 + 0x1A0 + 4, 300, 0x1A0) == -1, "inside a car, not its start");
    CHECK(traffic_slot(0x1000, 0xF00, 300, 0x1A0) == -1, "before the array");
    CHECK(traffic_slot(0, 0x1000, 300, 0x1A0) == -1, "no array");
    CHECK(traffic_slot(0x1000, 0x1000, 0, 0x1A0) == -1, "no cars");

    {   /* a camera at 0 0 0 looking along +z (Direct3D), 90 degrees wide and high */
        float view[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
        float proj[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, -0.1f, 0 };
        float ahead[3] = { 0, 0, 20 }, side[3] = { 19, 0, 20 }, wide[3] = { 25, 0, 20 }, behind[3] = { 0, 0, -20 }, high[3] = { 0, 30, 20 };
        /* the same camera moved to 100 0 0 and turned to look along +x */
        float view2[16] = { 0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, -100, 1 };
        float far_ahead[3] = { 150, 0, 0 }, back2[3] = { 50, 0, 0 };
        CHECK(in_view(view, proj, ahead), "straight ahead is in view");
        CHECK(in_view(view, proj, side), "a little to the side is in view");
        CHECK(!in_view(view, proj, wide), "beyond the edge is not");
        CHECK(!in_view(view, proj, behind), "behind the camera is not");
        CHECK(!in_view(view, proj, high), "above the top edge is not");
        CHECK(in_view(view2, proj, far_ahead), "turned camera: ahead is in view");
        CHECK(!in_view(view2, proj, back2), "turned camera: behind is not");
        {   /* beams from 10 m behind the first camera */
            float lamp[3] = { 0, 0.75f, -10 }, same[3] = { 0, -0.1f, 1 }, away[3] = { 0, -0.1f, -1 }, across[3] = { 1, -0.1f, 0 };
            float side_lamp[3] = { -25, 0.75f, 15 }; /* beside the picture, out of view */
            CHECK(!in_view(view, proj, side_lamp), "(that car is out of view)");
            CHECK(beam_in_view(view, proj, lamp, same), "a car behind driving the camera's way lights the picture");
            CHECK(!beam_in_view(view, proj, lamp, away), "a car behind driving away does not");
            CHECK(!beam_in_view(view, proj, lamp, across), "nor one behind crossing");
            CHECK(beam_in_view(view, proj, side_lamp, across), "a car beside the picture whose beam crosses it does");
        }
    }

    {   /* the beam's cone (research 80): how bright a direction is, as the shader's smoothstep gives it */
        float cone, edge, a;
        #define SIDE(c, e, d) ((d) <= (c) ? 0.0f : (d) >= (c) + ((1.0f - (c)) * (e)) ? 1.0f : \
            (((d) - (c)) / ((1.0f - (c)) * (e))) * (((d) - (c)) / ((1.0f - (c)) * (e))) * (3.0f - 2.0f * (((d) - (c)) / ((1.0f - (c)) * (e)))))
        headlight_cone(0, &cone, &edge);
        CHECK(NEAR(cone, 0.72f) && NEAR(edge, 0.4f), "hard sides: the first shape");
        /* hard: from dark to full within about 10 degrees */
        CHECK(SIDE(cone, edge, cosf(0.78f)) < 0.05f && SIDE(cone, edge, cosf(0.58f)) > 0.95f, "hard sides change fast");
        headlight_cone(1, &cone, &edge);
        CHECK(NEAR(cone, 0.5f) && NEAR(edge, 1.0f), "soft sides: B");
        CHECK(SIDE(cone, edge, 1.0f) > 0.999f, "soft sides: full straight ahead");
        /* soft: every 10 degrees between 10 and 60 changes it by less than two fifths (hard sides: by all of it) */
        for (a = 0.17f; a < 0.87f; a += 0.17f)
            CHECK(fabsf(SIDE(cone, edge, cosf(a)) - SIDE(cone, edge, cosf(a + 0.17f))) < 0.4f, "soft sides fade gradually at %g rad", a);
        CHECK(SIDE(cone, edge, cosf(1.06f)) < 0.01f, "soft sides: nothing beyond 60 degrees");
    }

    if (!fails) printf("ok\n");
    return fails != 0;
}
