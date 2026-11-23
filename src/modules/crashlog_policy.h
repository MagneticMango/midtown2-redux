/* Which exceptions the crash record writes down in full. Plain C (also built by the tests).
 *
 * The game catches some of its own faults and goes on ("Vehicle N biffed."), and one
 * fault tends to repeat at the same place. Counting every one against a single limit (as
 * it was: 40 in all) meant that a long session could use the limit up on those and leave
 * the fault that ends the game without a record. So: the first few at each place in
 * full, the rest at that place counted only; a place never seen before is always
 * recorded, up to a total that only keeps a runaway from filling the disk. */
#ifndef CRASHLOG_POLICY_H
#define CRASHLOG_POLICY_H

#define CRASH_PER_PLACE 3
#define CRASH_PLACES 128
#define CRASH_TOTAL 600

typedef struct { unsigned long place[CRASH_PLACES]; long times[CRASH_PLACES]; int places; long recorded, counted_only; } crash_policy;

/* 1 = write the record, 0 = count it only. *times: how often this place has faulted, this one included (0 if not tracked). */
static inline int crash_policy_ask(crash_policy *p, unsigned long place, long *times)
{
    int i;
    *times = 0;
    for (i = 0; i < p->places && p->place[i] != place; i++) {}
    if (i < p->places) {
        *times = ++p->times[i];
        if (p->times[i] > CRASH_PER_PLACE) { p->counted_only++; return 0; }
    } else if (p->places < CRASH_PLACES) {
        p->place[i] = place; p->times[i] = 1; p->places++;
        *times = 1;
    }
    if (p->recorded >= CRASH_TOTAL) { p->counted_only++; return 0; }
    p->recorded++;
    return 1;
}

#endif
