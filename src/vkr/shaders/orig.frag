#version 450
layout(push_constant) uniform Draw {
    mat4 world;
    vec4 diffuse;
    vec4 ambient_ref;
    vec4 emissive_flags;
    vec4 depth;
} dr;
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 ambient;
    vec4 ldir[4];
    vec4 lcol[4];
    vec4 fogcolor;
    vec4 fogrange;
} fr;
layout(set = 1, binding = 0) uniform sampler2D tex;
layout(location = 0) in vec4 vcol;
layout(location = 1) in vec2 vuv;
layout(location = 2) in float vfog;
layout(location = 0) out vec4 outc;

void main()
{
    int flags = int(dr.emissive_flags.w);
    vec4 c = vcol;
    if ((flags & 2) != 0) c *= texture(tex, vuv);
    if ((flags & 4) != 0 && c.a <= dr.ambient_ref.w) discard;
    outc = vec4(mix(fr.fogcolor.rgb, c.rgb, vfog), c.a);
}
