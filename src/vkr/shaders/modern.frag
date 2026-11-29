#version 450
#extension GL_GOOGLE_include_directive : require // (noise.glsl, material.glsl: parts of this shader in files of their own)
// Modern mode. The picture is built in linear light in a target with headroom above white
// and brought to the screen by post.frag.
//
// The game's colours, lights and materials were made for arithmetic on display values, so
// a surface's own colour is still worked out that way (the same formula as the original
// look, but per pixel) and then converted. What happens
// between surfaces (blending, edge smoothing) happens in linear light.
layout(push_constant) uniform Draw {
    mat4 world;
    vec4 diffuse;
    vec4 ambient_ref;
    vec4 emissive_flags;
    vec4 depth;
} dr;
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;
    mat4 light;        // world -> the sun's view of the shadowed area
    vec4 sun;          // the way sunlight travels; w = strength of its shadows, 0 = none
    vec4 cam;          // where the camera is; w = how far from it shadows reach
    vec4 proj;
    vec4 ao;
    vec4 rect;
    vec4 misc;         // x = how wet the ground is (rain), y = strength of reflections (0 = off, 2 = show them alone), z = time in seconds, w = 1: the sky map is there
    vec4 viewrot[3];
    vec4 vp;
    vec4 local;        // x = number of lights at places for this view, y = their strength, z = rain rings on standing water (0 = none), w = surface detail (0 = none)
    vec4 relief;       // x = metres the windows marked in the maps sit back in the wall (0 = flat), y = grain on the ground (0 = none)
    vec4 ground;       // x = metres the joints between pavement slabs are deep, y = wheel tracks on roads, z = rain water gathers in tracks and joints, w = grass blades' height
    vec4 plants;       // x = wind, y = made-up detail on trunks, z = time in seconds
    vec4 test;
    mat4 prevviewproj;
    vec4 motion;
    vec4 taa;
    vec4 enh[14];      // the enhanced options (vkr_vk.c, frame_ubo); here [3] the fog (src/vkr/fog.h), [5] to [11] the sky (src/vkr/sky.h)
    vec4 mat[3];       // the physical materials (research 89; src/vkr/material.h, material.glsl): [0].x = 0 when off
} fr;
layout(set = 0, binding = 7) uniform Local { // lights at places: street lamps, headlights
    vec4 count;
    vec4 pos[80];      // w = how far it reaches
    vec4 col[80];      // linear light; w = the distance at which it is down to half
    vec4 dir[80];      // the way it shines; w = cosine of half the opening angle, -1 = all round
    vec4 ext[80];      // x = how much a surface met at a flat angle still takes (headlights on the road); y = how much of the cone its side fades over (0: 0.4)
} lc;
layout(set = 0, binding = 1) uniform Lights {
    vec4 ambient;      // w = number of lights
    vec4 ldir[4];
    vec4 lcol[4];
} lt;
layout(set = 0, binding = 2) uniform sampler2DShadow shadowmap; // depth of the scene as the sun sees it
layout(set = 1, binding = 0) uniform sampler2D tex;
layout(set = 1, binding = 1) uniform sampler2D maps; // the texture's surface detail: rg = which way it faces, b = height, a = glass
layout(location = 0) in vec4 vcol;
layout(location = 1) in vec2 vuv;
layout(location = 2) in float vfog;
layout(location = 3) in vec3 vnrm;
layout(location = 4) in vec3 vworld;
layout(location = 0, index = 0) out vec4 outc;
layout(location = 0, index = 1) out vec4 outk; // per colour channel: how much of what is behind is covered (blended draws)

layout(set = 0, binding = 6) uniform sampler2D envmap; // the probe: sky and city around the camera, six square views side by side

// What lies in a direction of the world, seen from the camera. Without the probe: the haze colour.
vec3 env(vec3 d)
{
    if (fr.misc.w <= 0.0) return pow(fr.fogcolor.rgb, vec3(2.2));
    vec3 a = abs(d);
    float u, v, w; int f;
    if (a.x >= a.y && a.x >= a.z) { f = d.x > 0.0 ? 0 : 1; w = a.x; u = d.z; v = d.y; }
    else if (a.y >= a.z) { f = d.y > 0.0 ? 2 : 3; w = a.y; u = d.x; v = d.z; }
    else { f = d.z > 0.0 ? 4 : 5; w = a.z; u = d.x; v = d.y; }
    vec2 uv = clamp(vec2(u, v) / w * 0.5 + 0.5, vec2(1.5 / 512.0), vec2(1.0 - 1.5 / 512.0));
    return textureLod(envmap, (vec2(float(f % 3), float(f / 3)) + uv) / vec2(3.0, 2.0), 0.0).rgb;
}

#include "noise.glsl"

// The sky (research 88; an enhanced option): the same as src/vkr/sky.h, whose
// host test checks it. fr.enh[5].xyz the way to the sun; [6], [7], [8] Perez A B C D of
// brightness and colour, [9].xyz their E, [9].w and [10].xy the scales.
float sky_perez(vec4 k, float e, float ct, float g)
{
    float cg = cos(g);
    return (1.0 + k.x * exp(k.y / max(ct, 0.02))) * (1.0 + k.z * exp(k.w * g) + e * cg * cg);
}
vec3 sky_clear(vec3 v) // the clear sky in direction v, linear light
{
    float g = acos(clamp(dot(v, fr.enh[5].xyz), -1.0, 1.0));
    float Y = fr.enh[9].w * sky_perez(fr.enh[6], fr.enh[9].x, v.y, g);
    Y = fr.enh[11].w > 0.0 ? Y / (1.0 + Y / fr.enh[11].w) : 0.0; // rolled off towards the cap
    float x = fr.enh[10].x * sky_perez(fr.enh[7], fr.enh[9].y, v.y, g);
    float y = fr.enh[10].y * sky_perez(fr.enh[8], fr.enh[9].z, v.y, g);
    vec3 xyz = y > 1e-4 ? vec3(x / y * Y, Y, (1.0 - x - y) / y * Y) : vec3(0.0, Y, 0.0);
    vec3 rgb = mat3(3.2406, -0.9689, 0.0557, -1.5372, 1.8758, -0.2040, -0.4986, 0.0415, 1.0570) * xyz;
    return max(Y + (rgb - Y) * 1.3, vec3(0.0)); // SKY_SATURATION
}
vec3 sky_seen(vec3 v, vec3 fogl) // ... its colour near the horizon the game's haze colour (fogl, linear) at the model's brightness
{
    vec3 c = sky_clear(v);
    float lf = dot(fogl, vec3(0.2126, 0.7152, 0.0722)), near = 1.0 - smoothstep(0.0, 0.3, max(v.y, 0.0));
    return lf > 1e-6 ? mix(c, fogl / lf * dot(c, vec3(0.2126, 0.7152, 0.0722)), near) : c;
}
// Colour from the game, light from the model (research 92; sky.h, sky_shaped): the game's
// sky colour made brighter or darker as the model's brightness in direction v stands to it
// 10 degrees up at right angles to the sun.
vec3 sky_shaped(vec3 game, vec3 v)
{
    vec2 side = vec2(fr.enh[5].z, -fr.enh[5].x);
    side = dot(side, side) > 1e-12 ? side * inversesqrt(dot(side, side)) : vec2(1.0, 0.0); // (the sun overhead: any side)
    vec3 ref = vec3(side.x * 0.98481, 0.17365, side.y * 0.98481); // SKY_REF_SIDE, SKY_REF_UP
    float b = dot(sky_clear(ref), vec3(0.2126, 0.7152, 0.0722));
    float k = b > 1e-9 ? clamp(dot(sky_clear(v), vec3(0.2126, 0.7152, 0.0722)) / b, 0.5, 2.5) : 1.0; // SKY_SHAPE_LOW, SKY_SHAPE_HIGH
    return game * k;
}

// The distance fog reshaped (research 95; enhanced option Fog; src/vkr/fog.h, fog_seen, whose
// host test checks it): how much of a surface is seen, from the game's linear visibility and
// the surface's height. enh[3]: x strength (0 = the game's fog), y the low share.
float fog_seen(float game, float y)
{
    float f = 1.0 - clamp(game, 0.0, 1.0);
    if (fr.enh[3].x <= 0.0) return 1.0 - f;
    float late = pow(f, 1.0 + 2.0 * fr.enh[3].x); // FOG_LATE
    float low = exp(-max(y - 0.0, 0.0) / 60.0); // FOG_GROUND, FOG_THIN
    float h = late * (1.0 - fr.enh[3].y + fr.enh[3].y * low);
    h = mix(h, f, smoothstep(0.5, 0.75, f)); // FOG_GAME_FROM, FOG_GAME_TO: the game's fog again where it stops drawing (research 109)
    return 1.0 - clamp(max(h, smoothstep(0.8, 1.0, f)), 0.0, 1.0); // FOG_END_FROM: the end stays hidden
}

// 0 within the sun shadows' reach, 1 beyond it.
float beyond(vec3 where) { return smoothstep(0.8, 1.0, distance(where, fr.cam.xyz) / fr.cam.w); }

// How much of the sun reaches a point: 1 = all, 0 = none.
float sunlight(vec3 where, vec3 normal)
{
    vec4 lp = fr.light * vec4(where + normal * 0.05, 1.0); // a little off the surface, so it does not shade itself
    vec3 at = vec3(lp.xy * 0.5 + 0.5, lp.z);
    if (any(lessThan(at.xy, vec2(0.0))) || any(greaterThan(at.xy, vec2(1.0))) || at.z >= 1.0) return 1.0;
    float texel = 1.0 / float(textureSize(shadowmap, 0).x), lit = 0.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) lit += texture(shadowmap, vec3(at.xy + vec2(x, y) * texel, at.z)); // each a smoothed comparison
    lit /= 9.0;
    return mix(lit, 1.0, beyond(where)); // fade out where the map ends
}

#include "material.glsl"

void main()
{
    int flags = int(dr.emissive_flags.w);
    int kind = int(dr.depth.w);
    float vis = fog_seen(vfog, vworld.y); // how much the fog leaves of this surface (research 95: the game's, or reshaped)
    vec4 c = vcol;
    // How the place in the world and in the texture change from one screen pixel to the
    // next, taken here once for everything below. Taken inside a branch that only some
    // pixels enter, or after a pixel was dropped, these differences are undefined: a
    // graphics card may return anything at the edge of the branch (reported by the owner
    // on an Nvidia card: thin black lines where reflections and relief begin; not seen
    // on the AMD card the renderer was written on).
    vec3 wdx = dFdx(vworld), wdy = dFdy(vworld);
    vec3 geo = cross(wdx, wdy);
    vec3 geo_n = dot(geo, geo) > 1e-24 ? normalize(geo) : vec3(0.0, 1.0, 0.0); // the triangle's own direction
    vec2 tdx = dFdx(vuv), tdy = dFdy(vuv);
    // Sun shadows: on everything but the sky, the game's own shadows, glows, effects and
    // layers that add light. Blended surfaces take them too: the game draws everything
    // with a cut-out texture that way (trees, fences, many building fronts), and a
    // marking painted on a shaded road is in the shade as well.
    bool shadowed = fr.sun.w > 0.0 && (flags & 64) == 0 && kind != 1 && kind != 8 && kind != 9 && kind != 10;
    float sun = 1.0; // how much of the sun reaches this pixel
    vec3 flat_normal = vec3(0.0);
    if (shadowed) {
        flat_normal = geo_n;
        if (dot(flat_normal, fr.cam.xyz - vworld) < 0.0) flat_normal = -flat_normal;
        sun = mix(1.0, sunlight(vworld, flat_normal), fr.sun.w);
    }
    bool lit_here = false; // lit by the game's lights, the sun among them: its share is taken away in the shade
    // A wall of the city in the shade also takes the light the sunlit ground throws at it: of
    // the sun's light the shadow takes away, 32 % red, 27 % green, 19 % blue come back (warm:
    // the ground's colour), so the shade is lighter and less blue than on the ground (research
    // 93, the owner's choice). Most of the city's walls are lit by the game's lights (the path
    // below), the rest baked (the shade further down: 0.66 0.67 0.74 against 0.50 0.55 0.68,
    // the same amounts). Only the city's own draws: cars, poles and pedestrians stay as they were.
    float city_wall = kind == 2 ? 1.0 - abs(flat_normal.y) : 0.0; // (VKR_KIND_WORLD; used only where shadowed: flat_normal is set there)
    if ((flags & 1) != 0) {
        vec3 n = dot(vnrm, vnrm) > 0.0 ? normalize(vnrm) : vec3(0.0);
        vec4 diffuse = (flags & 16) != 0 ? vcol : dr.diffuse;
        vec3 l = dr.emissive_flags.rgb + lt.ambient.rgb * dr.ambient_ref.rgb;
        int count = int(lt.ambient.w);
        for (int i = 0; i < count; i++) {
            // In the sun's shadow its own light is missing; the other lights and the ambient light stay.
            bool is_sun = dot(lt.ldir[i].xyz, fr.sun.xyz) > 0.999;
            if (is_sun && dot(n, n) > 0.0) lit_here = true;
            float reaches = shadowed && is_sun ? sun : 1.0;
            vec3 back = shadowed && is_sun ? (1.0 - reaches) * city_wall * vec3(0.32, 0.27, 0.19) : vec3(0.0); // (the ground's light on a city wall in the shade: below)
            l += lt.lcol[i].rgb * diffuse.rgb * max(dot(n, -lt.ldir[i].xyz), 0.0) * (reaches + back);
        }
        // The game's lights add up to more than white on many surfaces and Direct3D cuts
        // that off. Without the cut those surfaces come out brighter than the original
        // shows them (seen: a lit floor in London, the car's bonnet).
        c = vec4(min(l, vec3(1.0)), diffuse.a);
    }
    // The surface's own colour without the game's lighting: what a lamp near by lights.
    vec3 own = (flags & 1) != 0 ? ((flags & 16) != 0 ? vcol.rgb : dr.diffuse.rgb) : ((flags & 2) != 0 ? vec3(1.0) : vcol.rgb);
    // Relief (walls and standing objects with a map): the glass the map marks sits back
    // in the wall. Seen at an angle, what lies deeper shifts against the wall's face: the
    // ray of sight is followed below the face until it meets the surface the map
    // describes, and the picture is taken from there.
    vec2 uv = vuv;
    vec2 uvdx = tdx, uvdy = tdy;
    float sunk = 0.0; // how deep the ray went, 0..1 of the full depth
    if (fr.relief.x > 0.0 && fr.local.w > 0.0 && (flags & 2) != 0 && (kind == 2 || kind == 3) && (flags & (64 | 1024 | 2048)) == 0) {
        vec3 rp1 = wdx, rp2 = wdy;
        vec3 rn = normalize(cross(rp1, rp2));
        vec3 rv = normalize(vworld - fr.cam.xyz);
        if (dot(rn, rv) > 0.0) rn = -rn;
        vec3 rc2 = cross(rp2, rn), rc1 = cross(rn, rp1);
        float det = dot(rp1, rc2);
        float into = max(-dot(rv, rn), 0.3); // (a flat angle would shift without end)
        vec3 along = (rv - rn * dot(rv, rn)) / into; // sideways per metre of depth
        if (abs(det) > 1e-12) {
            // how the texture place changes per metre along that way, times the full depth
            vec2 shift = vec2(dot(rc2 * uvdx.x + rc1 * uvdy.x, along), dot(rc2 * uvdx.y + rc1 * uvdy.y, along)) / det * fr.relief.x;
            if (dot(shift, shift) > 1e-10) {
                const int STEPS = 10;
                float layer = 1.0 / float(STEPS), at = 0.0, last = 0.0;
                float deep = smoothstep(0.2, 0.8, textureGrad(maps, uv, uvdx, uvdy).a), before = deep;
                vec2 here = uv;
                for (int i = 0; i < STEPS && at < deep; i++) {
                    last = at; before = deep;
                    at += layer; here += shift * layer;
                    deep = smoothstep(0.2, 0.8, textureGrad(maps, here, uvdx, uvdy).a);
                }
                if (at > 0.0) { // between the last two steps: where the ray crossed the surface
                    float a0 = before - last, a1 = at - deep;
                    float back = a0 + a1 > 1e-5 ? clamp(a1 / (a0 + a1), 0.0, 1.0) : 0.0;
                    here -= shift * layer * back;
                    sunk = at - layer * back;
                }
                uv = here;
            }
        }
    }
    // The ground's own map (made from the game's picture: vkr_ground.c): b = height, with
    // the joints between pavement slabs cut in as narrow grooves; r, g = how the surface
    // leans there; a = the lanes' wheel tracks. Seen at an angle the bottom of a joint
    // shifts against its edges: the ray of sight is followed down, as for the windows.
    float joint = 0.0, tracks = 0.0; // how deep in a joint (0..1), how much run over (0..1)
    vec2 jtilt = vec2(0.0);
    if ((flags & 2048) != 0 && (flags & 2) != 0 && (fr.ground.x > 0.0 || fr.ground.y > 0.0 || fr.ground.z > 0.0)) {
        if (fr.ground.x > 0.0) {
            vec3 rp1 = wdx, rp2 = wdy;
            vec3 rn = normalize(cross(rp1, rp2));
            vec3 rv = normalize(vworld - fr.cam.xyz);
            if (dot(rn, rv) > 0.0) rn = -rn;
            vec3 rc2 = cross(rp2, rn), rc1 = cross(rn, rp1);
            float det = dot(rp1, rc2);
            vec3 along = (rv - rn * dot(rv, rn)) / max(-dot(rv, rn), 0.25);
            if (abs(det) > 1e-12) {
                vec2 shift = vec2(dot(rc2 * uvdx.x + rc1 * uvdy.x, along), dot(rc2 * uvdx.y + rc1 * uvdy.y, along)) / det * fr.ground.x;
                const int JSTEPS = 6;
                float layer = 1.0 / float(JSTEPS), at = 0.0, last = 0.0;
                float deep = 1.0 - textureGrad(maps, uv, uvdx, uvdy).b, before = deep;
                vec2 here = uv;
                for (int i = 0; i < JSTEPS && at < deep; i++) {
                    last = at; before = deep;
                    at += layer; here += shift * layer;
                    deep = 1.0 - textureGrad(maps, here, uvdx, uvdy).b;
                }
                if (at > 0.0) {
                    float a0 = before - last, a1 = at - deep;
                    here -= shift * layer * (a0 + a1 > 1e-5 ? clamp(a1 / (a0 + a1), 0.0, 1.0) : 0.0);
                }
                uv = here;
            }
        }
        vec4 gm = textureGrad(maps, uv, uvdx, uvdy);
        if (fr.ground.x > 0.0) { joint = 1.0 - gm.b; jtilt = (gm.rg - 128.0 / 255.0) * 2.0; }
        tracks = gm.a;
    }
    vec3 albedo = own; // the picture's own colour, where there is one (the physical materials' metal takes it as its reflectance)
    // the game's light here (display values; the physical materials' sun is as bright): the city's vertex colours, a lit object's light over its colour
    float game_light = dot(c.rgb, vec3(0.299, 0.587, 0.114)) / ((flags & 1) != 0 ? max(dot(own, vec3(0.299, 0.587, 0.114)), 0.04) : 1.0);
    if ((flags & 2) != 0) { vec4 texel = textureGrad(tex, uv, uvdx, uvdy); c *= texel; own *= texel.rgb; albedo = texel.rgb; }
    c.rgb *= 1.0 - 0.18 * sunk; own *= 1.0 - 0.18 * sunk; // a recess takes a little less of the sky's light
    // Detail on the ground. The game's road, pavement and grass pictures cover metres with
    // a few dozen pixels: close to the camera they are a blur. Here that blur only gives
    // the colour; the surface itself is made up from the place in the world: a grain on
    // asphalt and concrete that is equally fine at every distance, road paint with a
    // clean edge, single blades of grass. What the surface is, is read from the picture's
    // colour at the place (one picture often holds road, kerb, pavement and a grass
    // strip). The sun lights the sides of the joints (from the ground's map).
    vec3 ground_n = vec3(0.0);
    float ground_paint = 0.0; // road paint at this place, 0..1
    if ((fr.relief.y > 0.0 || joint > 0.0 || tracks > 0.0) && (flags & 2048) != 0 && (flags & 2) != 0) {
        vec2 gp = vworld.xz;
        float glum = dot(own, vec3(0.299, 0.587, 0.114));
        float green = smoothstep(0.02, 0.10, own.g - max(own.r, own.b));
        bool earth = (flags & 65536) != 0; // unpaved ground: mud, dirt, gravel (research 109: their brown was taken for yellow paint)
        float paint = earth ? 0.0 : max(smoothstep(0.62, 0.8, glum), smoothstep(0.18, 0.3, own.r - own.b)) * (1.0 - green); // lane lines, kerb paint
        // light: concrete; dark: asphalt. Judged from the picture around the place (a
        // coarse level of it), not from the one pixel: a white line's soft edge passes
        // through concrete's grey, and concrete must not be taken for such an edge.
        float around = dot(textureLod(tex, uv, 3.0).rgb, vec3(0.299, 0.587, 0.114));
        float paved = smoothstep(0.40, 0.50, around);
        vec3 made = own;
        if (green < 0.999) {
            // Asphalt and concrete: a grain that looks equally fine at every distance (see
            // pixgrain). An earlier version drew stones of a fixed size, which showed near
            // the camera and were gone further out, and cracks as dark curves: the owner
            // found the first a pattern that appears and vanishes, the second unnatural.
            float fine = min(length(wdx), length(wdy)); // the pixel's short side: at a flat angle its long side is many times that
            // Wheel tracks along the lanes (from the ground's map): run smooth and a little
            // darker with rubber, more in some stretches than in others.
            float wear = tracks * fr.ground.y * (1.0 - paved) * (0.6 + 0.8 * patches(gp * 0.021 + 3.0));
            float a_shade = (1.0 + 0.30 * (1.0 - 0.6 * min(wear, 1.0)) * pixgrain(gp, fine));
            float c_shade = 1.0 + 0.17 * pixgrain(gp + 53.0, fine);
            float keep = 1.0 - 0.8 * paint * (1.0 - paved); // paint lies smooth over it
            made = own * mix(1.0, mix(a_shade, c_shade, paved), keep);
            // Road paint. In the game's picture a line is a few soft pixels wide: its edge
            // is a ramp from asphalt grey to white. Real paint has a clean edge, is the
            // brightest thing on the road, lies a little proud of it and wears off in
            // chips. The ramp is made steep, the paint brightened, chipped and raised.
            if (paved < 0.999 && !earth) { // on asphalt only
                bool yellow = own.r - own.b > 0.16;
                // (white: how far the place stands out from the picture around it, so that a plain grey surface, however light, is no line)
                float ramp = yellow ? clamp((own.r - own.b - 0.10) / 0.30, 0.0, 1.0) : clamp((glum - around - 0.05) / max(0.74 - around, 0.12), 0.0, 1.0);
                float edge = smoothstep(0.38, 0.62, ramp);
                float chips = clamp(0.5 - 1.6 * pixgrain(gp + 23.0, fine), 0.0, 1.0) * 0.35; // worn a little, evenly
                float on = edge * (1.0 - 0.75 * clamp(chips, 0.0, 1.0)) * (1.0 - paved);
                // where the ramp says "between", the picture's colour is a mix: pull it to one side
                float low = yellow ? 0.30 : max(around, 0.05);
                float before = mix(low, 0.80, ramp), after = mix(low, 0.80, edge);
                made *= mix(1.0, after / before, 1.0 - paved);
                vec3 fresh = yellow ? vec3(1.0, 0.78, 0.10) : vec3(0.96, 0.96, 0.93);
                float lit = max(dot(c.rgb, vec3(0.299, 0.587, 0.114)) / max(glum, 0.05), 0.0); // the game's light here
                made = mix(made, fresh * min(lit, 1.6) * (0.92 + 0.16 * patches(gp * 37.0)), on * 0.85);
                ground_paint = on;
            }
        }
        made = mix(own, made, min(fr.relief.y, 1.5));
        if (green > 0.001 && fr.ground.w > 0.0) {
            // Grass: single blades, each standing in its own small square of lawn, leaning its
            // own way, narrowing to a tip, dark at the foot and light at the tip. The lawn is
            // looked through from the top down in eight slices; seen at an angle each slice
            // shifts against the ground, so the blades stand. The squares are a few screen
            // pixels wide at every distance (two sizes blended), so far lawns show tufts
            // instead of a blur.
            vec3 gv = normalize(vworld - fr.cam.xyz);
            vec2 slide = gv.xz / max(-gv.y, 0.2);
            float gpx = max(min(length(wdx), length(wdy)), 1e-4);
            float level = log(max(gpx * 5.0 / 0.011, 1.0)) / log(2.5), lf = fract(level);
            vec3 tint = mix(vec3(0.80, 1.0, 0.62), vec3(1.18, 1.08, 0.70), patches(gp * 0.45 + 3.0)) * (0.85 + 0.3 * patches(gp * 1.9 + 7.0));
            vec3 lawn = vec3(0.0);
            for (int size = 0; size < 2; size++) {
                float square = 0.011 * pow(2.5, floor(level) + float(size));
                float tall = (0.05 + 2.2 * square) * fr.ground.w; // metres
                vec4 found = vec4(0.0); // xyz the blade's colour, w = 1: one was met
                for (int k = 7; k >= 0 && found.w < 0.5; k--) {
                    float up = (float(k) + 0.5) / 8.0;
                    for (int g = 0; g < 2 && found.w < 0.5; g++) {
                        vec2 q = (gp - slide * up * tall) / square + float(g) * vec2(0.5, 0.37);
                        vec2 id = floor(q), f = fract(q) - 0.5;
                        vec4 r = blade_hash(ivec2(id) + ivec2(size * 911 + g * 131));
                        float reach = 0.55 + 0.45 * r.w; // this blade's height, of the full
                        if (up > reach) continue;
                        float along = up / reach; // 0 foot, 1 tip
                        vec2 centre = (r.xy - 0.5) * 0.5 + (r.zw - 0.5) * 0.9 * along * along;
                        if (length(f - centre) < 0.30 * (1.0 - 0.85 * along))
                            found = vec4(mix(vec3(0.42, 0.50, 0.34), vec3(1.25, 1.45, 0.95), along) * (0.8 + 0.4 * r.x), 1.0);
                    }
                }
                vec3 c0 = found.w > 0.5 ? own * tint * found.rgb : own * vec3(0.36, 0.33, 0.24); // the earth between
                lawn += c0 * (size == 0 ? 1.0 - lf : lf);
            }
            made = mix(made, lawn, green * min(fr.ground.w, 1.0));
        }
        if (green < 0.999) made *= 1.0 - 0.11 * min(tracks * fr.ground.y * (1.0 - paved) * (0.6 + 0.8 * patches(gp * 0.021 + 3.0)), 1.5) * (1.0 - green) * (1.0 - paint);
        made *= 1.0 - 0.6 * joint; // little light reaches the bottom of a joint
        // (An earlier version lit the made-up surface by how its height changed from pixel
        // to pixel: a difference of a value worked out in branches, left out for the reason
        // given at the top.)
        if (dot(jtilt, jtilt) > 0.0004) { // the sides of a joint: one takes the sun, the other is in shade
            vec3 n0 = geo_n;
            if (dot(n0, fr.cam.xyz - vworld) < 0.0) n0 = -n0;
            vec3 p1 = wdx, p2 = wdy;
            vec3 c2 = cross(p2, n0), c1 = cross(n0, p1);
            vec3 tu = c2 * uvdx.x + c1 * uvdy.x, tv = c2 * uvdx.y + c1 * uvdy.y;
            float scale = inversesqrt(max(max(dot(tu, tu), dot(tv, tv)), 1e-12));
            ground_n = normalize(n0 + (tu * jtilt.x + tv * jtilt.y) * scale * min(fr.ground.x * 100.0, 3.0));
            if (fr.sun.w > 0.0) {
                vec3 toward = -fr.sun.xyz;
                made *= mix(1.0, clamp(max(dot(ground_n, toward), 0.0) / max(dot(n0, toward), 0.2), 0.45, 1.6), 0.8 * sun);
            }
        }
        vec3 factor = made / max(own, vec3(0.004));
        c.rgb *= factor; own = made;
    }
    if ((flags & 4) != 0 && c.a <= dr.ambient_ref.w) discard;
    if (shadowed && !lit_here) {
        // What the game lit beforehand (the city's vertex colours), or lights without the
        // sun (ambient light only, no normals), knows nothing of where
        // the sun stands: there the shade is darker and cooler, lit by the sky alone, and
        // a wall facing away from the sun is in the shade as well.
        // A cut-out surface (a leaf, a fence) is a thin card: lit from behind it is bright as well.
        float facing = dot(flat_normal, -fr.sun.xyz);
        if ((flags & 6) == 6 && (flags & 36) != 0) facing = abs(facing);
        float turned = smoothstep(0.0, 0.15, facing);
        // Beyond the sun shadows' reach the cast shadows end and the game's own light comes
        // back; the side turned away from the sun follows them, over a longer way (research 93:
        // the distant city at the Golden Gate mark, all turned away, was half as bright and blue)
        turned = mix(turned, 1.0, smoothstep(1.0, 3.0, distance(vworld, fr.cam.xyz) / max(fr.cam.w, 1.0)));
        float lit = mix(1.0, turned, fr.sun.w) * sun;
        c.rgb *= mix(mix(vec3(0.50, 0.55, 0.68), vec3(0.66, 0.67, 0.74), city_wall * fr.sun.w), vec3(1.0), lit); // (a city wall: see city_wall)
    }
    // The game's own flat shadows stay where the sun's do not reach: beyond the map's
    // range, and as far as the sun's are weak (overcast).
    if (kind == 8 && fr.sun.w > 0.0) c.a *= 1.0 - fr.sun.w * (1.0 - beyond(vworld));
    // How mirror-like the pixel is, for the reflection pass (kept in the picture's alpha):
    // car paint and glass always, ground that faces up when it rains, in puddles more
    // than between them, grass hardly. Wet ground is also darker.
    float mirror = 0.0;
    vec3 mirrored = vec3(0.0); // light from the sky map, added in linear light below
    bool solid_kind = kind != 1 && kind != 8 && kind != 9 && kind != 10;
    bool water = (flags & 256) != 0; // the sea, a river: told by the game's name for the texture
    if (fr.misc.y > 0.0 && solid_kind && (flags & 64) == 0) {
        float strength = min(fr.misc.y, 1.0) * vis;
        vec3 view = normalize(vworld - fr.cam.xyz);
        if (water) {
            // Water: a moving surface that shows the sky, more the flatter one looks at it,
            // and the sun as a glitter. Its own colour stays underneath, darker.
            // The surface: eight trains of waves from long swell to ripples, running in
            // different directions, bent by slow noise so that no pattern repeats. The slope
            // is worked out exactly; ripples too fine for their distance are faded out.
            float t = fr.misc.z, dist = distance(vworld, fr.cam.xyz);
            vec2 p = vworld.xz + 2.5 * vec2(patches(vworld.xz * 0.045), patches(vworld.zx * 0.045 + 9.0));
            // (research 107: the depth of the water and its finer chop, after the owner's look:
            // "flat tiles that move". WATER_CHOP: the finer ripples, WATER_GLOW: light through
            // the crests, WATER_DEPTH: deeper and darker looking down, darker troughs.)
            #define WATER_CHOP 1.0
            #define WATER_GLOW 1.0
            #define WATER_DEPTH 1.0
            vec2 slope = vec2(0.0);
            float height = 0.0; // metres above the mean surface, as far as the waves' sum goes
            float freq = 0.22, steep = 0.12, turn = 0.6;
            for (int i = 0; i < 8; i++) {
                vec2 d = vec2(cos(turn), sin(turn));
                float ph = dot(d, p) * freq + t * (0.9 + 0.55 * sqrt(freq * 9.0)) + float(i) * 1.7;
                float keep = 1.0 / (1.0 + dist * freq * 0.02);
                // sharpened crests: the slope of sin(ph) pushed towards the crest
                slope += d * steep * keep * cos(ph) * (1.0 + 0.35 * sin(ph));
                height += steep / freq * keep * sin(ph);
                freq *= 1.62; steep *= 0.93; turn += 2.2;
            }
            // The chop: twelve finer trains (4.8 m down to 20 cm) in scattered directions (the
            // golden angle apart), each at the speed deep water gives a wave of its length
            // (sqrt(g k)), over a place bent by its own noise. They break the swell's broad
            // smooth sheets into many small facets. Faded out sooner with distance than the swell.
            vec2 q = vworld.xz + 0.9 * vec2(patches(vworld.xz * 0.21 + 3.0), patches(vworld.zx * 0.21 + 5.0));
            float cfreq = 1.3, csteep = 0.05 * WATER_CHOP, cturn = 0.3;
            for (int i = 0; i < 12; i++) {
                vec2 d = vec2(cos(cturn), sin(cturn));
                float ph = dot(d, q) * cfreq + t * sqrt(9.81 * cfreq) + float(i) * 2.3;
                float keep = 1.0 / (1.0 + dist * cfreq * 0.05);
                slope += d * csteep * keep * cos(ph) * (1.0 + 0.5 * sin(ph));
                height += csteep / cfreq * keep * sin(ph);
                cfreq *= 1.33; csteep *= 0.9; cturn += 2.39996;
            }
            if (fr.local.z > 0.0) slope += rain_rings(vworld.xz, t) * 0.5 * fr.local.z / (1.0 + dist * 0.04); // rain on the water
            vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
            float facing = clamp(dot(-view, n), 0.0, 1.0);
            float amount = 0.02 + 0.98 * pow(1.0 - facing, 5.0);
            // far away the waves hide their far sides: less of a mirror, and of the sky higher up
            float flatness = smoothstep(20.0, 400.0, dist);
            amount = mix(amount, min(amount, 0.55), flatness);
            vec3 r = reflect(view, n);
            r = normalize(vec3(r.x, abs(r.y) + 0.25 * flatness, r.z));
            // moving water never shows a sharp picture: the mean over a small cone, wider up and down
            vec3 across = normalize(vec3(-r.z, 0.0, r.x));
            // (never from below the horizon: a ray going down there meets the next wave, and
            // the probe's ground under the horizon showed as dark outlines on the water)
            #define ABOVE(d) env(vec3((d).x, max((d).y, 0.035), (d).z))
            vec3 seen = vec3(0.0);
            for (int i = 0; i < 9; i++) { // nine heights (ripples tilt the surface mostly towards and away from the viewer), a little sideways
                float up = (float(i) - 3.0) * 0.016;
                seen += ABOVE(r + vec3(0.0, up, 0.0) + across * ((i % 3) - 1.0) * 0.02);
            }
            mirrored = seen / 9.0 * amount * strength;
            if (fr.sun.w > 0.0) {
                float glint = max(dot(r, -fr.sun.xyz), 0.0);
                mirrored += vec3(1.0, 0.95, 0.85) * (pow(glint, 500.0) * 12.0 + pow(glint, 40.0) * 0.35) * fr.sun.w * sun * strength;
            }
            // Under the mirror: the water's own colour, dark where one looks down into it,
            // lighter and greener on the slopes turned to the viewer; the game's texture
            // gives the hue and the time of day.
            // (the texture's own pattern, a still picture of waves, is left out: its mean colour only)
            vec3 mean = vec3(0.0);
            for (int i = 0; i < 4; i++) mean += textureLod(tex, vuv + vec2(0.37, 0.61) * float(i), 16.0).rgb * 0.25;
            vec3 lit = (flags & 2) != 0 ? vcol.rgb * mean : c.rgb;
            // (research 107, the owner's choice of three: the game's own colour at about its own
            // brightness, the waves' light and shade around it. Before, half of it was a fixed
            // blue-green and it came out at about 45 % of the game's brightness, so the sky's
            // mirror decided the colour: blue where the game's water is teal.)
            vec3 hue = lit;
            float shade = 0.85 + 0.3 * pow(1.0 - facing, 2.0) + 0.6 * clamp(dot(n.xz, -view.xz), 0.0, 1.0);
            // Depth (research 107): looking down into it the water is deeper, darker and less red;
            // the troughs darker; light passes through the crests turned to the viewer, lighter
            // and greener, more in sunshine.
            float crest = clamp(height / 0.9, -1.0, 1.0);
            float toward = clamp(dot(n.xz, -view.xz) * 3.0, 0.0, 1.0);
            shade *= 1.0 - WATER_DEPTH * (0.25 * facing * facing + 0.18 * max(-crest, 0.0));
            vec3 deep = mix(vec3(1.0), vec3(0.80, 0.97, 0.92), clamp(WATER_DEPTH * facing, 0.0, 1.0));
            float through = WATER_GLOW * max(crest, 0.0) * (0.35 + 0.65 * toward) * (0.5 + 0.5 * sun);
            vec3 glow = lit * vec3(0.55, 1.35, 1.05) * through * 0.6;
            c.rgb = (hue * deep * shade + glow) * (1.0 - 0.6 * amount);
        } else if (kind == 4 && (flags & 512) == 0) {
            // Traffic: simple models, paint and glass in one texture, normals not made for
            // this. Only a weak, soft sheen by each flat face, strongest at flat angles.
            vec3 n = geo_n;
            if (dot(n, view) > 0.0) n = -n;
            vec3 r = reflect(view, n);
            vec3 side = normalize(cross(r, abs(r.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0))), over = cross(r, side);
            vec3 sky = env(r) * 0.2;
            for (int i = 0; i < 8; i++) {
                float a = float(i) * 0.7854;
                sky += env(normalize(r + (side * cos(a) + over * sin(a)) * (i % 2 == 0 ? 0.35 : 0.18))) * 0.1;
            }
            float amount = 0.03 + 0.22 * pow(1.0 - clamp(dot(-view, n), 0.0, 1.0), 4.0);
            mirrored = sky * amount * strength;
        } else if (kind == 4) {
            // Vehicles: lacquer and glass show the sky map, by the surface's own direction
            // (smooth where the model has normals), the same whichever way the car points.
            vec3 n = dot(vnrm, vnrm) > 0.0 ? normalize(vnrm) : geo_n;
            if (dot(n, view) > 0.0) n = -n;
            // Lacquer is not a mirror: the mean of the sky over a small cone, and never more than about half.
            // A clear coat over the paint: a fairly sharp picture of the surroundings, weak seen
            // straight on and strong at flat angles, with its contrast raised (bright sky against
            // dark buildings is what makes lacquer look like lacquer), and the sun as a highlight.
            float base = fr.misc.x > 0.0 ? 0.07 : 0.05;
            float amount = base + (0.45 - base) * pow(1.0 - clamp(dot(-view, n), 0.0, 1.0), 4.0);
            vec3 r = reflect(view, n);
            vec3 side = normalize(cross(r, abs(r.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0))), over = cross(r, side);
            vec3 sky = env(r) * 0.28;
            for (int i = 0; i < 6; i++) {
                float a = float(i) * 1.0472;
                sky += env(normalize(r + (side * cos(a) + over * sin(a)) * 0.12)) * 0.12; // a used car's coat: not a mirror
            }
            float lum = dot(sky, vec3(0.2126, 0.7152, 0.0722));
            sky *= 1.2 * lum / (lum + 0.25) + 0.4;
            mirrored = sky * amount * strength;
            if (fr.sun.w > 0.0) mirrored += vec3(1.0, 0.96, 0.88) * (pow(max(dot(r, -fr.sun.xyz), 0.0), 200.0) * 1.5 + pow(max(dot(r, -fr.sun.xyz), 0.0), 24.0) * 0.12) * fr.sun.w * sun * strength;
            c.rgb *= 1.0 - 0.4 * amount; // what the coat throws back does not reach the paint
        }
        if (fr.misc.x > 0.0 && !water) {
            if (!shadowed) {
                flat_normal = geo_n;
                if (dot(flat_normal, fr.cam.xyz - vworld) < 0.0) flat_normal = -flat_normal;
            }
            // Wet ground is two things. Standing water: puddles with a clear outline, of all
            // sizes, where the ground is level or nearly; they mirror sharply and strongly.
            // Damp ground between them: a weak, drawn-out sheen, everywhere.
            // The reflection pass reads values above about 0.5 as standing water.
            float wet = fr.misc.x * smoothstep(0.75, 0.95, flat_normal.y);
            float level = smoothstep(0.955, 0.985, flat_normal.y);
            float water = 0.5 * patches(vworld.xz * 0.07) + 0.3 * patches(vworld.xz * 0.23 + 7.3) + 0.2 * patches(vworld.xz * 0.9 + 3.1);
            // rain water runs to where the ground is lowest: the lanes' wheel tracks, the joints between slabs
            water += fr.ground.z * (0.085 * tracks + 0.3 * joint - 0.02);
            float puddle = smoothstep(0.555, 0.60, water) * level;
            bool grass = c.g > c.r * 1.15 && c.g > c.b * 1.15;
            float bright = dot(c.rgb, vec3(0.299, 0.587, 0.114));
            // every wet road and pavement has the sheen, sloped or level, light or dark: a little less on light ones
            float damp = 0.26 * (1.0 - 0.3 * clamp(bright * 2.0, 0.0, 1.0)) * (0.8 + 0.4 * patches(vworld.xz * 2.7));
            mirror = max(mirror, wet * (grass ? 0.05 : mix(damp, 1.0, puddle)));
            c.rgb *= mix(1.0, grass ? 0.9 : mix(0.82, 0.55, puddle), wet);
        }
    }
    // A see-through pane of a building (told by the game's name for the texture): the
    // game only tints what is behind it. Glass also mirrors: little head-on, much at a
    // flat angle, and where it mirrors it lets less through.
    if ((flags & 1024) != 0 && fr.misc.y > 0.0 && (flags & 64) == 0) {
        vec3 gn = geo_n;
        vec3 gview = normalize(vworld - fr.cam.xyz);
        if (dot(gn, gview) > 0.0) gn = -gn;
        float gfacing = clamp(dot(-gview, gn), 0.0, 1.0);
        // The game's picture for these panes is a blue sheet with painted streaks. Plain
        // glass instead: a faint grey-green tint that lets nearly everything through,
        // lit as the game lit the sheet (its light without its picture).
        if ((flags & 2) != 0) {
            vec4 sheet = textureGrad(tex, vuv, tdx, tdy);
            vec3 light = c.rgb / max(sheet.rgb, vec3(0.04));
            c.rgb = min(light, vec3(1.5)) * vec3(0.26, 0.31, 0.32);
            c.a = 0.10;
            own = vec3(0.26, 0.31, 0.32);
        }
        float gamount = (0.02 + 0.5 * pow(1.0 - gfacing, 5.0)) * min(fr.misc.y, 1.0); // straight on glass lets nearly everything through; it mirrors from the side
        // The probe is taken at the camera, not at the pane: what it shows in a given
        // direction is only roughly what the pane would mirror. Sharp, that reads as a
        // wrong picture sliding over the glass; so a wide cone: the light and colour of
        // that side of the surroundings.
        vec3 gr = reflect(gview, gn);
        vec3 gside = normalize(cross(gr, abs(gr.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0))), gover = cross(gr, gside);
        vec3 gseen = env(gr) * 0.2;
        for (int i = 0; i < 8; i++) { float a = float(i) * 0.7854; gseen += env(normalize(gr + (gside * cos(a) + gover * sin(a)) * (i % 2 == 0 ? 0.22 : 0.11))) * 0.1; }
        if (fr.sun.w > 0.0) gseen += vec3(1.0, 0.93, 0.8) * 5.0 * pow(max(dot(gr, -fr.sun.xyz), 0.0), 300.0) * sun; // the sun itself in the pane
        mirrored += gseen * gamount * vis;
        c.a = mix(c.a, 1.0, 0.7 * gamount);
        c.rgb *= 1.0 - 0.5 * gamount;
    }
    // Palms and trees (told by the game's names for their textures): the trunk gets the
    // rings old leaf bases leave, each with a lit lip and a shaded underside, and fibres
    // running up it; leaves get a fine grain. All of it fades where it would be finer
    // than the screen's pixels.
    if (fr.plants.y > 0.0 && (flags & 4096) != 0 && (flags & 2) != 0) {
        float tpx = max(length((abs(wdx) + abs(wdy))), 1e-4);
        float fine = min(length(wdx), length(wdy));
        float leaf = smoothstep(0.02, 0.10, own.g - max(own.r, own.b));
        vec2 round_ = vec2(vworld.x + vworld.z, vworld.x - vworld.z);
        float ring = fract(vworld.y / 0.16 + 0.35 * patches(round_ * 2.3));
        float rings = (smoothstep(0.0, 0.18, ring) * (1.0 - smoothstep(0.55, 1.0, ring)) - 0.45) * clamp(1.0 - tpx / 0.16 * 2.5, 0.0, 1.0);
        float fibres = (patches(vec2(round_.x * 55.0, vworld.y * 3.0)) - 0.5) * clamp(1.0 - tpx * 55.0 * 1.2, 0.0, 1.0);
        if ((flags & 8192) == 0) rings = 0.0; // rings are a palm's; other trees have bark without them (the owner asked for them gone there)
        float bark = 1.0 + (0.55 * rings + 0.35 * fibres + 0.3 * pixgrain(round_ + vworld.y, fine)) * fr.plants.y;
        float blade = 1.0 + 0.45 * pixgrain(round_ * 1.3 + vworld.y * 0.7, fine) * fr.plants.y;
        float f = mix(bark, blade, leaf);
        c.rgb *= f; own *= f;
    }
    // Surface detail (the city's walls and objects that stand still): where the texture's
    // map says glass, the surface mirrors the surroundings like a window; where it says
    // the surface turns away from flat, it takes more or less of the sun.
    vec3 detail_n = vec3(0.0); // the direction with the map's relief, where there is a map
    float map_glass = 0.0;     // how much the map says glass (the physical materials leave that to the glass)
    if (fr.local.w > 0.0 && (flags & 2) != 0 && (kind == 2 || kind == 3) && (flags & (64 | 2048)) == 0 && !water) {
        vec4 mp = textureGrad(maps, uv, uvdx, uvdy);
        map_glass = fr.misc.y > 0.0 ? smoothstep(0.25, 0.75, mp.a) * min(fr.local.w, 1.0) : 0.0;
        vec2 tilt = (mp.rg - 128.0 / 255.0) * 2.0;
        if (mp.a > 0.01 || dot(tilt, tilt) > 0.0004) {
            vec3 n0 = geo_n;
            if (dot(n0, fr.cam.xyz - vworld) < 0.0) n0 = -n0;
            // the texture's two directions in the world, from how position and texture place change across the screen
            vec3 p1 = wdx, p2 = wdy;
            vec2 u1 = uvdx, u2 = uvdy;
            vec3 c2 = cross(p2, n0), c1 = cross(n0, p1);
            vec3 tu = c2 * u1.x + c1 * u2.x, tv = c2 * u1.y + c1 * u2.y;
            float scale = inversesqrt(max(max(dot(tu, tu), dot(tv, tv)), 1e-12));
            detail_n = normalize(n0 + (tu * tilt.x + tv * tilt.y) * scale * fr.local.w);
            vec3 view = normalize(vworld - fr.cam.xyz);
            if (fr.sun.w > 0.0) { // relief: a slope turned to the sun is lighter, one turned away darker
                float more = dot(detail_n, -fr.sun.xyz) - dot(n0, -fr.sun.xyz);
                c.rgb *= clamp(1.0 + 0.9 * more * sun, 0.6, 1.5);
            }
            if (mp.a > 0.01 && fr.misc.y > 0.0) { // glass
                // (a pane is flat: the wall's own direction, not the map's relief, which is noise at this size)
                // No two panes sit quite alike in their frames, and old glass is not quite
                // flat: each repeat of the texture gets a small lean of its own, and a slow
                // wave runs over the wall. Neighbouring windows then mirror slightly
                // different parts of the sky, and the sun flashes in some and not in others.
                vec2 cell = floor(uv);
                vec2 lean = (vec2(hash(cell), hash(cell + 17.3)) - 0.5) * 0.07
                          + (vec2(patches(vec2(vworld.x + vworld.z, vworld.y) * 0.6), patches(vec2(vworld.y + 31.0, vworld.x - vworld.z) * 0.6)) - 0.5) * 0.04;
                vec3 pane = normalize(n0 + (tu * lean.x + tv * lean.y) * scale);
                float facing = clamp(dot(-view, pane), 0.0, 1.0);
                float glassy = smoothstep(0.25, 0.75, mp.a) * min(fr.local.w, 1.0) * min(fr.misc.y, 1.0);
                float amount = (0.10 + 0.6 * pow(1.0 - facing, 4.0)) * glassy;
                vec3 r = reflect(view, pane);
                if (fr.sun.w > 0.0) { // the sun in the pane: a small bright flash and a wider sheen round it
                    float toward = max(dot(r, -fr.sun.xyz), 0.0);
                    mirrored += vec3(1.0, 0.93, 0.8) * (6.0 * pow(toward, 400.0) + 0.35 * pow(toward, 30.0)) * glassy * sun * vis;
                }
                vec3 side = normalize(cross(r, abs(r.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0))), over = cross(r, side);
                vec3 seen = env(r) * 0.4; // old glass is not a perfect mirror: the mean over a small cone
                for (int i = 0; i < 4; i++) { float a = float(i) * 1.5708; seen += env(normalize(r + (side * cos(a) + over * sin(a)) * 0.06)) * 0.15; }
                mirrored += seen * amount * vis;
                c.rgb *= 1.0 - 0.5 * amount;
            }
        }
    }
    // Lamps near by: their light on the surface's own colour, added in linear light. The
    // city has no normals: each flat face's direction is taken from its position.
    vec3 lamps = vec3(0.0);
    if (fr.local.x > 0.0 && fr.local.y > 0.0 && solid_kind && (flags & 64) == 0 && !water) {
        vec3 n = geo_n;
        if (dot(n, fr.cam.xyz - vworld) < 0.0) n = -n;
        if (kind == 4 && dot(vnrm, vnrm) > 0.0) n = normalize(vnrm);
        if (dot(detail_n, detail_n) > 0.0) n = detail_n;
        if (dot(ground_n, ground_n) > 0.0) n = ground_n; // a lamp over the road lights the stones' slopes
        // A cut-out (a leaf) is lit from either side. Not a car's piece: the game draws some
        // of those with the alpha test on as well (the VW New Beetle's right half), and the
        // beams of cars ahead lit that half from behind (research 69).
        bool card = kind != 4 && (flags & 6) == 6 && (flags & 36) != 0;
        vec3 sum = vec3(0.0);
        int count = int(fr.local.x);
        for (int i = 0; i < count; i++) {
            vec3 to = lc.pos[i].xyz - vworld;
            float d2 = dot(to, to), r2 = lc.pos[i].w * lc.pos[i].w;
            if (d2 >= r2) continue;
            vec3 l = to * inversesqrt(max(d2, 1e-4));
            float facing = dot(n, l);
            facing = card ? abs(facing) : max(facing, 0.0);
            facing = mix(facing, sqrt(facing), lc.ext[i].x * clamp(n.y, 0.0, 1.0)); // rough ground throws a low lamp's light back (the ground only: a wall grazed by a beam stays dim)
            float edge = 1.0 - d2 / r2; // fades to nothing at its reach
            float fall = edge * edge / (1.0 + d2 / (lc.col[i].w * lc.col[i].w));
            float cone = lc.dir[i].w > -1.0 ? smoothstep(lc.dir[i].w, mix(lc.dir[i].w, 1.0, lc.ext[i].y > 0.0 ? lc.ext[i].y : 0.4), dot(-l, lc.dir[i].xyz)) : 1.0;
            sum += lc.col[i].rgb * (facing * fall * cone);
        }
        // Several lights on one spot, or one very near, must not add up to white (seen: a
        // palm's trunk in front of a car, the road between several cars): the sum levels off.
        sum *= fr.local.y;
        float much = dot(sum, vec3(0.3, 0.5, 0.2));
        sum /= 1.0 + much / 12.0;
        lamps = pow(max(own, vec3(0.0)), vec3(2.2)) * sum * vis;
        if ((flags & 1024) != 0) lamps *= 0.15; // a see-through pane: a beam goes through it, little of it shows on the glass
        lamps *= 1.0 + 1.3 * ground_paint; // road paint has glass beads in it: it throws a headlight's light back
    }
    // Physical materials (research 89; enhanced option, fr.mat[0].x is 0 when off: then
    // nothing here runs): the city's dry surfaces, standing objects and props get a specular
    // for the sun, the lamps and the surroundings (material.glsl). Not water, lacquer, glass,
    // glows, the sky or vehicles; of the blended layers only the cut-outs (the game draws
    // those blended: trees, fences, fronts), not the see-through layers over the city.
    if (fr.mat[0].x > 0.0 && (kind == 2 || kind == 3 || kind == 6) && (flags & (64 | 256 | 512 | 1024)) == 0 && ((flags & 32) == 0 || (flags & 4) != 0)) {
        vec3 mto = vworld - fr.cam.xyz;
        vec3 mview = dot(mto, mto) > 1e-8 ? normalize(mto) : vec3(0.0, 0.0, 1.0);
        vec3 mn = geo_n;
        if ((flags & 1) != 0 && dot(vnrm, vnrm) > 0.0) mn = normalize(vnrm); // a lit object's own directions: a round pole is lit round
        if (dot(detail_n, detail_n) > 0.0) mn = detail_n;                    // the maps' relief on walls
        if (dot(ground_n, ground_n) > 0.0) mn = ground_n;                    // the sides of the pavement's joints
        if (dot(mn, mview) > 0.0) mn = -mn;
        float mamount = (1.0 - map_glass) * ((flags & 2048) != 0 ? 1.0 - clamp(fr.misc.x, 0.0, 1.0) : 1.0); // (wet ground mirrors in its own way)
        mat_shade(c.rgb, lamps, flags, albedo, uv, ground_paint, mn, mview, vworld, sun, game_light, mamount, vis);
    }
    // The sky (research 88; an enhanced option, values 0 when off: then nothing here runs and
    // the game's fog fades to its own colour as before; the haze once here was dropped for the
    // reshaped fog, research 95).
    vec3 fogc = fr.fogcolor.rgb; // what the game's fog fades to
    if (fr.enh[5].w > 0.0 || fr.enh[10].z > 0.0) {
        vec3 to = vworld - fr.cam.xyz;
        float dist = length(to);
        vec3 v = dist > 1e-4 ? to / dist : vec3(0.0, 1.0, 0.0);
        vec3 fogl = pow(fr.fogcolor.rgb, vec3(2.2));
        // the air's colour in this direction (never from below the horizon): the model's
        // share of it by daylight and weather, the game's haze colour for the rest
        vec3 up = vec3(v.x, max(v.y, 0.0), v.z);
        up = dot(up, up) > 1e-8 ? normalize(up) : vec3(1.0, 0.0, 0.0);
        vec3 air = mix(fogl, sky_seen(up, fogl), fr.enh[10].w);
        if (fr.enh[5].w > 0.0) fogc = pow(air, vec3(1.0 / 2.2)); // with the model in the sky: the far end fades into the sky behind it, not into one flat colour
        if (kind == 1 && (fr.enh[5].w > 0.0 || fr.enh[10].z > 0.0)) {
            // The game's sky: where it is coloured (blue by day) it keeps the game's colour and
            // takes the model's light (research 92: the model's own colours were paler than the
            // game's); its clouds (white and grey: little colour) stay as the game painted them.
            vec3 game = pow(max(c.rgb, vec3(0.0)), vec3(2.2));
            float hi = max(max(c.r, c.g), c.b), lo = min(min(c.r, c.g), c.b);
            float cloud = 1.0 - smoothstep(0.25, 0.55, (hi - lo) / max(hi, 1e-3)); // (the game's blue by day: 0.55 to 0.75; its clouds, bluish white: below 0.45)
            c.rgb = pow(mix(game, mix(sky_shaped(game, v), game, cloud), fr.enh[5].w), vec3(1.0 / 2.2));
            // the sun: its disc and the bright ring of light close round it, where no cloud
            // covers them (half through the game's clouds: they are painted, the sun is not where
            // the painting has it); light added in linear light, as a lamp's is (none of those on the sky)
            float off = 1.0 - dot(v, fr.enh[5].xyz); // 1 - cos(angle from the sun)
            float disc = 1.0 - smoothstep(1.37e-5, 2.44e-5, off); // its edge 0.3 to 0.4 degrees from its middle
            float ring = 0.8 * exp(-off * 2000.0) + 0.25 * exp(-off * 150.0);
            lamps = sky_clear(fr.enh[5].xyz) * (20.0 * disc + ring) * (1.0 - 0.5 * cloud) * fr.enh[10].z;
        }
    }
    mirror *= vis; // what the fog has swallowed mirrors nothing
    vec3 shown = mix(fogc, c.rgb, vis);
    if (dr.depth.z > 0.5) { // debugging: tint by what the draw belongs to (kind + 1)
        const vec3 tint[12] = vec3[12](vec3(1, 0, 1), vec3(0.3, 0.6, 1), vec3(0.6, 0.6, 0.6), vec3(0.9, 0.6, 0.2), vec3(1, 0.1, 0.1), vec3(1, 1, 0),
                                       vec3(0.1, 0.8, 0.1), vec3(0, 1, 1), vec3(0, 0, 0), vec3(1, 1, 1), vec3(0.6, 0.2, 1), vec3(1, 0, 1));
        shown = mix(shown, tint[min(int(dr.depth.z) - 1, 11)], 0.55);
    }
    vec3 lin = pow(max(shown, vec3(0.0)), vec3(2.2));
    float a = c.a;
    outk = vec4(a);
    if ((flags & 32) != 0) {
        // Blended over what is behind. The game's amounts were chosen for mixing display
        // values: shown * a + behind * (1 - a). Mixing linear light with the same amount
        // gives another picture (its flat shadows would fade). What the game's mix gives
        // cannot be written as one mix of linear light for every "behind", so per colour
        // channel we take the mix that agrees with it for a dark and for a bright one:
        // exact where the layer is black, close elsewhere.
        const float d1 = 0.15, d2 = 0.85;
        vec3 s = clamp(shown, 0.0, 1.0);
        vec3 f1 = pow(s * a + d1 * (1.0 - a), vec3(2.2)), f2 = pow(s * a + d2 * (1.0 - a), vec3(2.2));
        vec3 keep = clamp((f2 - f1) / (pow(d2, 2.2) - pow(d1, 2.2)), 0.0, 1.0); // share of what is behind that stays
        vec3 add = max(f1 - keep * pow(d1, 2.2), vec3(0.0));
        if ((flags & 128) != 0) { // the device can blend per channel: result = add + behind * keep
            add += mirrored + lamps * a;
            outc = vec4(add, mirror);                       // alpha: how mirror-like, laid over what is behind by the layer's own amount
            outk = vec4(1.0 - keep, solid_kind ? a : 0.0);  // the game's shadows and effects leave that of the ground as it is
            return;
        }
        // otherwise one amount for all channels
        float k = dot(keep, vec3(0.299, 0.587, 0.114));
        a = 1.0 - k;
        lin = add / max(a, 1e-4);
    }
    if ((flags & 64) != 0) lin *= fr.fogrange.z; // added light (glows): adding in linear light is weaker than adding display values
    lin += mirrored + lamps;
    outc = vec4(lin, (flags & 96) == 0 ? mirror : a); // not blended: alpha is free to carry how mirror-like the pixel is
}
