#version 450
// Bloom (research 87): light spreading in the lens and the eye, from the picture in linear
// light, without a threshold: every pixel gives a small share of its light to its
// surroundings, bright ones visibly so. A chain of halvings (13 taps each, as in Jimenez's
// "Next generation post processing in Call of Duty", 2014), then back up, each level the
// one halved at its size plus the smaller one spread with a tent filter. The final pass
// mixes a few percent of the result into the picture.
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
// A tap of the picture; from the picture itself, what is not a number or infinite counts
// as black and the rest is kept within what a half float holds (one bad pixel would
// otherwise spread over the whole chain, and into the light meter that reads it).
vec3 tap(vec2 uv)
{
    vec3 c = texture(src, uv).rgb;
    if (st.a.z > 0.5) c = any(isnan(c)) || any(isinf(c)) ? vec3(0.0) : clamp(c, vec3(0.0), vec3(60000.0));
    return c;
}
// the four taps' mean, counted less where it is bright on the first halving (Karis's
// average: a single very bright pixel does not flicker through the whole chain)
vec4 box(vec3 a, vec3 b, vec3 c, vec3 d)
{
    vec3 m = (a + b + c + d) * 0.25;
    return vec4(m, st.a.z > 0.5 ? 1.0 / (1.0 + luma(m)) : 1.0);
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
    vec3 a = tap(uv + t * vec2(-2.0, -2.0)), b = tap(uv + t * vec2(0.0, -2.0)), c = tap(uv + t * vec2(2.0, -2.0));
    vec3 d = tap(uv + t * vec2(-1.0, -1.0)), e = tap(uv + t * vec2(1.0, -1.0));
    vec3 f = tap(uv + t * vec2(-2.0, 0.0)), g = tap(uv), h = tap(uv + t * vec2(2.0, 0.0));
    vec3 i = tap(uv + t * vec2(-1.0, 1.0)), j = tap(uv + t * vec2(1.0, 1.0));
    vec3 k = tap(uv + t * vec2(-2.0, 2.0)), l = tap(uv + t * vec2(0.0, 2.0)), m = tap(uv + t * vec2(2.0, 2.0));
    vec4 g0 = box(d, e, i, j), g1 = box(a, b, f, g), g2 = box(b, c, g, h), g3 = box(f, g, k, l), g4 = box(g, h, l, m);
    float w0 = 0.5 * g0.w, w1 = 0.125 * g1.w, w2 = 0.125 * g2.w, w3 = 0.125 * g3.w, w4 = 0.125 * g4.w;
    outc = vec4((g0.rgb * w0 + g1.rgb * w1 + g2.rgb * w2 + g3.rgb * w3 + g4.rgb * w4) / (w0 + w1 + w2 + w3 + w4), 1.0);
#endif
}
