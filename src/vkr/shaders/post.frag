#version 450
// From the linear picture with headroom to what the screen shows: exposure, a shoulder
// that bends everything above the knee into the range below white instead of cutting it
// off, then display values. Below the knee the picture is left exactly as it is.
// Compiled three times (research 86): as it is (the modern look); with COMPOSE the scene
// with occlusion and reflections only, in linear light, for the enhanced options' passes;
// with FINAL from their result to the screen (exposure, tone curve, sharpening), and the
// camera effects of research 87 that belong there: bloom laid over, automatic exposure,
// the lens (colour fringes, vignette, film grain).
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
#ifdef FINAL
    vec4 enh[12];      // the camera effects (vkr_vk.c, frame_ubo): [1] bloom, [2] automatic exposure, [3] lens
#endif
} fr;
#ifdef FINAL
layout(set = 1, binding = 1) uniform sampler2D bloommap; // the bloom chain's result (half size; the picture itself while it has none)

// a whole-number hash of three numbers (pcg3d): the grain's per pixel and frame
uvec3 pcg3(uvec3 v)
{
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}
#endif
layout(set = 0, binding = 4) uniform sampler2D aomap; // r = how open each pixel is, g = its distance
layout(set = 0, binding = 5) uniform sampler2D reflmap; // the light reflections add
layout(set = 0, binding = 6) uniform sampler2D envmap; // the probe, for its test view
#ifdef FINAL
layout(set = 0, binding = 8) uniform sampler2D motionmap; // how far each pixel moved since the last frame (fractions of the picture; 100 = not known)
#endif
layout(set = 1, binding = 0) uniform sampler2D scene;
layout(location = 0) out vec4 outc;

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
    bool other_view = fr.rect.z > 0.0 && uv.x >= fr.rect.x && uv.y >= fr.rect.y && uv.x < fr.rect.x + fr.rect.z && uv.y < fr.rect.y + fr.rect.w; // (the map: no lens there)
    if (fr.enh[3].y > 0.0 && !other_view) {
        // Colour fringes (lateral chromatic aberration): the lens makes red a touch larger
        // than green and blue a touch smaller, about the picture's centre; nothing at the
        // centre, a pixel or two at the corners.
        vec2 d = uv - 0.5;
        vec3 here = texture(scene, uv).rgb;
        c.r += texture(scene, 0.5 + d * (1.0 - fr.enh[3].y)).r - here.r;
        c.b += texture(scene, 0.5 + d * (1.0 + fr.enh[3].y)).b - here.b;
        c = max(c, vec3(0.0));
    }
    if (fr.enh[1].x > 0.0) c += texture(bloommap, uv).rgb * (fr.enh[1].y * fr.enh[1].x); // bloom: the light above the knee, spread around (research 92: added, no longer mixed: the colours stay)
    c *= fr.enh[2].x; // automatic exposure (1 = none)
    if (fr.enh[3].x > 0.0 && !other_view) {
        // Vignette: less light towards the corners, as a lens gives (the fourth power of the
        // angle's cosine, near enough): nothing at the centre, enh[3].x less at the corners.
        vec2 d = (uv - 0.5) * vec2(size.x / size.y, 1.0);
        float r2 = dot(d, d) / dot(vec2(0.5 * size.x / size.y, 0.5), vec2(0.5 * size.x / size.y, 0.5));
        c *= 1.0 - fr.enh[3].x * r2 * (0.6 + 0.4 * r2);
    }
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
    outc = vec4(c, 1.0);
    return;
#endif
    c *= fr.fogrange.w;
    vec3 over = max(c - knee, vec3(0.0)) / (1.0 - knee);
    c = mix(c, knee + (1.0 - knee) * (1.0 - exp(-over)), step(vec3(knee), c));
    outc = vec4(pow(max(c, vec3(0.0)), vec3(1.0 / 2.2)), 1.0);
#ifdef FINAL
    if (fr.enh[3].z > 0.0 && !other_view) {
        // Film grain: a new pattern every frame, from a whole-number hash of the pixel and the
        // frame (two draws summed: finer than flat noise), strongest in the mid tones.
        uvec3 h = pcg3(uvec3(uvec2(gl_FragCoord.xy), uint(fr.enh[3].w)));
        float n = float(h.x >> 8) / 16777216.0 + float(h.y >> 8) / 16777216.0 - 1.0;
        float l = dot(outc.rgb, vec3(0.2126, 0.7152, 0.0722));
        outc.rgb = clamp(outc.rgb + n * fr.enh[3].z * (0.35 + 2.6 * l * (1.0 - l)), 0.0, 1.0);
    }
#endif
}
