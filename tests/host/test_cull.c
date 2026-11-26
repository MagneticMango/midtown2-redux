/* sources:
 * Bounding spheres of draws, and which views may leave a draw out. */
#include "../../src/vkr/cull.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-3f)

typedef struct { float pos[3], normal[3]; uint8_t bgra[4]; float uv[2]; } vertex; /* as vkr_vertex */

int main(void)
{
    vertex v[2];
    memset(v, 0, sizeof(v)); v[0].pos[0] = -1; v[1].pos[0] = 1; v[1].pos[1] = 2;
    float id[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    float moved[16] = { 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 10, 20, 30, 1 }; /* twice as large, then moved */
    float nan[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, NAN, 0, 0, 1 };
    float s[4], cam[3] = { 0, 0, 0 };
    float fwd[3] = { 0, 0, 1 }, right[3] = { 1, 0, 0 }, up[3] = { 0, 1, 0 };
    cull_sphere(v, sizeof(vertex), 2, id, s);
    CHECK(NEAR(s[0], 0) && NEAR(s[1], 1) && NEAR(s[2], 0) && NEAR(s[3], sqrtf(2.0f)), "the box's middle and half diagonal: %f %f %f %f", s[0], s[1], s[2], s[3]);
    cull_sphere(v, sizeof(vertex), 2, moved, s);
    CHECK(NEAR(s[0], 10) && NEAR(s[1], 22) && NEAR(s[2], 30) && NEAR(s[3], 2 * sqrtf(2.0f)), "placed and scaled: %f %f %f %f", s[0], s[1], s[2], s[3]);
    cull_sphere(v, sizeof(vertex), 0, id, s);
    CHECK(s[3] < 0 && !cull_far(s, cam, 1.0f) && !cull_face(s, cam, fwd, right, up), "no points: never left out");
    cull_sphere(v, sizeof(vertex), 2, nan, s);
    CHECK(s[3] < 0 || !cull_far(s, cam, 1.0f), "a matrix that is not a number: never left out");
    { float a[4] = { 300, 0, 0, 5 }, b[4] = { 300, 0, 0, 200 }, c[4] = { 100, 0, 0, 1 };
      CHECK(cull_far(a, cam, 270.0f), "300 m away, 5 m across, reach 270: out");
      CHECK(!cull_far(b, cam, 270.0f), "a large piece reaching into the area: in");
      CHECK(!cull_far(c, cam, 270.0f), "near: in"); }
    { float ahead[4] = { 0, 0, 50, 1 }, behind[4] = { 0, 0, -50, 1 }, side[4] = { 60, 0, 50, 1 }, edge[4] = { 51, 0, 50, 2 }, big_behind[4] = { 0, 0, -5, 20 }, at_eye[4] = { 0, 0, 0, 0.5f };
      CHECK(!cull_face(ahead, cam, fwd, right, up), "ahead: in");
      CHECK(cull_face(behind, cam, fwd, right, up), "behind: out");
      CHECK(cull_face(side, cam, fwd, right, up), "beyond 45 degrees to the side: out");
      CHECK(!cull_face(edge, cam, fwd, right, up), "across the edge of the view: in");
      CHECK(!cull_face(big_behind, cam, fwd, right, up), "large and reaching forward past the eye: in");
      CHECK(!cull_face(at_eye, cam, fwd, right, up), "around the eye: in"); }
    { /* a map 100 m across around 0,0, looking straight down: x' = x / 50, y' = z / 50 */
      float m[16] = { 0.02f, 0, 0, 0, 0, 0, 0.01f, 0, 0, 0.02f, 0, 0, 0, 0, 0.5f, 1 };
      float in[4] = { 10, 30, 10, 1 }, out[4] = { 80, 0, 0, 5 }, across[4] = { 52, 0, 0, 5 }, tall[4] = { 0, 300, 0, 1 }, unknown[4] = { 900, 0, 0, -1 };
      CHECK(!cull_ortho(in, m), "inside the map: in");
      CHECK(cull_ortho(out, m), "80 m off, 5 m across: out");
      CHECK(!cull_ortho(across, m), "across the map's edge: in");
      CHECK(!cull_ortho(tall, m), "high above the map (along the sun): in");
      CHECK(!cull_ortho(unknown, m), "not known: in"); }
    { /* the box version, as the capture uses it, gives the same sphere */
      float lo[3] = { -1, 0, 0 }, hi[3] = { 1, 2, 0 }, t[4], none_lo[3] = { 1e30f, 1e30f, 1e30f }, none_hi[3] = { -1e30f, -1e30f, -1e30f };
      cull_sphere(v, sizeof(vertex), 2, moved, s);
      cull_sphere_box(lo, hi, moved, t);
      CHECK(NEAR(s[0], t[0]) && NEAR(s[1], t[1]) && NEAR(s[2], t[2]) && NEAR(s[3], t[3]), "box and points agree");
      cull_sphere_box(none_lo, none_hi, id, t);
      CHECK(t[3] < 0, "an empty box: never left out"); }
    if (!fails) printf("ok\n");
    return fails != 0;
}
