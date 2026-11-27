#version 450
// Temporal smoothing (research 86): the scene is drawn each frame with its camera shifted
// by a fraction of a pixel (a different one each frame); each pixel is the mean of this
// frame's sample and the last frames' picture, fetched where this pixel's surface was then
// (the motion vectors). What the last picture holds there is kept within the range of this
// frame's 3x3 neighbourhood (variance clipping, in luma and chroma), so that what was
// uncovered or changed does not leave trails; with fast motion this frame counts more.
// The mean is taken with bright pixels counted less (a tone curve first, undone after),
// so that single bright samples do not flicker.
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;
    mat4 light;
    vec4 sun;
    vec4 cam;
    vec4 proj;
    vec4 ao;
    vec4 rect;
    vec4 misc;
    vec4 viewrot[3];
    vec4 vp;
    vec4 local;
    vec4 relief;
    vec4 ground;
    vec4 plants;
    vec4 test;
    mat4 prevviewproj;
    vec4 motion;       // zw = this frame's shift in clip space
    vec4 taa;          // x = the history's share, z = 1: there is a history
} fr;
layout(set = 0, binding = 8) uniform sampler2D motionmap; // fractions of the picture; 100 = not known
layout(set = 0, binding = 9) uniform sampler2D history;   // the last frame's result
layout(set = 1, binding = 0) uniform sampler2D scene;     // this frame, composed
layout(location = 0) out vec4 outc;

vec3 squash(vec3 c) { return c / (1.0 + max(c.r, max(c.g, c.b))); }
vec3 unsquash(vec3 c) { return c / max(1.0 - max(c.r, max(c.g, c.b)), 1.0e-4); }
vec3 ycocg(vec3 c) { return vec3(0.25 * c.r + 0.5 * c.g + 0.25 * c.b, 0.5 * c.r - 0.5 * c.b, -0.25 * c.r + 0.5 * c.g - 0.25 * c.b); }
vec3 rgb(vec3 c) { return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }

void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(scene, 0) - 1;
    vec2 size = vec2(textureSize(scene, 0));
    vec3 c = squash(max(texelFetch(scene, at, 0).rgb, vec3(0.0)));
    vec3 m1 = vec3(0.0), m2 = vec3(0.0), cur = ycocg(c);
    vec2 v = texelFetch(motionmap, at, 0).rg, best = v;
    float fast = dot(v, v);
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            ivec2 q = clamp(at + ivec2(x, y), ivec2(0), last);
            vec3 s = ycocg(squash(max(texelFetch(scene, q, 0).rgb, vec3(0.0))));
            vec2 w = texelFetch(motionmap, q, 0).rg;
            m1 += s; m2 += s * s;
            if (w.x < 50.0 && dot(w, w) > fast) { fast = dot(w, w); best = w; } // the edge of a moving thing: its own motion
        }
    if (fr.taa.z < 0.5 || v.x > 50.0) { outc = vec4(unsquash(c), 1.0); return; } // no history, or not known here
    vec2 was = gl_FragCoord.xy / size - best;
    if (any(lessThan(was, vec2(0.0))) || any(greaterThan(was, vec2(1.0)))) { outc = vec4(unsquash(c), 1.0); return; } // came from outside the picture
    vec3 mean = m1 / 9.0, sigma = sqrt(max(m2 / 9.0 - mean * mean, vec3(0.0)));
    vec3 h = ycocg(squash(max(texture(history, was).rgb, vec3(0.0))));
    // clip the history towards this frame's mean, into the box of mean +- 1.25 sigma
    vec3 lo = mean - 1.25 * sigma, hi = mean + 1.25 * sigma, d = h - mean, e = max(hi - mean, vec3(1.0e-5));
    float k = max(abs(d.x) / e.x, max(abs(d.y) / e.y, abs(d.z) / e.z));
    if (k > 1.0) h = mean + d / k;
    float moving = clamp(length(best * size) / 12.0, 0.0, 1.0); // pixels per frame
    float share = mix(fr.taa.x, fr.taa.x * 0.75, moving);
    outc = vec4(unsquash(rgb(mix(cur, h, share))), 1.0);
}
