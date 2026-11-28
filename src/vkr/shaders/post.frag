#version 450
// From the linear picture with headroom to what the screen shows: exposure, a shoulder
// that bends everything above the knee into the range below white instead of cutting it
// off, then display values. Below the knee the picture is left exactly as it is.
// Compiled three times (research 86): as it is (the modern look); with COMPOSE the scene
// with occlusion and reflections only, in linear light, for the enhanced options' passes;
// with FINAL from their result to the screen (exposure, tone curve, sharpening), and the
// camera effects of research 87 that belong there: bloom laid over, automatic exposure
// (the lens was dropped, the owner's verdict, 2026-11-27: it blurred the picture).
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;     // w = exposure
    mat4 light;
    vec4 sun;
    vec4 cam;
    vec4 proj;
    vec4 ao;           // y = strength of the ambient occlusion, 0 = off, 2 = show it alone
    vec4 rect;
    vec4 misc;         // x = how wet the ground is, y = strength of reflections, 0 = off, 2 = show them alone
    vec4 viewrot[3];
    vec4 vp;
    vec4 local;
    vec4 relief;
    vec4 ground;
    vec4 plants;
    vec4 test;         // x = 1: show pixels whose colour is not a number or infinite as magenta (a test aid)
    mat4 prevviewproj;
    vec4 motion;       // y = 1: show the motion vectors (a test view, research 84)
    vec4 taa;          // y = sharpening of the smoothed picture (FINAL)
#if defined(FINAL) || defined(COMPOSE)
    vec4 enh[14];      // the enhanced options (vkr_vk.c, frame_ubo): FINAL [1] bloom, [2] automatic exposure; COMPOSE [4] volumetric light
#endif
} fr;
#ifdef FINAL
layout(set = 1, binding = 1) uniform sampler2D bloommap; // the bloom chain's result (half size; the picture itself while it has none)
#endif
layout(set = 0, binding = 4) uniform sampler2D aomap; // r = how open each pixel is, g = its distance
layout(set = 0, binding = 5) uniform sampler2D reflmap; // the light reflections add
layout(set = 0, binding = 6) uniform sampler2D envmap; // the probe, for its test view
#ifdef FINAL
layout(set = 0, binding = 8) uniform sampler2D motionmap; // how far each pixel moved since the last frame (fractions of the picture; 100 = not known)
#endif
layout(set = 1, binding = 0) uniform sampler2D scene;
layout(location = 0) out vec4 outc;
#if defined(COMPOSE) || defined(FINAL) // (volumetric light; the lens flare: is the sun hidden)
#ifdef MSAA
layout(set = 0, binding = 3) uniform sampler2DMS depthmap;
#else
layout(set = 0, binding = 3) uniform sampler2D depthmap;
#endif
#endif
#ifdef COMPOSE
layout(set = 0, binding = 2) uniform sampler2DShadow shadowmap; // depth of the scene as the sun sees it
layout(set = 0, binding = 7) uniform Local { // lights at places, as in modern.frag
    vec4 count;
    vec4 pos[80];      // w = how far it reaches
    vec4 col[80];      // linear light; w = the distance at which it is down to half
    vec4 dir[80];      // the way it shines; w = cosine of half the opening angle, -1 = all round
    vec4 ext[80];      // y = how much of the cone its side fades over (0: 0.4)
} lc;

// Volumetric light (research 96; src/vkr/volume.h, which the host test checks and these
// mirror, static test): only in the game's fog and rain.
// The integral of 1 / (1 + d^2 / s^2) along a line from t0 to t1 (volume.h's vol_point).
float vol_point(float a2, float tc, float s, float t0, float t1)
{
    if (!(t1 > t0) || !(s > 0.0)) return 0.0;
    float b = sqrt(s * s + a2);
    return s * s / b * (atan((t1 - tc) / b) - atan((t0 - tc) / b));
}

// The part of the line o + t d within t0..t1 inside the cone from p along a with the half
// opening's cosine c: x to y; false when there is none (volume.h's vol_cone).
bool vol_cone(vec3 p, vec3 a, float c, vec3 o, vec3 d, float t0, float t1, out vec2 r)
{
    vec3 w = o - p;
    float da = dot(d, a), wa = dot(w, a), dw = dot(d, w), ww = dot(w, w);
    float qa = da * da - c * c, qb = 2.0 * (da * wa - c * c * dw), qc = wa * wa - c * c * ww;
    float lo = t0, hi = t1;
    r = vec2(0.0);
    if (abs(da) > 1e-7) { float th = -wa / da; if (da > 0.0) lo = max(lo, th); else hi = min(hi, th); }
    else if (wa < 0.0) return false;
    if (!(hi > lo)) return false;
    if (abs(qa) < 1e-7) {
        if (abs(qb) < 1e-12) { if (qc < 0.0) return false; }
        else { float tl = -qc / qb; if (qb > 0.0) lo = max(lo, tl); else hi = min(hi, tl); }
    } else {
        float disc = qb * qb - 4.0 * qa * qc;
        if (disc < 0.0) { if (qa < 0.0) return false; }
        else {
            float sq = sqrt(disc), r1 = (-qb - sq) / (2.0 * qa), r2 = (-qb + sq) / (2.0 * qa);
            if (r1 > r2) { float t = r1; r1 = r2; r2 = t; }
            if (qa < 0.0) { lo = max(lo, r1); hi = min(hi, r2); }
            else if (da > 0.0) lo = max(lo, r2);
            else hi = min(hi, r1);
        }
    }
    if (!(hi > lo)) return false;
    r = vec2(lo, hi);
    return true;
}

// How much of a light's glow shows t metres along the line of sight (src/vkr/volume.h,
// vol_seen; fr.enh[13]: x how far, y the fade length, z where it stops, w the fog's end).
float vol_seen(float t)
{
    vec4 f = fr.enh[13];
    if (t <= f.w) return f.w > 0.0 ? 1.0 : 0.0;
    if (!(f.y > 0.0) || t > f.z) return 0.0;
    return exp(-(t - f.w) / f.y);
}

// The light the lights at places scatter towards the eye along the line of sight from the
// camera (direction v, length 1) up to len metres: per light, the closed-form integral of
// its fall-off over the piece of the line within its reach, and for a light shining one way,
// within its cone (the cone's edge and its inner edge, averaged: the soft side). Isotropic
// scattering: density / 4 (fr.enh[4].y, with the strength) x colour x the integral.
vec3 vol_lights(vec3 v, float len)
{
    vec3 sum = vec3(0.0);
    int n = int(fr.local.x);
    for (int i = 0; i < n; i++) {
        vec3 to = lc.pos[i].xyz - fr.cam.xyz;
        float tc = dot(to, v), a2 = max(dot(to, to) - tc * tc, 0.0), r2 = lc.pos[i].w * lc.pos[i].w;
        if (a2 >= r2) continue;
        float h = sqrt(r2 - a2), t0 = max(tc - h, 0.0), t1 = min(tc + h, len);
        if (!(t1 > t0)) continue;
        float edge = 1.0 - a2 / r2, s = max(lc.col[i].w * 0.3, 2.5), got; // VOL_AIR_SIZE, VOL_AIR_MIN
        if (lc.dir[i].w > -1.0) {
            float inner = mix(lc.dir[i].w, 1.0, lc.ext[i].y > 0.0 ? lc.ext[i].y : 0.4);
            vec2 r;
            got = 0.0;
            if (vol_cone(lc.pos[i].xyz, lc.dir[i].xyz, lc.dir[i].w, fr.cam.xyz, v, t0, t1, r)) got += vol_point(a2, tc, s, r.x, r.y);
            if (vol_cone(lc.pos[i].xyz, lc.dir[i].xyz, inner, fr.cam.xyz, v, t0, t1, r)) got += vol_point(a2, tc, s, r.x, r.y);
            got *= 0.5;
        } else got = vol_point(a2, tc, s, t0, t1);
        if (lc.dir[i].w > 0.0) got *= 0.3; // VOL_BEAM_SHARE: a headlight's beam (narrower than a half space)
        got *= vol_seen(clamp(tc, t0, t1)); // beyond the fog's end the glow fades (research 102)
        sum += lc.col[i].rgb * (edge * edge * got);
    }
    sum *= fr.enh[4].y * fr.local.y; // (local.y: the lights' strength, as on the surfaces)
    float much = dot(sum, vec3(0.3, 0.5, 0.2));
    return sum / (1.0 + much / 1.5); // VOL_LEVEL: many lights, or one very near, do not add up to white
}

// By day in fog: the share of the fog before this pixel that the sun's shadow map says is in
// shadow (marched up to the shadows' reach), times the sun's part of the fog's colour.
float vol_shaded(vec3 v, float len)
{
    float reach = min(len, fr.enh[4].z);
    int n = int(fr.enh[4].w);
    if (!(reach > 0.0) || n < 1) return 0.0;
    float dt = reach / float(n), lit = 0.0;
    float j = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))); // interleaved gradient noise (screen places only)
    for (int i = 0; i < n; i++) {
        vec4 lp = fr.light * vec4(fr.cam.xyz + v * ((float(i) + j) * dt), 1.0);
        vec3 at = vec3(lp.xy * 0.5 + 0.5, lp.z);
        lit += any(lessThan(at.xy, vec2(0.0))) || any(greaterThan(at.xy, vec2(1.0))) || at.z >= 1.0 ? 1.0 : texture(shadowmap, at);
    }
    return (1.0 - lit / float(n)) * reach / len; // (beyond the reach: as lit)
}

// What volumetric light does to this pixel's linear colour c. Not in another view's part of
// the picture (the map).
vec3 volumetric(vec3 c)
{
#ifdef MSAA
    vec2 size = vec2(textureSize(depthmap));
#else
    vec2 size = vec2(textureSize(depthmap, 0));
#endif
    vec2 uv = gl_FragCoord.xy / size;
    if (fr.rect.z > 0.0 && uv.x >= fr.rect.x && uv.y >= fr.rect.y && uv.x < fr.rect.x + fr.rect.z && uv.y < fr.rect.y + fr.rect.w) return c;
    if (any(lessThan(uv, fr.vp.xy)) || any(greaterThanEqual(uv, fr.vp.xy + fr.vp.zw))) return c;
    float d = texelFetch(depthmap, ivec2(gl_FragCoord.xy), 0).r;
    vec2 ndc = (uv - fr.vp.xy) / fr.vp.zw * 2.0 - 1.0 - vec2(fr.motion.z, -fr.motion.w); // y down, as in motion_cam.frag
    vec3 q = vec3(ndc.x / fr.proj.x, -ndc.y / fr.proj.y, 1.0);                         // x right, y up, z into the picture, per metre of depth
    float z = d >= 0.99999 ? fr.fogrange.y : min(fr.proj.w / (d - fr.proj.z), fr.fogrange.y); // the sky, or beyond: as far as the fog's end
    vec3 w = vec3(dot(fr.viewrot[0].xyz, q), dot(fr.viewrot[1].xyz, q), dot(fr.viewrot[2].xyz, q));
    float len = length(w);                                                            // (never 0: q.z is 1)
    vec3 v = w / len;
    len *= z;
    if (!(len > 0.0)) return c;
    if (fr.enh[4].x > 0.0) {
        float fogged = clamp((z - fr.fogrange.x) / max(fr.fogrange.y - fr.fogrange.x, 1.0), 0.0, 1.0); // the game's fog before it (linear in depth)
        c = max(c - pow(fr.fogcolor.rgb, vec3(2.2)) * (fogged * fr.enh[4].x * vol_shaded(v, len)), vec3(0.0));
    }
    if (fr.enh[4].y > 0.0) {   // the lights: the line goes on past the fog's end, as far as they show (research 102)
        float zl = d >= 0.99999 ? fr.enh[13].x : min(fr.proj.w / (d - fr.proj.z), fr.enh[13].x);
        c += vol_lights(v, length(w) * zl);
    }
    return c;
}
#endif


#ifdef FINAL
// The lens flare (research 97; src/vkr/flare.h, which the host test checks): ghosts of the
// aperture along the line from the sun through the view's centre, discs with a crisp edge (a
// pixel wide, against stair steps) and a brighter rim (flare_ghost), as much as the sun shows: the share of 16 places round it on the picture where the
// depth is the sky's. Nothing in the picture is blurred.
vec3 flare()
{
#ifdef MSAA
    ivec2 isize = textureSize(depthmap);
#else
    ivec2 isize = textureSize(depthmap, 0);
#endif
    vec2 size = vec2(isize), uv = gl_FragCoord.xy / size, sun = fr.enh[12].yz;
    vec2 aspect = vec2(size.x / size.y, 1.0);
    float seen = 0.0, counted = 0.0;
    for (int k = 0; k < 16; k++) {
        float a = float(k) * 0.3926991, r = k < 8 ? 0.004 : 0.009;  // two rings of eight round the sun
        vec2 p = sun + vec2(cos(a), sin(a)) * r / aspect;
        if (any(lessThan(p, vec2(0.0))) || any(greaterThanEqual(p, vec2(1.0)))) continue;
        counted += 1.0;
        if (texelFetch(depthmap, ivec2(p * size), 0).r >= 0.99999) seen += 1.0;
    }
    if (seen <= 0.0) return vec3(0.0);
    float shown = seen / max(counted, 1.0), px = 1.0 / size.y;
    vec2 centre = fr.vp.xy + 0.5 * fr.vp.zw;
    const float at[5] = float[5](0.45, 0.75, 1.25, 1.6, 2.05);                     // flare.h: flare_ghost_info
    const float radius[5] = float[5](0.035, 0.07, 0.025, 0.1, 0.055);
    const vec3 tint[5] = vec3[5](vec3(0.030, 0.022, 0.012), vec3(0.010, 0.022, 0.016), vec3(0.012, 0.016, 0.034),
                                 vec3(0.016, 0.010, 0.024), vec3(0.026, 0.018, 0.008));
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 5; i++) {
        vec2 g = sun + (centre - sun) * at[i];
        float q = length((uv - g) * aspect), r = radius[i];
        float inside = 1.0 - smoothstep(r - px, r, q);
        float rim = smoothstep(0.85 * r - px, 0.85 * r, q) * inside;                // FLARE_RIM
        sum += tint[i] * (inside + 0.33 * rim);
    }
    return sum * (fr.enh[12].x * shown);
}
#endif
void main()
{
    const float knee = 0.85;
    vec3 c = texelFetch(scene, ivec2(gl_FragCoord.xy), 0).rgb;
    if (fr.test.x > 0.0 && (any(isnan(c)) || any(isinf(c)))) { outc = vec4(1.0, 0.0, 1.0, 1.0); return; } // test aid
#ifdef FINAL // (only there: as it is, the shader names no picture that a frame without enhanced options leaves unwritten, research 87)
    if (fr.motion.y > 0.5) { // test view: red across, green up and down (full at a twentieth of the picture), magenta not known
        vec2 m = texelFetch(motionmap, ivec2(gl_FragCoord.xy), 0).rg;
        outc = m.x > 50.0 ? vec4(1.0, 0.0, 1.0, 1.0) : vec4(min(abs(m) * 20.0, vec2(1.0)), 0.08, 1.0);
        return;
    }
#endif
#ifdef FINAL
    if (fr.taa.y > 0.0) {
        // Sharpening after temporal smoothing, which softens: the pixel pushed away from the
        // mean of its four neighbours, in a range where bright light does not ring.
        ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(scene, 0) - 1;
        vec3 n = texelFetch(scene, clamp(at + ivec2(1, 0), ivec2(0), last), 0).rgb + texelFetch(scene, clamp(at - ivec2(1, 0), ivec2(0), last), 0).rgb
               + texelFetch(scene, clamp(at + ivec2(0, 1), ivec2(0), last), 0).rgb + texelFetch(scene, clamp(at - ivec2(0, 1), ivec2(0), last), 0).rgb;
        vec3 t = c / (1.0 + c), tn = n * 0.25 / (1.0 + n * 0.25);
        t = clamp(t + (t - tn) * fr.taa.y, vec3(0.0), vec3(0.999));
        c = t / (1.0 - t);
    }
    vec2 size = vec2(textureSize(scene, 0)), uv = gl_FragCoord.xy / size;
    if (fr.enh[12].x > 0.0) c += flare(); // the lens flare (research 97)
    if (fr.enh[1].x > 0.0) c += texture(bloommap, uv).rgb * (fr.enh[1].y * fr.enh[1].x); // bloom: the light above the knee, spread around (research 92: added, no longer mixed: the colours stay)
    c *= fr.enh[2].x; // automatic exposure (1 = none)
#else
    if (fr.ao.y > 0.0) {
        // Ambient occlusion: the mean over 4x4 pixels (which takes out the pattern it was
        // sampled with), counting only neighbours at about the same distance.
        ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(aomap, 0) - 1;
        float z0 = texelFetch(aomap, at, 0).g, sum = 0.0, weight = 0.0;
        for (int y = -2; y <= 1; y++)
            for (int x = -2; x <= 1; x++) {
                vec2 s = texelFetch(aomap, clamp(at + ivec2(x, y), ivec2(0), last), 0).rg;
                float w = max(0.0, 1.0 - abs(s.g - z0) / (0.02 * z0 + 0.05));
                sum += s.r * w; weight += w;
            }
        float open = weight > 0.0 ? sum / weight : 1.0;
        if (fr.ao.y > 1.5) c = vec3(open * open * 0.8); // test view: the occlusion alone
        else c *= mix(1.0, max(open, 0.35), fr.ao.y); // never to black: at full strength the thin leaves of a palm under other leaves came out as black specks
    }
    if (fr.misc.y > 0.0 && fr.ao.y <= 1.5) { // not in the occlusion-only test view
        ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(reflmap, 0) - 1;
        vec3 mirrored = texelFetch(reflmap, at, 0).rgb;
        if (fr.misc.x > 0.0) {
            // Wet ground is not a mirror: its roughness draws reflections out along the line
            // of sight, on screen up and down. The mean over a column of pixels at about the
            // same distance (so that it does not run across the edge of a car).
            // How far: standing water hardly, damp ground a long way.
            float z0 = texelFetch(aomap, at, 0).g, weight = 1.0;
            float reach = mix(3.4, 0.5, texelFetch(reflmap, at, 0).a);
            for (int k = -7; k <= 7; k++) {
                if (k == 0) continue;
                ivec2 q = clamp(at + ivec2(0, int(round(float(k) * reach))), ivec2(0), last);
                float w = exp(-float(k * k) / 24.0) * max(0.0, 1.0 - abs(texelFetch(aomap, q, 0).g - z0) / (0.15 * z0 + 0.1));
                mirrored += texelFetch(reflmap, q, 0).rgb * w; weight += w;
            }
            mirrored /= weight;
        }
        if (fr.misc.y > 2.5) c = texture(envmap, gl_FragCoord.xy / vec2(textureSize(scene, 0))).rgb; // test view: the probe's six views
        else if (fr.misc.y > 1.5) c = mirrored; // test view: the reflections alone
        else c += mirrored;
    }
#endif
#ifdef COMPOSE
    if ((fr.enh[4].x > 0.0 || fr.enh[4].y > 0.0) && fr.ao.y <= 1.5 && fr.misc.y <= 1.5) c = volumetric(c); // (not in the test views)
    outc = vec4(c, 1.0);
    return;
#endif
    c *= fr.fogrange.w;
    vec3 over = max(c - knee, vec3(0.0)) / (1.0 - knee);
    c = mix(c, knee + (1.0 - knee) * (1.0 - exp(-over)), step(vec3(knee), c));
    outc = vec4(pow(max(c, vec3(0.0)), vec3(1.0 / 2.2)), 1.0);
}
