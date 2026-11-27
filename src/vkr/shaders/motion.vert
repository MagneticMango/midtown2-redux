#version 450
// Motion vectors, second part (research 84): an object that moved since the last frame
// (a car, a person), drawn again with this frame's and the last frame's placement. The
// last placement's fourth column carries the depth range this draw is mapped into (as
// modern.vert maps it), so that the fragment stage can compare its depth with the scene's.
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
    vec4 motion;
} fr;
layout(push_constant) uniform Draw {
    mat4 world;
    mat4 prev;  // [0].w, [1].w: the depth range
} dr;
layout(location = 0) in vec3 pos;
layout(location = 0) out vec4 vnow;
layout(location = 1) out vec4 vwas;
layout(location = 2) flat out float vunknown; // 1: its motion cannot be followed (a person drawn in the world's coordinates)

invariant gl_Position;

void main()
{
    mat4 prev = dr.prev;
    float dmin = prev[0].w, dmax = prev[1].w;
    prev[0].w = 0.0; prev[1].w = 0.0;
    vunknown = prev[3].w < 0.0 ? 1.0 : 0.0;
    prev[3].w = 1.0;
    vnow = fr.viewproj * (dr.world * vec4(pos, 1.0));
    vwas = fr.prevviewproj * (prev * vec4(pos, 1.0));
    gl_Position = vnow;
    gl_Position.z = dmin * gl_Position.w + gl_Position.z * (dmax - dmin);
}
