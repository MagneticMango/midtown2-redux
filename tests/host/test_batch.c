/* sources:
 * Joining the city's draws (research 83): draws in the same state become one group, its
 * indices are the members' indices one after another in the order they were added, groups
 * come in the order of their first member, and two different states never share a group,
 * also when their hashes are the same (forced here with a hash that maps everything to a
 * few values). */
#define BATCH_TEST_WEAK_HASH 1
#include "../../src/vkr/batch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

enum { NDRAWS = 5000, NSTATES = 37, KEYW = 33 };

int main(void)
{
    static uint32_t indices[NDRAWS * 30], first[NDRAWS], count[NDRAWS], state[NDRAWS], keys[NSTATES][KEYW], out[NDRAWS * 30];
    static batch_item items[NDRAWS];
    static batch_group groups[NSTATES + 5];
    static int32_t table[1024];
    batch b;
    uint32_t i, n = 0, g, k, total = 0, used;
    int round;
    srand(5);
    for (i = 0; i < NSTATES; i++) for (k = 0; k < KEYW; k++) keys[i][k] = (uint32_t)rand();
    for (round = 0; round < 3; round++) { /* the same buffers again: nothing of the round before may remain */
        n = 0; total = 0;
        batch_begin(&b, groups, NSTATES + 5, items, NDRAWS, table, 1024);
        for (i = 0; i < NDRAWS; i++) {
            uint32_t c = 3 * (1 + (uint32_t)rand() % 9);
            first[i] = n; count[i] = c; state[i] = (uint32_t)rand() % (round == 2 ? 3 : NSTATES);
            for (k = 0; k < c; k++) indices[n + k] = (uint32_t)rand();
            n += c;
            CHECK(batch_add(&b, keys[state[i]], KEYW, first[i], c) >= 0, "draw %u refused", i);
            total += c;
        }
        used = batch_layout(&b, 100);
        CHECK(used == total, "round %d: %u indices laid out, %u added", round, used, total);
        batch_copy(&b, indices, out);
        /* every group: one state, members in order, first members in order */
        {
            uint32_t prev_first_member = 0, at = 100;
            for (g = 0; g < b.ngroups; g++) {
                const batch_group *gr = &b.groups[g];
                uint32_t s = 0xFFFFFFFFu, pos = gr->first, members = 0, firstm = 0xFFFFFFFFu;
                CHECK(gr->first == at, "group %u starts at %u, expected %u", g, gr->first, at);
                at += gr->count;
                for (i = 0; i < NDRAWS; i++) {
                    if (memcmp(keys[state[i]], gr->key, KEYW * 4)) continue;
                    if (s == 0xFFFFFFFFu) s = state[i];
                    if (firstm == 0xFFFFFFFFu) firstm = i;
                    CHECK(!memcmp(&out[pos - 100], &indices[first[i]], count[i] * 4), "group %u member %u: indices not where expected", g, i);
                    pos += count[i]; members++;
                }
                CHECK(pos == gr->first + gr->count, "group %u: members' indices %u, group holds %u", g, pos - gr->first, gr->count);
                CHECK(members == gr->members, "group %u: %u members found, it says %u", g, members, gr->members);
                CHECK(g == 0 || firstm > prev_first_member, "group %u comes before an earlier state's group", g);
                CHECK(gr->first_item == firstm, "group %u: first member %u, says %u", g, firstm, gr->first_item);
                prev_first_member = firstm;
            }
            {   /* each state appeared has exactly one group */
                uint32_t seen = 0;
                for (i = 0; i < NSTATES; i++) {
                    int has = 0, groups_of = 0;
                    for (k = 0; k < NDRAWS; k++) if (state[k] == i) { has = 1; break; }
                    for (g = 0; g < b.ngroups; g++) if (!memcmp(keys[i], b.groups[g].key, KEYW * 4)) groups_of++;
                    CHECK(groups_of == has, "state %u: %d groups", i, groups_of);
                    seen += (uint32_t)has;
                }
                CHECK(seen == b.ngroups, "%u states seen, %u groups", seen, b.ngroups);
            }
        }
    }
    /* full: more states than groups -> refused, and what was taken stays right */
    {
        static batch_group few[4];
        uint32_t ok = 0, refused = 0;
        batch_begin(&b, few, 4, items, NDRAWS, table, 1024);
        for (i = 0; i < 50; i++) { if (batch_add(&b, keys[i % NSTATES], KEYW, 0, 3) >= 0) ok++; else refused++; }
        CHECK(b.ngroups == 4 && refused > 0 && ok + refused == 50, "full table: %u groups, %u taken, %u refused", b.ngroups, ok, refused);
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
