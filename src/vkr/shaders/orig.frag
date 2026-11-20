#version 450
layout(push_constant) uniform Draw {
    mat4 world;
    vec4 diffuse;
    vec4 ambient_ref;
    vec4 emissive_flags;
} dr;
layout(set = 1, binding = 0) uniform sampler2D tex;
layout(location = 0) in vec4 vcol;
layout(location = 1) in vec2 vuv;
layout(location = 0) out vec4 outc;

void main()
{
    int flags = int(dr.emissive_flags.w);
    vec4 c = vcol;
    if ((flags & 2) != 0) c *= texture(tex, vuv);
    if ((flags & 4) != 0 && c.a <= dr.ambient_ref.w) discard;
    outc = c;
}
