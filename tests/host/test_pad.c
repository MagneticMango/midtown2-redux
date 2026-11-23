/* sources:
 * The pad module's decisions (src/modules/pad_policy.h). */
#include "../../src/modules/pad_policy.h"
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    unsigned retry[4] = { 0, 0, 0, 0 }, t;
    int asked = 0;

    /* A steering wheel is the player's own choice of controller: a pad that is also
     * plugged in must not take its place. (DirectInput 5 to 7: type 4 joystick, subtype in
     * the next byte, 6 = wheel; DirectInput 8: type 0x16 driving.) */
    CHECK(pad_is_wheel(0x0604), "a DirectInput 5 wheel");
    CHECK(pad_is_wheel(0x10604), "a wheel with flag bits above");
    CHECK(pad_is_wheel(0x0216), "a DirectInput 8 driving device");
    CHECK(!pad_is_wheel(0x0304), "a game pad is no wheel");
    CHECK(!pad_is_wheel(0x0104), "a plain joystick is no wheel");
    CHECK(!pad_is_wheel(0x0215), "a DirectInput 8 game pad is no wheel");
    CHECK(!pad_is_wheel(0), "nothing known");

    /* An empty controller slot is asked again only after two seconds (asking costs
     * milliseconds on Windows, and it was asked in every frame); a connected one always. */
    for (t = 0; t < 10000; t += 10) if (pad_slot_due(t, &retry[0])) { asked++; pad_slot_answer(t, &retry[0], 0); }
    CHECK(asked == 5, "an empty slot was asked %d times in 10 s", asked);
    asked = 0;
    for (t = 0; t < 1000; t += 10) if (pad_slot_due(t, &retry[1])) { asked++; pad_slot_answer(t, &retry[1], 1); }
    CHECK(asked == 100, "a connected slot was asked %d times of 100", asked);
    pad_slot_answer(5000, &retry[2], 0);
    CHECK(!pad_slot_due(6000, &retry[2]) && pad_slot_due(7000, &retry[2]), "due again after 2 s");
    retry[3] = 0xFFFFFF00u; /* the clock's counter runs over */
    CHECK(!pad_slot_due(0xFFFFFE00u, &retry[3]) && pad_slot_due(0x00000010u, &retry[3]), "the counter running over");

    /* a dead zone that leaves no travel would divide by nothing */
    CHECK(pad_deadzone(4000) == 4000 && pad_deadzone(-5) == 0 && pad_deadzone(32767) == 30000 && pad_deadzone(99999) == 30000, "dead zone limits");
    if (!fails) printf("ok\n");
    return fails != 0;
}
