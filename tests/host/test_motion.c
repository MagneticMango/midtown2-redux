/* sources:
 * Where each draw stood in the last frame (research 84): a draw is known again by its
 * object, its place among that object's draws, its index count and texture; one that stood
 * still, one never seen, one whose object's address now holds something else (another count
 * or texture), and one that jumped further than a car can move in a frame all count as not
 * moved (the camera's motion is then all the motion there is). Two frames' sets are used in
 * turn and nothing of the frame before last is found. */
#include "../../src/vkr/motion.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void place(float *m, float x, float y, float z) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1.0f; m[12] = x; m[13] = y; m[14] = z; }

int main(void)
{
    static motion_rec rec[2][64];
    static int32_t table[2][128];
    motion_sets s;
    float w[16], w2[16];
    const float *prev;
    uint32_t k[4];
    int i;
    motion_init(&s, rec[0], rec[1], 64, table[0], table[1], 128);

    /* frame 1: three draws of object 100 (a car), one of object 200 */
    motion_next(&s);
    for (i = 0; i < 3; i++) { place(w, 10.0f + i, 0, 5); motion_key(k, 100, (uint32_t)i, 36, 7); CHECK(motion_put(&s, k, w) >= 0, "put %d", i); }
    place(w, 50, 0, 50); motion_key(k, 200, 0, 12, 9); motion_put(&s, k, w);

    /* frame 2: the car 0.5 m on, object 200 still, a new object */
    motion_next(&s);
    place(w, 10.5f, 0, 5); motion_key(k, 100, 0, 36, 7);
    prev = motion_find(&s, k);
    CHECK(prev && prev[12] == 10.0f, "the car's first draw not found where it stood");
    CHECK(motion_compare(prev, w, 20.0f) == MOTION_MOVED, "the car did not count as moved");
    motion_put(&s, k, w);
    place(w, 50, 0, 50); motion_key(k, 200, 0, 12, 9);
    prev = motion_find(&s, k);
    CHECK(prev && motion_compare(prev, w, 20.0f) == MOTION_STILL, "object 200 stood still");
    motion_key(k, 300, 0, 12, 9);
    CHECK(!motion_find(&s, k), "an object never seen was found");
    /* the car's address now holds something else: another index count, another texture */
    motion_key(k, 100, 1, 99, 7); CHECK(!motion_find(&s, k), "another index count matched");
    motion_key(k, 100, 1, 36, 8); CHECK(!motion_find(&s, k), "another texture matched");
    /* a jump: put back at the start */
    motion_key(k, 100, 2, 36, 7);
    prev = motion_find(&s, k);
    place(w2, 900, 0, -400);
    CHECK(prev && motion_compare(prev, w2, 20.0f) == MOTION_JUMP, "a jump of a kilometre counted as motion");
    /* turned in place: moved */
    place(w2, 12, 0, 5); w2[0] = 0.0f; w2[2] = -1.0f; w2[8] = 1.0f; w2[10] = 0.0f;
    CHECK(motion_compare(prev, w2, 20.0f) == MOTION_MOVED, "a turn in place did not count as moved");

    /* frame 3: only what frame 2 put is known; object 200 was not put in frame 2 by its second draw */
    motion_next(&s);
    motion_key(k, 100, 1, 36, 7);
    CHECK(!motion_find(&s, k), "a draw of the frame before last was found");
    motion_key(k, 100, 0, 36, 7);
    CHECK(motion_find(&s, k) != NULL, "frame 2's draw not found in frame 3");

    /* full: refused, and found ones stay right */
    motion_next(&s);
    for (i = 0; i < 70; i++) { place(w, (float)i, 0, 0); motion_key(k, 1000 + (uint32_t)i, 0, 3, 1); if (motion_put(&s, k, w) < 0) break; }
    CHECK(i == 64, "%d put before full, expected 64", i);
    motion_next(&s);
    motion_key(k, 1000 + 63, 0, 3, 1);
    prev = motion_find(&s, k);
    CHECK(prev && prev[0] == 1.0f && prev[12] == 63.0f, "the last one put before full is wrong");
    if (!fails) printf("ok\n");
    return fails != 0;
}
