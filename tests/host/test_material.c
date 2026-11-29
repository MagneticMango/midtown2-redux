/* sources:
 * The physical materials' plain logic (research 89): off gives all zeros; the specular for
 * one light, integrated over every direction of the light, is the directional albedo the
 * shader takes for the surroundings (so what is taken from the diffuse light is what the
 * specular throws back), and never more than all the light; a low sun ahead makes a sheen on
 * asphalt it does not make seen from above or with the sun behind; metal's highlight is
 * stronger and narrower than asphalt's; no sun's light at night, in fog and in rain, less
 * when cloudy; and the material classes from the game's texture names (the classes before
 * research 89 unchanged, the new ones only with the option's names on). */
#include "../../src/vkr/material.h"
#include "../../src/modules/vkr_texnames.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* the game's lights as logged at the Golden Gate mark (research 88) */
static const float noon_travel[3] = { -0.22f, -0.84f, -0.49f }, noon_colour[3] = { 0.95f, 0.90f, 1.00f };
static const float night_travel[3] = { -0.46f, -0.38f, 0.80f }, night_colour[3] = { 0.40f, 0.60f, 1.00f };

/* the specular's albedo by brute force: (1 / pi) x the integral of mat_spec over the hemisphere of light directions */
static float albedo(float r, float f0, float nv)
{
    const int N = 400;
    float n[3] = { 0, 1, 0 }, v[3] = { sqrtf(1.0f - nv * nv), nv, 0 }, sum = 0.0f;
    int i, j;
    for (i = 0; i < N; i++) {
        float ct = (i + 0.5f) / N, st = sqrtf(1.0f - ct * ct); /* uniform in cos(theta): d(omega) = d(cos) d(phi) */
        for (j = 0; j < 2 * N; j++) {
            float ph = (j + 0.5f) / (2 * N) * 2.0f * MAT_PI, l[3] = { st * cosf(ph), ct, st * sinf(ph) };
            sum += mat_spec(n, v, l, r, f0) * (1.0f / N) * (2.0f * MAT_PI / (2 * N));
        }
    }
    return sum / MAT_PI;
}

/* the sun's specular on level ground seen from 1.5 m up, d metres ahead, the sun at height angle h (radians), ahead or behind */
static float ground_spec(float r, float d, float h, int ahead)
{
    float n[3] = { 0, 1, 0 }, v[3] = { -d, 1.5f, 0 }, l[3] = { ahead ? cosf(h) : -cosf(h), sinf(h), 0 }, len = sqrtf(d * d + 2.25f);
    v[0] /= len; v[1] /= len;
    return mat_spec(n, v, l, r, MAT_F0);
}

int main(void)
{
    float e[MAT_SLOTS][4];
    int i, j;

    /* off: all zero */
    mat_values(0.0f, noon_travel, noon_colour, 0, e);
    for (i = 0; i < MAT_SLOTS; i++) for (j = 0; j < 4; j++) CHECK(e[i][j] == 0.0f, "off: e[%d][%d] = %g", i, j, (double)e[i][j]);

    /* noon, clear: the sun's colour at a luminance of 1, towards the sun */
    mat_values(1.0f, noon_travel, noon_colour, 0, e);
    CHECK(e[0][0] == 1.0f && e[0][1] > 0.95f, "noon: strength %g, the sun's share %g", (double)e[0][0], (double)e[0][1]);
    CHECK(fabsf(0.2126f * e[1][0] + 0.7152f * e[1][1] + 0.0722f * e[1][2] - e[0][1]) < 1e-3f && e[1][2] > e[1][1], "noon: the sun's light %g %g %g", (double)e[1][0], (double)e[1][1], (double)e[1][2]);
    CHECK(e[2][1] > 0.8f && e[2][3] == 1.0f, "noon: the way to the sun %g %g %g", (double)e[2][0], (double)e[2][1], (double)e[2][2]);
    /* night (the moon), fog, rain: no sun's light; cloudy: some */
    mat_values(1.0f, night_travel, night_colour, 0, e);
    CHECK(e[1][0] + e[1][1] + e[1][2] < 0.05f && e[0][0] == 1.0f, "night: the sun's light %g %g %g", (double)e[1][0], (double)e[1][1], (double)e[1][2]);
    for (i = 2; i <= 3; i++) { mat_values(1.0f, noon_travel, noon_colour, i, e); CHECK(e[1][1] == 0.0f, "weather %d: the sun's light %g", i, (double)e[1][1]); }
    mat_values(1.0f, noon_travel, noon_colour, 1, e);
    CHECK(e[1][1] > 0.2f && e[1][1] < 0.5f, "cloudy: the sun's light %g", (double)e[1][1]);
    { float none[3] = { 0, 0, 0 }; mat_values(1.0f, none, noon_colour, 0, e); CHECK(e[0][0] == 1.0f && e[1][1] == 0.0f && e[2][3] == 0.0f, "no sun known"); }

    /* energy: the specular for one light, over every direction, is the albedo the shader uses for the surroundings, and below 1 */
    {
        const float rs[4] = { 0.38f, 0.55f, 0.72f, 0.85f }, nvs[4] = { 0.1f, 0.3f, 0.6f, 0.95f };
        float worst = 0.0f;
        for (i = 0; i < 4; i++)
            for (j = 0; j < 4; j++) {
                float brute = albedo(rs[i], MAT_F0, nvs[j]), fit = mat_env_albedo(MAT_F0, rs[i], nvs[j]);
                float brute_m = albedo(rs[i], 0.55f, nvs[j]), fit_m = mat_env_albedo(0.55f, rs[i], nvs[j]);
                CHECK(brute <= 1.0f && brute_m <= 1.0f && fit >= 0.0f && fit_m <= 1.0f, "r %g nv %g: %g %g", (double)rs[i], (double)nvs[j], (double)brute, (double)brute_m);
                /* (at a flat angle the fit is mostly lower than the integral: what is taken from the diffuse light is then less
                 * than the specular could throw back, never more than 0.02 above it) */
                if (nvs[j] >= 0.3f) {
                    CHECK(fabsf(brute - fit) < 0.02f, "dielectric r %g nv %g: integrated %.4f, the fit %.4f", (double)rs[i], (double)nvs[j], (double)brute, (double)fit);
                    CHECK(fabsf(brute_m - fit_m) < 0.12f, "metal r %g nv %g: integrated %.4f, the fit %.4f", (double)rs[i], (double)nvs[j], (double)brute_m, (double)fit_m);
                    if (fabsf(brute - fit) > worst) worst = fabsf(brute - fit);
                } else
                    CHECK(fit <= brute + 0.02f && fit_m <= brute_m + 0.02f, "r %g nv %g: the fit %.4f %.4f above the integral %.4f %.4f", (double)rs[i], (double)nvs[j], (double)fit, (double)fit_m, (double)brute, (double)brute_m);
            }
        printf("largest difference of the dielectric albedo from its fit: %.4f\n", (double)worst);
    }

    /* energy over the hemisphere: for light from all round (the surroundings) the diffuse that is
     * left plus the specular's albedo is at most 1 (a white surface), and the sun's light taken
     * from the diffuse is what its specular throws back in all directions (both within the fit) */
    {
        const float rs[3] = { mat_rough[MAT_ASPHALT], mat_rough[MAT_WALL], mat_rough[MAT_PAINTED] };
        for (i = 0; i < 3; i++)
            for (j = 1; j <= 9; j++) {
                float c = j / 10.0f, keep = mat_keep(1.0f, MAT_F0, rs[i], 0.0f, c, -1.0f, 0.0f, 1);
                CHECK(keep + mat_env_albedo(MAT_F0, rs[i], c) <= 1.0f + 1e-5f, "r %g nv %g: keep %g", (double)rs[i], (double)c, (double)keep);
                keep = mat_keep(1.0f, MAT_F0, rs[i], 0.0f, 0.5f, c, 1.0f, 0);
                CHECK(fabsf(1.0f - keep - albedo(rs[i], MAT_F0, c)) < (c >= 0.3f ? 0.02f : 0.05f), "r %g nl %g: the sun's share taken %g, thrown back %g", (double)rs[i], (double)c, (double)(1.0f - keep), (double)albedo(rs[i], MAT_F0, c));
            }
        CHECK(mat_keep(0.0f, MAT_F0, 0.7f, 0.0f, 0.5f, 0.5f, 1.0f, 1) == 1.0f, "strength 0 takes nothing");
        CHECK(mat_keep(1.0f, 0.55f, mat_rough[MAT_METAL], mat_metal[MAT_METAL], 0.5f, -0.2f, 1.0f, 1) < 0.55f, "metal keeps less diffuse light");
        CHECK(mat_keep(1.0f, 0.55f, mat_rough[MAT_METAL], mat_metal[MAT_METAL], 0.5f, -0.2f, 1.0f, 0) == 1.0f, "without the surroundings and the sun nothing is taken");
    }

    /* the sheen: asphalt 30 m ahead with the sun 12 degrees up ahead, against it seen from close by and with the sun behind */
    {
        float r = mat_rough[MAT_ASPHALT], h = 12.0f * MAT_PI / 180.0f;
        float ahead = ground_spec(r, 30.0f, h, 1), close = ground_spec(r, 1.0f, h, 1), behind = ground_spec(r, 30.0f, h, 0);
        printf("asphalt: the low sun ahead %.4f, from close by %.4f, behind %.4f\n", (double)ahead, (double)close, (double)behind);
        CHECK(ahead > 0.15f, "asphalt with the sun ahead: %g", (double)ahead);
        CHECK(ahead > 3.0f * close && ahead > 10.0f * behind, "asphalt: ahead %g, close %g, behind %g", (double)ahead, (double)close, (double)behind);
        /* metal: a stronger, narrower highlight */
        {
            float n[3] = { 0, 1, 0 }, v[3] = { 0.6f, 0.8f, 0 }, l[3] = { -0.6f, 0.8f, 0 }, off[3] = { -0.2f, 0.98f, 0 }, ol = sqrtf(mat_dot(off, off));
            float metal = mat_spec(n, v, l, mat_rough[MAT_METAL], 0.55f), road = mat_spec(n, v, l, r, MAT_F0);
            off[0] /= ol; off[1] /= ol;
            CHECK(metal > 10.0f * road, "the highlight: metal %g, asphalt %g", (double)metal, (double)road);
            CHECK(mat_spec(n, v, off, mat_rough[MAT_METAL], 0.55f) < 0.5f * metal, "metal's highlight is not narrow");
        }
        /* nothing from below, and nothing undefined where view and light are opposite */
        {
            float n[3] = { 0, 1, 0 }, v[3] = { 0.6f, 0.8f, 0 }, l[3] = { -0.6f, -0.8f, 0 }, s;
            CHECK(mat_spec(n, v, l, r, MAT_F0) == 0.0f, "a light from below");
            l[0] = -0.6f; l[1] = 0.8f; v[0] = 0.6f; v[1] = -0.8f; s = mat_spec(n, v, l, r, MAT_F0);
            CHECK(s == s && s >= 0.0f, "seen from below: %g", (double)s);
        }
    }

    /* the names: the classes before research 89 as they were (with or without the option's names), the new ones */
    {
        static const struct { const char *name; uint32_t before, now; } t[] = {
            { "s_ocean-0010", VKR_MAT_WATER, VKR_MAT_WATER }, { "S_POND-0003", VKR_MAT_WATER, VKR_MAT_WATER }, { "s_thames-0001", VKR_MAT_WATER, VKR_MAT_WATER },
            { "s_glass_light", VKR_MAT_GLASS, VKR_MAT_GLASS }, { "glass_light", VKR_MAT_GLASS, VKR_MAT_GLASS }, { "s_bigwin", VKR_MAT_NONE, VKR_MAT_NONE },
            { "r4_f", VKR_MAT_GROUND, VKR_MAT_GROUND }, { "r4_rails_f", VKR_MAT_GROUND, VKR_MAT_GROUND }, { "rinter_f", VKR_MAT_GROUND, VKR_MAT_GROUND },
            { "rxwalk_f", VKR_MAT_GROUND, VKR_MAT_GROUND }, { "swalk_inter_f", VKR_MAT_GROUND, VKR_MAT_GROUND }, { "s_concrt", VKR_MAT_GROUND, VKR_MAT_GROUND },
            { "s_grass2mud", VKR_MAT_EARTH, VKR_MAT_EARTH }, { "roof", VKR_MAT_NONE, VKR_MAT_NONE },
            /* research 109: unpaved ground (mud, dirt, gravel) is ground without paint: its brown was taken for yellow road paint */
            { "s_grassndirt", VKR_MAT_EARTH, VKR_MAT_EARTH }, { "r2_dirtwalk_f", VKR_MAT_EARTH, VKR_MAT_EARTH }, { "r2_dirt_walk", VKR_MAT_EARTH, VKR_MAT_EARTH },
            { "r1_gravel128_l", VKR_MAT_EARTH, VKR_MAT_EARTH }, { "s_grass", VKR_MAT_GROUND, VKR_MAT_GROUND }, { "vp4x4_mud_bk", VKR_MAT_NONE, VKR_MAT_NONE },
            { "palm_frond", VKR_MAT_PALM, VKR_MAT_PALM }, { "treebark", VKR_MAT_PLANT, VKR_MAT_PLANT }, { "p_tree_big", VKR_MAT_PLANT, VKR_MAT_PLANT },
            { "s_metalpole", VKR_MAT_NONE, VKR_MAT_METAL }, { "t_pole", VKR_MAT_NONE, VKR_MAT_METAL }, { "s_railing", VKR_MAT_NONE, VKR_MAT_METAL },
            { "tl_bridgerail_l", VKR_MAT_NONE, VKR_MAT_METAL }, { "sp_light", VKR_MAT_NONE, VKR_MAT_METAL }, { "sp_light_ni", VKR_MAT_NONE, VKR_MAT_NONE },
            { "s_rustmetalpole", VKR_MAT_NONE, VKR_MAT_NONE }, { "s_jersey_rail", VKR_MAT_NONE, VKR_MAT_NONE }, { "s_conc_rail", VKR_MAT_NONE, VKR_MAT_NONE },
            { "p_stop2_f", VKR_MAT_NONE, VKR_MAT_PAINTED }, { "p_parkmeter_f", VKR_MAT_NONE, VKR_MAT_PAINTED }, { "s_stoplight_f", VKR_MAT_NONE, VKR_MAT_PAINTED },
            { "pl_ggbridge_rail_f", VKR_MAT_NONE, VKR_MAT_PAINTED }, { "p_banner03", VKR_MAT_NONE, VKR_MAT_NONE }, { "p_cardbord_f", VKR_MAT_NONE, VKR_MAT_NONE },
            { "sf_wall_brick03_blkfence_2_l", VKR_MAT_NONE, VKR_MAT_NONE }, { "nf_gdelli_sign_f", VKR_MAT_NONE, VKR_MAT_PAINTED },
            { "cl_chinagatesign_f", VKR_MAT_NONE, VKR_MAT_PAINTED }, { "p_lightpost_thames_card_l", VKR_MAT_NONE, VKR_MAT_METAL }, { "sw_stc_redbrick_nonbay_f", VKR_MAT_NONE, VKR_MAT_NONE },
            { "vppanozblue_bk", VKR_MAT_NONE, VKR_MAT_NONE }, { "vataxisign1", VKR_MAT_NONE, VKR_MAT_NONE }, { "va_cablecar_whl", VKR_MAT_NONE, VKR_MAT_NONE },
            { "", VKR_MAT_NONE, VKR_MAT_NONE },
        };
        for (i = 0; i < (int)(sizeof(t) / sizeof(t[0])); i++) {
            CHECK(texnames_material(t[i].name, 0) == t[i].before, "%s without the option's names: %u", t[i].name, (unsigned)texnames_material(t[i].name, 0));
            CHECK(texnames_material(t[i].name, 1) == t[i].now, "%s: %u", t[i].name, (unsigned)texnames_material(t[i].name, 1));
        }
        CHECK(texnames_material(NULL, 1) == VKR_MAT_NONE, "no name");
    }

    /* research 92: on rough dielectrics (walls, asphalt, grass) the specular brightens the
     * surface in its own colour, as much light as before; glossy ones and metal keep the light's colour */
    {
        float sun[3] = { 0.95f, 0.90f, 1.00f }, grass[3] = { 0.040f, 0.078f, 0.021f }, out[3];
        float lum = 0.2126f * sun[0] + 0.7152f * sun[1] + 0.0722f * sun[2], lo;
        int c;
        CHECK(mat_tint(0.85f, 0.0f) == 1.0f && mat_tint(0.76f, 0.0f) > 0.9f, "grass and walls, asphalt: tinted %g %g", (double)mat_tint(0.85f, 0.0f), (double)mat_tint(0.76f, 0.0f));
        CHECK(mat_tint(0.5f, 0.0f) == 0.0f && mat_tint(0.38f, 0.0f) == 0.0f && mat_tint(0.85f, 1.0f) == 0.0f, "road paint, painted, metal: the light's colour");
        mat_tinted(sun, grass, 1.0f, out);
        lo = 0.2126f * out[0] + 0.7152f * out[1] + 0.0722f * out[2];
        CHECK(fabsf(lo - lum) < 1e-4f, "as much light: %g against %g", (double)lo, (double)lum);
        for (c = 0; c < 3; c++) CHECK(fabsf(out[c] / out[1] - grass[c] / grass[1]) < 1e-4f, "in the grass's colour: channel %d %g against %g", c, (double)(out[c] / out[1]), (double)(grass[c] / grass[1]));
        mat_tinted(sun, grass, 0.0f, out);
        for (c = 0; c < 3; c++) CHECK(out[c] == sun[c], "untinted: the light's colour");
        grass[0] = grass[1] = grass[2] = 0.0f;
        mat_tinted(sun, grass, 1.0f, out);
        for (c = 0; c < 3; c++) CHECK(out[c] == sun[c], "a black surface: the light's colour, nothing divided by nothing");
    }

    { /* research 108: a surface turned down (a tunnel's ceiling) mirrors none of the surroundings;
       * a wall all of them; between, smoothly */
        float y;
        CHECK(mat_env_share(-1.0f) == 0.0f && mat_env_share(-0.7f) == 0.0f, "a ceiling mirrors nothing: %g", (double)mat_env_share(-1.0f));
        CHECK(mat_env_share(0.0f) == 1.0f && mat_env_share(1.0f) == 1.0f && mat_env_share(-0.1f) == 1.0f, "walls and the ground keep it all");
        for (y = -1.0f; y < 1.0f; y += 0.01f)
            CHECK(mat_env_share(y + 0.01f) >= mat_env_share(y), "rises with the surface turned up, at %g", (double)y);
        CHECK(mat_env_share(-0.35f) > 0.2f && mat_env_share(-0.35f) < 0.8f, "a slope half down: a part");
        CHECK(mat_keep_turned(1.0f, MAT_F0, 0.7f, 0.0f, 0.5f, -1.0f, 1.0f, 1, -1.0f) == 1.0f, "a ceiling keeps its diffuse light");
        CHECK(mat_keep_turned(1.0f, MAT_F0, 0.7f, 0.0f, 0.5f, -1.0f, 1.0f, 1, 0.0f) == mat_keep(1.0f, MAT_F0, 0.7f, 0.0f, 0.5f, -1.0f, 1.0f, 1), "a wall as before");
    }

    if (fails) return 1;
    printf("ok\n");
    return 0;
}
