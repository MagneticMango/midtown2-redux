/* sources: src/core/vtable.c
 * The record of vtable hooks: each replacement goes into a slot once, the original is
 * known to the caller before the slot is changed, and "full" is not "already there". */
#include "../../src/core/vtable.h"
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void *g_original;      /* what a hook's `real_...` pointer would be */
static int g_seen_at_write;   /* the original was already stored when the slot was written */
static int g_refuse;

static int write_slot(void **slot, void *value)
{
    if (g_refuse) return 0;
    g_seen_at_write = g_original == *slot; /* a call through the new slot would find its way on */
    *slot = value;
    return 1;
}

static int fn_a, fn_b, mine_a, mine_b;

int main(void)
{
    void *vt[4] = { &fn_a, &fn_b, &fn_a, &fn_b }, *other = NULL;
    static void *many[VHOOK_MAX + 1], *reps[VHOOK_MAX + 1];
    int i, r;

    r = vhook_install(&vt[0], &mine_a, &g_original, write_slot);
    CHECK(r == VHOOK_INSTALLED && vt[0] == (void *)&mine_a && g_original == (void *)&fn_a, "first install: %d", r);
    CHECK(g_seen_at_write, "the original was not stored before the slot was changed");

    g_original = &fn_b; /* (something else: a second install must leave it alone) */
    r = vhook_install(&vt[0], &mine_a, &g_original, write_slot);
    CHECK(r == VHOOK_ALREADY && g_original == (void *)&fn_b && vt[0] == (void *)&mine_a, "second install of the same hook: %d", r);

    r = vhook_install(&vt[0], &mine_b, &other, write_slot); /* another module on the same slot: chained */
    CHECK(r == VHOOK_INSTALLED && vt[0] == (void *)&mine_b && other == (void *)&mine_a, "second hook on a slot: %d", r);

    r = vhook_install(&vt[1], &mine_a, NULL, write_slot); /* a caller that does not want the original */
    CHECK(r == VHOOK_INSTALLED && vt[1] == (void *)&mine_a, "install without wanting the original: %d", r);

    g_refuse = 1; other = NULL;
    r = vhook_install(&vt[2], &mine_a, &other, write_slot);
    CHECK(r == VHOOK_FAILED && vt[2] == (void *)&fn_a, "a slot that cannot be written: %d", r);
    g_refuse = 0;
    r = vhook_install(&vt[2], &mine_a, &other, write_slot);
    CHECK(r == VHOOK_INSTALLED && other == (void *)&fn_a, "the same slot once it can be written (a failure must not be remembered as done): %d", r);

    for (i = 0; i < VHOOK_MAX + 1; i++) { many[i] = &fn_a; r = vhook_install(&many[i], &reps[i], NULL, write_slot); if (r != VHOOK_INSTALLED) break; }
    CHECK(r == VHOOK_FULL && i < VHOOK_MAX + 1 && many[i] == (void *)&fn_a, "a full table says so and changes nothing: %d at %d", r, i);
    CHECK(vhook_count() == VHOOK_MAX, "count %d", vhook_count());
    if (!fails) printf("ok\n");
    return fails != 0;
}
