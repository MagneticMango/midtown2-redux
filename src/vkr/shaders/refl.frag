#version 450
// Reflections from what is on screen: for every pixel marked as mirror-like (the scene's
// alpha: wet ground, car paint and glass) the line of sight is bounced off the surface and
// followed through the scene's depth until it meets something; that thing's colour is the
// reflection. Output: the light to add to the pixel.
// Compiled twice: with MSAA defined the depth is a multisampled image (its first sample is read).
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;
    mat4 light;
    vec4 sun;
    vec4 cam;
    vec4 proj;         // of the road view's projection: x scale, y scale, the two depth terms
    vec4 ao;
    vec4 rect;         // a part of the picture that belongs to another view (the map)
    vec4 misc;         // x = how wet the ground is, y = strength of reflections (0 = off), w = 1: the sky map is there
    vec4 viewrot[3];   // the camera's turn: a direction seen from the camera -> in the world
    vec4 vp;           // where on the picture the road view is: x, y, width, height as fractions
    vec4 local;        // z = rain rings on standing water (0 = none)
} fr;
#ifdef MSAA
layout(set = 0, binding = 3) uniform sampler2DMS depthmap;
#else
layout(set = 0, binding = 3) uniform sampler2D depthmap;
#endif
layout(set = 1, binding = 0) uniform sampler2D scene; // rgb = the picture in linear light, a = how mirror-like
layout(location = 0) out vec4 outc;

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

const float FAR = 1.0e6;
ivec2 size;

float viewz(ivec2 at)
{
    float d = texelFetch(depthmap, clamp(at, ivec2(0), size - 1), 0).r;
    return d >= 0.99999 ? FAR : fr.proj.w / (d - fr.proj.z);
}

// The road view need not fill the picture (the large map takes half of it): from a place on
// the picture to a place in the view (0..1) and back.
vec2 inview(vec2 uv) { return (uv - fr.vp.xy) / fr.vp.zw; }
vec2 onpicture(vec2 v) { return v * fr.vp.zw + fr.vp.xy; }

vec3 where(ivec2 at)
{
    float z = viewz(at);
    vec2 ndc = inview((vec2(at) + 0.5) / vec2(size)) * 2.0 - 1.0;
    return vec3(ndc.x * z / fr.proj.x, -ndc.y * z / fr.proj.y, z);
}

// Where a point in front of the camera lands in the picture, 0..1.
vec2 screen(vec3 q) { return onpicture(vec2(q.x * fr.proj.x, -q.y * fr.proj.y) / q.z * 0.5 + 0.5); }

float edge(vec2 at) { vec2 uv = inview(at); return smoothstep(0.0, 0.08, min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y))); }

// Rain on standing water: the rings each drop sends out. Returns the slope they give the
// surface at a place (metres) and time. Drops fall in cells of three sizes, one drop at
// a time per cell; a ring widens, flattens and is gone before it would leave its cell.
// (the same numbers as modern.frag's rhash: the rings must lie where that shader puts them)
float rhash0(vec2 p)
{
    uvec2 q = uvec2(ivec2(floor(p * 64.0 + 0.5))); // (to a 64th: a last digit that differs between cards does not change the number)
    uint h = q.x * 0x9E3779B1u ^ (q.y * 0x85EBCA77u + 0x27D4EB2Fu);
    h ^= h >> 15u; h *= 0x2C1B3C6Du; h ^= h >> 12u; h *= 0x297A2D39u; h ^= h >> 15u;
    return float(h >> 8u) * (1.0 / 16777216.0);
}
float rhash(vec2 p) { return rhash0(p + 101.0); }
vec2 rain_rings(vec2 p, float t)
{
    vec2 s = vec2(0.0);
    for (int layer = 0; layer < 3; layer++) {
        vec2 q = p * (1.3 + 0.55 * float(layer)) + float(layer) * 17.3;
        vec2 cell = floor(q), f = q - cell;
        float h = rhash(cell + float(layer) * 7.1);
        float life = t * (0.75 + 0.5 * rhash(cell + 3.3)) + h * 9.0;
        float age = fract(life);
        // each new drop of a cell falls somewhere else in its middle
        vec2 centre = 0.5 + 0.16 * (vec2(rhash(cell + floor(life) * 1.7), rhash(cell + floor(life) * 2.9 + 5.0)) - 0.5);
        vec2 d = f - centre;
        float r = length(d), w = (r - age * 0.4) * 30.0;
        s += d / max(r, 1e-3) * sin(w) * exp(-w * w * 0.12) * (1.0 - age) * (1.0 - age);
    }
    return s;
}

void main()
{
#ifdef MSAA
    size = textureSize(depthmap);
#else
    size = textureSize(depthmap, 0);
#endif
    ivec2 c = ivec2(gl_FragCoord.xy);
    float mirror = texelFetch(scene, c, 0).a;
    vec3 p = where(c);
    vec2 uv0 = gl_FragCoord.xy / vec2(size);
    bool other_view = fr.rect.z > 0.0 && uv0.x >= fr.rect.x && uv0.y >= fr.rect.y && uv0.x < fr.rect.x + fr.rect.z && uv0.y < fr.rect.y + fr.rect.w;
    outc = vec4(0.0);
    if (fr.misc.y <= 0.0 || mirror <= 0.004 || p.z >= 400.0 || other_view) return;
    vec3 l = where(c - ivec2(1, 0)), r = where(c + ivec2(1, 0)), u = where(c - ivec2(0, 1)), d = where(c + ivec2(0, 1));
    vec3 dx = abs(l.z - p.z) < abs(r.z - p.z) ? p - l : r - p;
    vec3 dy = abs(u.z - p.z) < abs(d.z - p.z) ? p - u : d - p;
    vec3 n = cross(dx, dy);
    if (dot(n, n) < 1e-24) return; // (no direction to be had here: normalize would give no number at all, and a black pixel)
    n = normalize(n);
    if (dot(n, p) > 0.0) n = -n;
    if (fr.local.z > 0.0 && mirror > 0.5 && p.z < 60.0) {
        // Rain rings on a puddle: the surface tilts a little where a ring passes. Worked out
        // in the world (where the pixel is: camera + turn * place seen from the camera).
        vec3 w = fr.cam.xyz + vec3(dot(p, fr.viewrot[0].xyz), dot(p, fr.viewrot[1].xyz), dot(p, fr.viewrot[2].xyz));
        vec3 up = vec3(fr.viewrot[0].y, fr.viewrot[1].y, fr.viewrot[2].y); // the world's up, seen from the camera
        if (dot(n, up) > 0.9) {
            vec2 s = rain_rings(w.xz, fr.misc.z) * 0.20 * fr.local.z * (1.0 - smoothstep(30.0, 60.0, p.z)) * smoothstep(0.5, 0.8, mirror);
            vec3 ex = vec3(fr.viewrot[0].x, fr.viewrot[1].x, fr.viewrot[2].x), ez = vec3(fr.viewrot[0].z, fr.viewrot[1].z, fr.viewrot[2].z);
            n = normalize(n - ex * s.x - ez * s.y);
        }
    }
    vec3 v = normalize(p), dir = reflect(v, n);
    // how much a smooth wet or lacquered surface mirrors: little head-on, much at a flat angle
    float facing = clamp(dot(-v, n), 0.0, 1.0);
    // damp ground is rough: it mirrors at flat angles only, and less than its share of water says
    float amount = mirror * (0.04 + 0.96 * pow(1.0 - facing, mirror < 0.42 ? 3.0 : 5.0)) * fr.misc.y * (1.0 - smoothstep(250.0, 400.0, p.z));
    // What a ray that finds nothing on screen shows: the sky map in that direction of the
    // world, so that every wet road has its sheen, whatever happens to be in the picture.
    vec3 nothing = env(vec3(dot(dir, fr.viewrot[0].xyz), dot(dir, fr.viewrot[1].xyz), dot(dir, fr.viewrot[2].xyz))) * (fr.misc.w > 0.0 ? 0.85 : 0.25);
    vec3 found = nothing;
    float sure = 0.0; // 1 = taken from the picture, 0 = the fallback
    vec3 from = p + n * (0.03 + 0.004 * p.z);
    float t = 0.0, dt = max(0.12, 0.025 * p.z), before = 0.0;
    bool hit = false;
    vec2 uv = uv0;
    for (int i = 0; i < 44; i++) {
        before = t; t += dt; dt *= 1.14;
        vec3 q = from + dir * t;
        if (q.z < 0.05) break;                       // towards the camera: nothing on screen to show
        uv = screen(q);
        { vec2 v = inview(uv); if (v.x <= 0.0 || v.x >= 1.0 || v.y <= 0.0 || v.y >= 1.0) break; }
        float z = viewz(ivec2(uv * vec2(size)));
        if (z < q.z && q.z - z < dt * 1.5 + 0.4) {   // the ray went behind a surface no thicker than a step: met
            float lo = before, hi = t;
            for (int k = 0; k < 5; k++) {
                float mid = 0.5 * (lo + hi);
                vec3 m = from + dir * mid;
                if (viewz(ivec2(screen(m) * vec2(size))) < m.z) hi = mid; else lo = mid;
            }
            uv = screen(from + dir * hi);
            hit = true;
            break;
        }
        if (i == 43 && z >= FAR) hit = true;         // ran out far away in front of the sky: the sky there
    }
    if (hit) {
        found = texelFetch(scene, clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1), 0).rgb;
        sure = edge(uv);
    }
    // alpha: how sharp the mirror is (standing water and lacquer: sharp; damp ground: the final pass draws it out)
    outc = vec4(mix(nothing, found, sure) * amount, smoothstep(0.42, 0.8, mirror));
}
