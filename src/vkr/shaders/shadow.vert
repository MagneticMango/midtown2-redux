#version 450
// The scene as the sun sees it: depth only, for the shadow map.
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;
    mat4 light;        // world -> the sun's view of the shadowed area
    vec4 sun;
    vec4 cam;
} fr;
layout(push_constant) uniform Draw {
    mat4 world;
    vec4 diffuse;
    vec4 ambient_ref;
    vec4 emissive_flags;
    vec4 depth;
} dr;
layout(location = 0) in vec3 pos;
layout(location = 3) in vec2 uv;
layout(location = 0) out vec2 vuv;

void main()
{
    gl_Position = fr.light * (dr.world * vec4(pos, 1.0));
    vuv = uv;
}
