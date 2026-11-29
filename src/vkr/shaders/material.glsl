// The physical materials (research 89; enhanced option Materials, off as shipped): the
// same model as src/vkr/material.h, whose host test checks it. Included by modern.frag
// after env() and sunlight(); no screen differences in here (research 61): what needs them
// comes in as arguments.
//
// The city's dry surfaces keep the diffuse light the game gave them; on top of it a
// microfacet specular (GGX, Smith height-correlated, Schlick) for the sun and the lamps,
// and the reflection probe blurred by roughness for the surroundings. What the specular
// throws back of the surroundings is taken from the diffuse light (metal: nearly all of it).
// fr.mat (vkr_vk.c, frame_ubo; material.h, mat_values): [0] x strength (0 = off), y the
// sun's share; [1] xyz the sun's colour per unit of the game's light at a place (at a
// luminance of 1, x that share); [2] xyz the way to the sun, w 1 when known.

// per class (material.h, MAT_*): wall, asphalt, concrete, road paint, grass, bark, leaf, metal, painted
const float MAT_ROUGH[9] = float[9](0.85, 0.76, 0.82, 0.50, 0.85, 0.90, 0.55, 0.45, 0.38); // mat_rough
const float MAT_METAL[9] = float[9](0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 0.0); // mat_metal
const float MAT_SHARE[9] = float[9](1.0, 1.0, 1.0, 1.0, 0.05, 0.8, 0.3, 1.0, 1.0); // mat_share
const float MAT_PI = 3.14159265;

float mat_ggx(float nh, float a)
{
    float a2 = a * a, d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (MAT_PI * d * d);
}
float mat_vis(float nl, float nv, float a)
{
    float a2 = a * a;
    float gv = nl * sqrt(nv * nv * (1.0 - a2) + a2), gl = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-6);
}
vec3 mat_fresnel(vec3 f0, float vh) { float m = 1.0 - clamp(vh, 0.0, 1.0); return f0 + (1.0 - f0) * (m * m * m * m * m); }

// What one light adds per unit of its colour: pi x BRDF x cos (n, v towards the viewer, l towards the light: unit)
vec3 mat_spec(vec3 n, vec3 v, vec3 l, float r, vec3 f0)
{
    vec3 h = v + l;
    float nl = dot(n, l), hh = dot(h, h);
    if (nl <= 0.0 || hh < 1e-12) return vec3(0.0);
    h *= inversesqrt(hh);
    float nv = max(dot(n, v), 1e-4), a = max(r * r, 0.002);
    return MAT_PI * mat_ggx(clamp(dot(n, h), 0.0, 1.0), a) * mat_vis(nl, nv, a) * mat_fresnel(f0, dot(v, h)) * nl;
}

// The specular's directional albedo (Karis' fit to the split-sum table)
vec3 mat_env_albedo(vec3 f0, float r, float nv)
{
    vec4 q = r * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    float a004 = min(q.x * q.x, exp2(-9.28 * clamp(nv, 0.0, 1.0))) * q.x + q.y;
    return f0 * (-1.04 * a004 + q.z) + (1.04 * a004 + q.w);
}

// The probe round direction d, blurred over GGX's lobe for roughness r: the middle and two
// rings of four, the outer one at about the lobe's half width (the probe has no smaller levels).
vec3 mat_env(vec3 d, float r)
{
    vec3 side = normalize(cross(d, abs(d.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0))), over = cross(d, side);
    float w = r * r * 0.9;
    vec3 sum = env(d) * 0.2;
    for (int i = 0; i < 8; i++) {
        float t = float(i) * 0.7854;
        sum += env(normalize(d + (side * cos(t) + over * sin(t)) * (i % 2 == 0 ? w : 0.5 * w))) * 0.1;
    }
    return sum;
}

// The surface's roughness, metalness and share of the specular (x, y, z), from its material
// and its picture's colour: on the ground asphalt, concrete, road paint and grass blend as
// the picture does (no step between them), on plants trunk and leaf; a green surface of no
// known class is grass (some large ground pictures have no name the game gives: research 82).
vec3 mat_params(int flags, vec3 albedo, vec2 uv, float paint, vec3 seen)
{
    int k = (flags & 16384) != 0 ? 7 : (flags & 32768) != 0 ? 8 : (flags & 4096) != 0 ? 5 : 0;
    vec3 p = vec3(MAT_ROUGH[k], MAT_METAL[k], MAT_SHARE[k]);
    float green = smoothstep(1.08, 1.25, seen.g / max(max(seen.r, seen.b), 1e-3)); // (research 92: by the colour as drawn, a ratio: the grass at the mark gets its green from the game's vertex colours, its picture alone is nearly grey, and it took asphalt's sheen; drawn it is 41 73 22, grey asphalt near 1)
    if ((flags & 2048) != 0) {
        float paved = smoothstep(0.40, 0.50, dot(textureLod(tex, uv, 3.0).rgb, vec3(0.299, 0.587, 0.114))); // (as the ground's grain tells concrete)
        p = mix(vec3(MAT_ROUGH[1], 0.0, MAT_SHARE[1]), vec3(MAT_ROUGH[2], 0.0, MAT_SHARE[2]), paved);
        p = mix(p, vec3(MAT_ROUGH[3], 0.0, MAT_SHARE[3]), clamp(paint, 0.0, 1.0));
        p = mix(p, vec3(MAT_ROUGH[4], 0.0, MAT_SHARE[4]), green);
        if ((flags & 65536) != 0) p = vec3(MAT_ROUGH[4], 0.0, MAT_SHARE[4]); // unpaved ground (mud, dirt, gravel): as rough as grass, no asphalt's or paint's sheen (research 109)
    } else if (k == 5)
        p = mix(p, vec3(MAT_ROUGH[6], 0.0, MAT_SHARE[6]), green);
    else if (k == 0) // green on a wall or a surface without a known name (the large ground pictures, hedges): grass
        p = mix(p, vec3(MAT_ROUGH[4], 0.0, MAT_SHARE[4]), green);
    return p;
}

// The materials for one pixel. c: the surface's colour (display values), its diffuse light
// is lessened by what the specular takes; lamps: the lamps' diffuse light (linear), the same,
// and the specular is added to it (light added in linear light: dimmed by the haze and laid
// over a blended layer by its amount, as the lamps' is). n: the surface's direction, facing
// the camera; view: from the camera; sunvis: how much of the sun reaches (the shadow map, 1
// without it); amount: what share of the model applies (glass from the maps and wet ground
// less); light: the game's light here (display values, without the picture); fog: how much
// of the surface the game's fog leaves.
void mat_shade(inout vec3 c, inout vec3 lamps, int flags, vec3 albedo, vec2 uv, float paint, vec3 n, vec3 view, vec3 world, float sunvis, float light, float amount, float fog)
{
    vec3 p = mat_params(flags, albedo, uv, paint, c);
    float rough = p.x, metal = p.y, s = fr.mat[0].x * p.z * amount;
    vec3 v = -view;
    vec3 f0 = mix(vec3(0.04), clamp(albedo, vec3(0.04), vec3(1.0)), metal); // metal: its picture's colour in display values (a mid grey 0.55: about zinc)
    vec3 spec = vec3(0.0);
    float take = 0.0, take_sun = 0.0; // what the specular takes from the diffuse light: of the surroundings' (by the view), of the sun's (by the light)
    if (fr.mat[2].w > 0.0 && fr.mat[0].y > 0.0) {
        // The sun's light here: as bright as the game lights this place (light: display values;
        // the city's baked light varies from place to place), in the sun's colour.
        spec += fr.mat[1].rgb * pow(clamp(light, 0.0, 1.0), 2.2) * mat_spec(n, v, fr.mat[2].xyz, rough, f0) * sunvis;
        // what of the sun's light goes into the specular (in all directions) is not there for the diffuse light
        float nl = dot(n, fr.mat[2].xyz);
        if (nl > 0.0) take_sun = dot(mat_env_albedo(f0, rough, nl), vec3(0.2126, 0.7152, 0.0722)) * sunvis * fr.mat[0].y;
    }
    if (fr.misc.y > 0.0 && fr.misc.w > 0.0) { // the surroundings, where reflections are on
        float nv = max(dot(n, v), 1e-4);
        vec3 r = reflect(view, n);
        vec3 d = normalize(mix(n, r, (1.0 - rough) * (sqrt(1.0 - rough) + rough))); // (a rough lobe leans towards the normal; r and n are never opposite: n faces the viewer)
        vec3 fa = mat_env_albedo(f0, rough, nv);
        // a surface turned down (a tunnel's ceiling) mirrors nothing: the probe at the camera does
        // not show the floor below it, and its views' seams slid over the ceilings (research 108; material.h, mat_env_share)
        float turned = smoothstep(-0.6, -0.15, n.y); // MAT_ENV_DOWN, MAT_ENV_SIDE
        spec += mat_env(d, rough) * fa * turned;
        take = (metal + (1.0 - metal) * dot(fa, vec3(0.2126, 0.7152, 0.0722))) * turned; // (what is not mirrored is not taken from the diffuse light)
    }
    vec3 glint = vec3(0.0);
    if (fr.local.x > 0.0 && fr.local.y > 0.0 && (flags & 2048) != 0) { // the lamps' highlights on the ground (lights at places: street lamps, headlights)
        vec3 sum = vec3(0.0);
        int count = int(fr.local.x);
        for (int i = 0; i < count; i++) {
            vec3 to = lc.pos[i].xyz - world;
            float d2 = dot(to, to), r2 = lc.pos[i].w * lc.pos[i].w;
            if (d2 >= r2) continue;
            vec3 l = to * inversesqrt(max(d2, 1e-4));
            float edge = 1.0 - d2 / r2;
            float fall = edge * edge / (1.0 + d2 / (lc.col[i].w * lc.col[i].w));
            float cone = lc.dir[i].w > -1.0 ? smoothstep(lc.dir[i].w, mix(lc.dir[i].w, 1.0, lc.ext[i].y > 0.0 ? lc.ext[i].y : 0.4), dot(-l, lc.dir[i].xyz)) : 1.0;
            sum += lc.col[i].rgb * mat_spec(n, v, l, rough, f0) * (fall * cone);
        }
        sum *= fr.local.y;
        glint = sum / (1.0 + dot(sum, vec3(0.3, 0.5, 0.2)) / 12.0); // (levels off as the lamps' diffuse light does)
    }
    // Colour from the game, light from the model (research 92; material.h, mat_tint and
    // mat_tinted): on rough dielectrics the specular brightens the surface in its own colour,
    // as much light as before (the sun's white sheen at a grazing angle washed the grass out)
    float tint = clamp((rough - 0.6) / (0.75 - 0.6), 0.0, 1.0); // MAT_TINT_FROM, MAT_TINT_TO
    tint = tint * tint * (3.0 - 2.0 * tint) * (1.0 - metal);
    vec3 surf = pow(max(c, vec3(0.0)), vec3(2.2));
    float lsurf = dot(surf, vec3(0.2126, 0.7152, 0.0722));
    if (lsurf > 1e-6 && tint > 0.0) {
        spec = mix(spec, surf / lsurf * dot(spec, vec3(0.2126, 0.7152, 0.0722)), tint);
        glint = mix(glint, surf / lsurf * dot(glint, vec3(0.2126, 0.7152, 0.0722)), tint);
    }
    float keep = (1.0 - min(s * take, 1.0)) * (1.0 - min(s * take_sun, 1.0)); // the diffuse light that is left
    c *= pow(keep, 1.0 / 2.2); // (c is in display values)
    // The lamps' highlights are kept below a third of the light the lamps give the place (their
    // diffuse light): at full strength a lamp close over rough ground made the street white and
    // the night much brighter (research 89).
    glint = min(glint * s * fog * 0.5, 0.3 * lamps);
    lamps = lamps * keep + spec * s * fog + glint;
}
