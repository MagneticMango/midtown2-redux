#version 450
// Bloom (research 87, 92): light spreading in the lens and the eye, from the picture in linear
// light: what lies above a soft knee (camfx.h, camfx_bloom_part; research 92: without one,
// every pixel gave a share and the whole picture's colours greyed by day). The fourth channel
// carries the full luminance down the chain for the light meter (automatic exposure). A chain of halvings (13 taps each, as in Jimenez's
// "Next generation post processing in Call of Duty", 2014), then back up, each level the
// one halved at its size plus the smaller one spread with a tent filter. The final pass
// adds a share of the result to the picture.
// Compiled twice: as it is the halving (target half the size of `src`); with UP the way
// back (target the size of `src`, `smaller` the level below, already summed).
layout(push_constant) uniform Step { vec4 a; } st; // xy = 1 / the target's size; z = 1: the first halving, from the picture itself
layout(set = 1, binding = 0) uniform sampler2D src;
#ifdef UP
layout(set = 1, binding = 1) uniform sampler2D smaller;
#endif
layout(location = 0) out vec4 outc;

#ifndef UP
float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
// camfx_bloom_part (camfx.h): the share of a pixel's light that spreads
float bloom_part(float lum)
{
    float s = clamp(lum - 1.0 + 0.5, 0.0, 2.0 * 0.5); // CAMFX_BLOOM_KNEE, CAMFX_BLOOM_SOFT
    s = max(s * s / (4.0 * 0.5), lum - 1.0);
    return lum > 1e-6 ? s / lum : 0.0;
}
// A tap of the picture; from the picture itself, what is not a number or infinite counts
// as black and the rest is kept within what a half float holds (one bad pixel would
// otherwise spread over the whole chain, and into the light meter that reads it).
vec4 tap(vec2 uv)
{
    vec4 c = texture(src, uv);
    if (st.a.z > 0.5) { // from the picture: the light that spreads, and the luminance
        vec3 p = any(isnan(c.rgb)) || any(isinf(c.rgb)) ? vec3(0.0) : clamp(c.rgb, vec3(0.0), vec3(60000.0));
        float l = luma(p);
        c = vec4(p * bloom_part(l), l);
    }
    return c;
}
// the four taps' mean, counted less where it is bright on the first halving (Karis's
// average: a single very bright pixel does not flicker through the whole chain)
vec4 box(vec4 a, vec4 b, vec4 c, vec4 d, out float w)
{
    vec4 m = (a + b + c + d) * 0.25;
    w = st.a.z > 0.5 ? 1.0 / (1.0 + m.a) : 1.0; // (by the full luminance: the meter reads as before)
    return m;
}
#endif

void main()
{
    vec2 uv = gl_FragCoord.xy * st.a.xy;
#ifdef UP
    vec2 t = 1.0 / vec2(textureSize(smaller, 0));
    vec3 s = (texture(smaller, uv + vec2(-t.x, -t.y)).rgb + 2.0 * texture(smaller, uv + vec2(0.0, -t.y)).rgb + texture(smaller, uv + vec2(t.x, -t.y)).rgb
            + 2.0 * texture(smaller, uv + vec2(-t.x, 0.0)).rgb + 4.0 * texture(smaller, uv).rgb + 2.0 * texture(smaller, uv + vec2(t.x, 0.0)).rgb
            + texture(smaller, uv + vec2(-t.x, t.y)).rgb + 2.0 * texture(smaller, uv + vec2(0.0, t.y)).rgb + texture(smaller, uv + vec2(t.x, t.y)).rgb) / 16.0;
    outc = vec4(texelFetch(src, ivec2(gl_FragCoord.xy), 0).rgb + s, 1.0);
#else
    vec2 t = 1.0 / vec2(textureSize(src, 0));
    vec4 a = tap(uv + t * vec2(-2.0, -2.0)), b = tap(uv + t * vec2(0.0, -2.0)), c = tap(uv + t * vec2(2.0, -2.0));
    vec4 d = tap(uv + t * vec2(-1.0, -1.0)), e = tap(uv + t * vec2(1.0, -1.0));
    vec4 f = tap(uv + t * vec2(-2.0, 0.0)), g = tap(uv), h = tap(uv + t * vec2(2.0, 0.0));
    vec4 i = tap(uv + t * vec2(-1.0, 1.0)), j = tap(uv + t * vec2(1.0, 1.0));
    vec4 k = tap(uv + t * vec2(-2.0, 2.0)), l = tap(uv + t * vec2(0.0, 2.0)), m = tap(uv + t * vec2(2.0, 2.0));
    float k0, k1, k2, k3, k4;
    vec4 g0 = box(d, e, i, j, k0), g1 = box(a, b, f, g, k1), g2 = box(b, c, g, h, k2), g3 = box(f, g, k, l, k3), g4 = box(g, h, l, m, k4);
    float w0 = 0.5 * k0, w1 = 0.125 * k1, w2 = 0.125 * k2, w3 = 0.125 * k3, w4 = 0.125 * k4;
    outc = (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / (w0 + w1 + w2 + w3 + w4);
#endif
}
