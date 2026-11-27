#version 450
// Motion vectors, second part (research 84): where an object that moved is what the
// picture shows (its depth is the scene's, within a little), its own motion replaces the
// camera's. Hidden parts leave the camera's motion of what hides them.
// Compiled twice: with MSAA defined the depth is a multisampled image (its first sample is read).
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;
    mat4 light;
    vec4 sun;
    vec4 cam;
    vec4 proj;         // x scale, y scale, the two depth terms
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
    vec4 motion;       // zw = this frame's shift (temporal smoothing), clip space
} fr;
#ifdef MSAA
layout(set = 0, binding = 3) uniform sampler2DMS depthmap;
#else
layout(set = 0, binding = 3) uniform sampler2D depthmap;
#endif
layout(location = 0) in vec4 vnow;
layout(location = 1) in vec4 vwas;
layout(location = 2) flat in float vunknown;
layout(location = 0) out vec2 outc;

void main()
{
    float scene = texelFetch(depthmap, ivec2(gl_FragCoord.xy), 0).r;
    float zs = fr.proj.w / (scene - fr.proj.z), zf = fr.proj.w / (gl_FragCoord.z - fr.proj.z);
    if (scene >= 0.99999 || zf > zs * 1.01 + 0.05 || vwas.w <= 1.0e-4) discard; // hidden, or behind the last frame's camera
    if (vunknown > 0.5) { outc = vec2(100.0); return; } // not known: nothing is taken from earlier frames here
    vec2 nd = vnow.xy / vnow.w - fr.motion.zw; // without this frame's shift
    vec2 now = vec2(0.5 + 0.5 * nd.x, 0.5 - 0.5 * nd.y) * fr.vp.zw + fr.vp.xy;
    vec2 was = vec2(0.5 + 0.5 * vwas.x / vwas.w, 0.5 - 0.5 * vwas.y / vwas.w) * fr.vp.zw + fr.vp.xy;
    outc = now - was;
}
