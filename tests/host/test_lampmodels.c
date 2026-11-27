/* sources:
 * Which lamps shine all round (research 100): the lights on the Golden Gate bridge's cables
 * (model sp_light_white_f) and Chinatown's lanterns (sp_chinalight_f) are point lights, in
 * any case and with or without the game's version suffix; street lamps on arms
 * (sp_lightstreet_f, sp_lightstreet_rt_f, sp_lightbanrg_f, sp_lightpark_f), traffic lights
 * and unknown or empty names are not. */
#include "../../src/modules/lampmodels.h"
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    static const char *const round_[] = { "sp_light_white_f", "SP_LIGHT_WHITE_F", "sp_light_white", "sp_chinalight_f", "sp_chinalight_m" };
    static const char *const down[] = { "sp_lightstreet_f", "sp_lightstreet_rt_f", "sp_lightbanrg_f", "sp_lightpark_f", "sp_traflitdual_f",
                                        "sp_traflitsingle_f", "sp_light_whitewash", "", "sp_light", "light_white_f" };
    unsigned i;
    for (i = 0; i < sizeof(round_) / sizeof(round_[0]); i++) CHECK(lamp_model_round(round_[i]), "%s should shine all round", round_[i]);
    for (i = 0; i < sizeof(down) / sizeof(down[0]); i++) CHECK(!lamp_model_round(down[i]), "%s should not", down[i]);
    CHECK(!lamp_model_round(NULL), "no name");
    if (!fails) printf("ok\n");
    return fails != 0;
}
