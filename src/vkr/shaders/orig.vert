#version 450
// "Original look": what Direct3D 7's fixed pipeline did with this game's draws.
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 ambient;      // w = number of lights
    vec4 ldir[4];
    vec4 lcol[4];
} fr;
layout(push_constant) uniform Draw {
    mat4 world;
    vec4 diffuse;
    vec4 ambient_ref;    // material ambient, w = alpha reference
    vec4 emissive_flags; // material emissive, w = flags
} dr;
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 nrm;
layout(location = 2) in vec4 col;
layout(location = 3) in vec2 uv;
layout(location = 0) out vec4 vcol;
layout(location = 1) out vec2 vuv;

void main()
{
    int flags = int(dr.emissive_flags.w);
    gl_Position = fr.viewproj * (dr.world * vec4(pos, 1.0));
    vuv = uv;
    if ((flags & 1) != 0) {
        vec3 n = normalize(mat3(dr.world) * nrm);
        vec3 c = dr.emissive_flags.rgb + fr.ambient.rgb * dr.ambient_ref.rgb;
        int count = int(fr.ambient.w);
        for (int i = 0; i < count; i++) c += fr.lcol[i].rgb * dr.diffuse.rgb * max(dot(n, -fr.ldir[i].xyz), 0.0);
        vcol = vec4(min(c, vec3(1.0)), dr.diffuse.a);
    } else {
        vcol = col;
    }
}
