#version 450
// Motion blur (research 87): each pixel the mean of the picture along its own motion vector
// over the time the shutter is open (a share of the frame), centred on the pixel. Depth
// decides what may count (after McGuire et al., "A reconstruction filter for plausible
// motion blur", 2012): a sample in front of the pixel counts as far as its own blur reaches
// the pixel, one behind as far as the pixel's blur reaches it. So the player's car, which
// moves with the camera and does not move on the picture, stays sharp, and neither it nor
// the background is smeared over the other at its edges.
// Compiled twice: with MSAA defined the depth is a multisampled image (its first sample).
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;
    mat4 light;
    vec4 sun;
    vec4 cam;
    vec4 proj;         // of the road view's projection: x scale, y scale, the two depth terms
    vec4 ao;
    vec4 rect;         // a part of the picture that belongs to another view (the map): x, y, w, h in 0..1; w = 0: none
    vec4 misc;
    vec4 viewrot[3];
    vec4 vp;           // where on the picture the road view is: x, y, width, height as fractions
    vec4 local;
    vec4 relief;
    vec4 ground;
    vec4 plants;
    vec4 test;
    mat4 prevviewproj;
    vec4 motion;
    vec4 taa;
    vec4 enh[14];      // [0]: x the shutter (share of the frame), y the longest blur (fraction of the picture's width), z the frame's number
} fr;
#ifdef MSAA
layout(set = 0, binding = 3) uniform sampler2DMS depthmap;
#else
layout(set = 0, binding = 3) uniform sampler2D depthmap;
#endif
layout(set = 0, binding = 8) uniform sampler2D motionmap; // fractions of the picture; 100 = not known
layout(set = 1, binding = 0) uniform sampler2D scene;
layout(location = 0) out vec4 outc;

const int TAPS = 10;

float dist_at(ivec2 p)
{
    float d = texelFetch(depthmap, p, 0).r;
    return d >= 0.99999 ? 1.0e5 : fr.proj.w / (d - fr.proj.z);
}
// 1 where a is in front of b (by more than a little of the distance), 0 where behind, soft between
float in_front(float a, float b) { return clamp(1.0 - (a - b) / (0.02 * b + 0.05), 0.0, 1.0); }
float cone(float d, float len) { return clamp(1.0 - d / max(len, 1.0e-3), 0.0, 1.0); }
float cylinder(float d, float len) { return 1.0 - smoothstep(0.95 * len, 1.05 * len + 1.0e-3, d); }

void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(scene, 0) - 1;
    vec2 size = vec2(textureSize(scene, 0)), uv = gl_FragCoord.xy / size;
    vec3 c = texelFetch(scene, at, 0).rgb;
    vec2 v = texelFetch(motionmap, at, 0).rg;
    bool other_view = fr.rect.z > 0.0 && uv.x >= fr.rect.x && uv.y >= fr.rect.y && uv.x < fr.rect.x + fr.rect.z && uv.y < fr.rect.y + fr.rect.w;
    if (v.x > 50.0 || other_view) { outc = vec4(c, 1.0); return; }
    vec2 px = v * fr.enh[0].x * size; // the blur in pixels over the shutter's time
    float len = length(px), longest = fr.enh[0].y * size.x;
    if (len > longest) { px *= longest / len; len = longest; }
    if (len < 0.5) { outc = vec4(c, 1.0); return; } // (still on the picture: the player's car, a paused scene)
    float zc = dist_at(at);
    // a different start along the line for each pixel and frame (a whole-number hash), so that
    // the few samples leave no bands
    uint h = uint(at.x) * 1973u + uint(at.y) * 9277u + uint(fr.enh[0].z) * 26699u;
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du; h ^= h >> 12;
    float jitter = float(h & 1023u) / 1024.0 - 0.5;
    vec3 sum = c / max(len, 1.0);
    float weight = 1.0 / max(len, 1.0);
    for (int k = 0; k < TAPS; k++) {
        float t = (float(k) + 0.5 + jitter) / float(TAPS) - 0.5; // -0.5 .. 0.5 of the blur
        vec2 o = px * t;
        ivec2 q = clamp(at + ivec2(round(o)), ivec2(0), last);
        float d = length(o);
        float zs = dist_at(q);
        vec2 vs = texelFetch(motionmap, q, 0).rg;
        float ls = vs.x > 50.0 ? 0.0 : min(length(vs * fr.enh[0].x * size), longest);
        float w = in_front(zs, zc) * cone(d, ls) + in_front(zc, zs) * cone(d, len) + cylinder(d, ls) * cylinder(d, len) * 2.0;
        sum += texture(scene, uv + o / size).rgb * w;
        weight += w;
    }
    outc = vec4(sum / weight, 1.0);
}
