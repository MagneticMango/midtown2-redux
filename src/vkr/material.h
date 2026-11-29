/* Plain logic of the physical materials (research 89; enhanced option Materials, off as
 * shipped): what the processor works out for them each frame, and the reflectance model
 * modern.frag (material.glsl) uses, written out here once more for the host test.
 *
 * The city's dry surfaces keep their diffuse light as the game baked or lit it; on top of it
 * they get a microfacet specular: GGX (Trowbridge-Reitz) distribution, Smith's
 * height-correlated masking, Schlick's Fresnel. For the sun: its colour as the frame takes it
 * (the brightest light travelling downward, research 88), as bright as the game lights the
 * place (the city's vertex light, a lit object's light over its colour; in linear light:
 * irradiance pi x that, so that a white diffuse surface in the same light shows what the
 * game shows; the city's baked light varies, near the sun's colour on the open ground at
 * the Golden Gate mark and 0.5 to 0.8 of it on the buildings there, seen in a test view,
 * research 89). For the
 * surroundings: the reflection probe, blurred by roughness (taps in a cone; the probe has no
 * smaller levels), times the specular's directional albedo (Karis' fit to the split-sum
 * table, "Physically Based Shading on Mobile", 2014). What the specular takes is taken from the
 * diffuse light (energy kept, as Kelemen and Szirmay-Kalos couple the two): the diffuse is
 * multiplied by 1 - that albedo at the angle of view (where the surroundings are reflected;
 * metal: by nothing, it has no diffuse) and by 1 - the albedo at the sun's angle times the
 * sun's share (what of the sunlight goes into the specular is not scattered; added to keep
 * energy: at the Golden Gate mark it changed the picture's mean by less than 0.1 %, the
 * sun's sheen there lying in directions it averages over, research 89).
 *
 * The lamps (lights at places, research 50) make highlights on the ground only, at half the
 * model's strength and never more than 0.3 times the lamps' own diffuse light at the place:
 * at full strength on every surface the night at the Golden Gate mark was 39 % brighter and
 * metal poles under their own lamps white, with the lamps' diffuse light as the limit still
 * 5 % brighter (research 89). The moon makes none.
 *
 * Per class (MAT_* below): roughness (perceptual; GGX's alpha is its square), metalness,
 * reflectance head-on of a dielectric (0.04: stone, asphalt, paint, leaves) and how much of
 * the specular a class has (grass and leaves less: a lawn is mostly gaps and shade). Street
 * metal is weathered: metalness 0.5, half of it still scatters as a film of oxide and dirt
 * does (fully metallic, a lamp's arm mirrored the sunlit lawn below the camera dark green;
 * the probe is taken at the camera, research 89). Metal
 * takes its reflectance from the texture's colour in display values (a mid grey of 0.55 is
 * about zinc's 0.56). The classes are told in the shader: from the draw's material (the
 * game's texture name, src/modules/vkr_texnames.h) and kind, and on the ground and plants
 * from the picture's colour at the place (asphalt, concrete, road paint, grass; trunk, leaf).
 *
 * What the renderer passes to the shaders (frame_ubo.mat, MAT_SLOTS values of four):
 *   [0] x = strength (MaterialShine; 0 = off: modern.frag leaves the picture alone), y = the
 *       sun's share (daylight x how much of it the weather lets through), zw = 0
 *   [1] xyz = the sun's colour for the specular, per unit of the game's light at a place (linear,
 *       brought to a luminance of 1, x that share; mat_spec holds the pi), w = 0
 *   [2] xyz = the way to the sun (unit), w = 1 when known
 * No allocation, no state of its own. */
#ifndef VKR_MATERIAL_H
#define VKR_MATERIAL_H
#include <math.h>
#include <string.h>
#include "sky.h"

#define MAT_SLOTS 3
#define MAT_PI 3.14159265f
/* the classes the shader tells apart, and their values (the same table is in material.glsl) */
enum { MAT_WALL, MAT_ASPHALT, MAT_CONCRETE, MAT_PAINT, MAT_GRASS, MAT_BARK, MAT_LEAF, MAT_METAL, MAT_PAINTED, MAT_CLASSES };
static const float mat_rough[MAT_CLASSES] = { 0.85f, 0.76f, 0.82f, 0.50f, 0.85f, 0.90f, 0.55f, 0.45f, 0.38f };
static const float mat_metal[MAT_CLASSES] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 0.0f };
static const float mat_share[MAT_CLASSES] = { 1.0f, 1.0f, 1.0f, 1.0f, 0.05f, 0.8f, 0.3f, 1.0f, 1.0f };
#define MAT_F0 0.04f

static inline float mat_clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float mat_dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* GGX's distribution of microfacet normals at cos(angle to the half vector) nh; a = roughness squared */
static inline float mat_ggx(float nh, float a)
{
    float a2 = a * a, d = nh * nh * (a2 - 1.0f) + 1.0f;
    return a2 / (MAT_PI * d * d);
}
/* Smith's height-correlated masking and shadowing, divided by 4 nl nv (the "visibility") */
static inline float mat_vis(float nl, float nv, float a)
{
    float a2 = a * a;
    float gv = nl * sqrtf(nv * nv * (1.0f - a2) + a2), gl = nv * sqrtf(nl * nl * (1.0f - a2) + a2);
    return 0.5f / (gv + gl > 1e-6f ? gv + gl : 1e-6f);
}
static inline float mat_fresnel(float f0, float vh) { float m = 1.0f - mat_clampf(vh, 0.0f, 1.0f); return f0 + (1.0f - f0) * m * m * m * m * m; }

/* What one light adds per unit of its colour (the colour of a white diffuse surface facing
 * it: irradiance / pi): pi x BRDF x cos. n, v (towards the viewer), l (towards the light):
 * unit. r: perceptual roughness. */
static inline float mat_spec(const float n[3], const float v[3], const float l[3], float r, float f0)
{
    float h[3] = { v[0] + l[0], v[1] + l[1], v[2] + l[2] }, hl = sqrtf(mat_dot(h, h)), nl = mat_dot(n, l), nv = mat_dot(n, v), a, nh, vh;
    if (nl <= 0.0f || hl < 1e-6f) return 0.0f;
    nv = nv > 1e-4f ? nv : 1e-4f;
    h[0] /= hl; h[1] /= hl; h[2] /= hl;
    a = r * r; a = a > 0.002f ? a : 0.002f;
    nh = mat_clampf(mat_dot(n, h), 0.0f, 1.0f); vh = mat_dot(v, h);
    return MAT_PI * mat_ggx(nh, a) * mat_vis(nl, nv, a) * mat_fresnel(f0, vh) * nl;
}

/* The specular's directional albedo: how much of the light from all around a surface throws
 * back towards the viewer (Karis' fit), for reflectance head-on f0. */
static inline float mat_env_albedo(float f0, float r, float nv)
{
    float c0[4] = { -1.0f, -0.0275f, -0.572f, 0.022f }, c1[4] = { 1.0f, 0.0425f, 1.04f, -0.04f }, q[4], a004;
    int i;
    for (i = 0; i < 4; i++) q[i] = r * c0[i] + c1[i];
    a004 = fminf(q[0] * q[0], exp2f(-9.28f * mat_clampf(nv, 0.0f, 1.0f))) * q[0] + q[1];
    return f0 * (-1.04f * a004 + q[2]) + (1.04f * a004 + q[3]);
}

/* The diffuse light that is left (0..1) when the specular takes its share: strength s x the
 * class's share, view and sun angles nv, nl (cosines; nl <= 0: the sun takes nothing), the
 * sun's share (mat_values [0].y, x how much of it reaches), env: the surroundings are reflected. */
static inline float mat_keep(float s, float f0, float r, float metal, float nv, float nl, float sun, int env)
{
    float take = env ? metal + (1.0f - metal) * mat_env_albedo(f0, r, nv) : 0.0f;
    float take_sun = nl > 0.0f ? mat_env_albedo(f0, r, nl) * sun : 0.0f;
    return (1.0f - fminf(s * take, 1.0f)) * (1.0f - fminf(s * take_sun, 1.0f));
}

/* How much of the surroundings a surface mirrors by how it is turned: ny, the up part of its
 * direction (facing the camera). A surface turned down (a tunnel's or an underpass's ceiling,
 * a bridge's underside) mirrors none (research 108): what it would see is the floor below it,
 * which the probe, taken at the camera, shows from elsewhere; the seams between the probe's
 * six views slid over the ceilings as triangles while one drove. Walls and the ground keep it all. */
#define MAT_ENV_DOWN -0.6f
#define MAT_ENV_SIDE -0.15f
static inline float mat_env_share(float ny)
{
    float t = mat_clampf((ny - MAT_ENV_DOWN) / (MAT_ENV_SIDE - MAT_ENV_DOWN), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/* mat_keep for a surface turned by ny: what is not mirrored is not taken from its diffuse light. */
static inline float mat_keep_turned(float s, float f0, float r, float metal, float nv, float nl, float sun, int env, float ny)
{
    float take = env ? (metal + (1.0f - metal) * mat_env_albedo(f0, r, nv)) * mat_env_share(ny) : 0.0f;
    float take_sun = nl > 0.0f ? mat_env_albedo(f0, r, nl) * sun : 0.0f;
    return (1.0f - fminf(s * take, 1.0f)) * (1.0f - fminf(s * take_sun, 1.0f));
}

/* Colour from the game, light from the model (research 92; the owner, 2026-11-27: with the
 * effects on the colours were washed out). On rough dielectrics (walls, asphalt, grass: the
 * game's pictures, their light baked in) the specular's light brightens the surface in its
 * own colour; measured at the Golden Gate mark, the sun's white sheen at a grazing angle took
 * 8 % of the grass's colour and more of the hill's. Glossy surfaces (road paint, painted
 * things) and metal keep the light's colour. mat_tint: how much is tinted, by roughness r and
 * metalness; mat_tinted: the specular spec (linear) in the colour of surf (linear), as much
 * light (luminance) as before; a black surface leaves it as it was. */
#define MAT_TINT_FROM 0.6f
#define MAT_TINT_TO 0.75f
static inline float mat_tint(float r, float metal)
{
    float t = mat_clampf((r - MAT_TINT_FROM) / (MAT_TINT_TO - MAT_TINT_FROM), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t) * (1.0f - metal);
}
static inline void mat_tinted(const float spec[3], const float surf[3], float tint, float out[3])
{
    float ls = 0.2126f * spec[0] + 0.7152f * spec[1] + 0.0722f * spec[2], lc = 0.2126f * surf[0] + 0.7152f * surf[1] + 0.0722f * surf[2];
    int i;
    for (i = 0; i < 3; i++) out[i] = lc > 1e-6f ? spec[i] + (surf[i] / lc * ls - spec[i]) * tint : spec[i];
}

/* Everything the shaders get for one view. strength: MaterialShine (0 = off: every value 0);
 * travel, colour: the game's sun (research 88); weather: 0 clear ... 3 raining (-1 not known: clear). */
static inline void mat_values(float strength, const float travel[3], const float colour[3], int weather, float (*e)[4] /* MAT_SLOTS rows */)
{
    float len = sqrtf(mat_dot(travel, travel)), unit[3], day, clear, sun, thick;
    int i;
    memset(e, 0, sizeof(float) * MAT_SLOTS * 4);
    if (!(strength > 0.0f)) return;
    e[0][0] = strength;
    if (len < 1e-6f) return; /* no sun known: the surroundings only */
    for (i = 0; i < 3; i++) unit[i] = travel[i] / len;
    day = sky_daylight(unit, colour); /* (the moon's light makes no highlights: at night the city's light is the lamps') */
    sky_weather(weather, &clear, &sun, &thick);
    e[0][1] = day * sun;
    {
        float lin[3] = { sky_linear(colour[0]), sky_linear(colour[1]), sky_linear(colour[2]) }, l = sky_lum(lin);
        for (i = 0; i < 3; i++) { e[1][i] = l > 1e-6f ? lin[i] / l * e[0][1] : 0.0f; e[2][i] = -unit[i]; }
    }
    e[2][3] = 1.0f;
}

#endif
