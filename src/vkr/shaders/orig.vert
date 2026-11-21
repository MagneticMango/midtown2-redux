#version 450
// "Original look": what Direct3D 7's fixed pipeline did with this game's draws.
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;     // start, end
} fr;
layout(set = 0, binding = 1) uniform Lights {
    vec4 ambient;      // w = number of lights
    vec4 ldir[4];
    vec4 lcol[4];
} lt;
layout(push_constant) uniform Draw {
    mat4 world;
    vec4 diffuse;
    vec4 ambient_ref;    // material ambient, w = alpha reference
    vec4 emissive_flags; // material emissive, w = flags
    vec4 depth;          // x, y: the depth range this draw is mapped into
} dr;
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 nrm;
layout(location = 2) in vec4 col;
layout(location = 3) in vec2 uv;
layout(location = 0) out vec4 vcol;
layout(location = 1) out vec2 vuv;
layout(location = 2) out float vfog; // 1 = no fog, 0 = all fog

// The game draws most things twice (base, then a blended layer). Both must land on
// exactly the same depth.
invariant gl_Position;

void main()
{
    int flags = int(dr.emissive_flags.w);
    gl_Position = fr.viewproj * (dr.world * vec4(pos, 1.0));
    // depth 0..1 -> this draw's range (z is still multiplied by w here)
    gl_Position.z = dr.depth.x * gl_Position.w + gl_Position.z * (dr.depth.y - dr.depth.x);
    vuv = uv;
    // w is the distance along the view direction (the projection's last column is 0 0 1 0)
    vfog = (flags & 8) != 0 ? clamp((fr.fogrange.y - gl_Position.w) / (fr.fogrange.y - fr.fogrange.x), 0.0, 1.0) : 1.0;
    if ((flags & 1) != 0) {
        // Direct3D's formula. A vertex without a normal takes no light from any direction.
        vec3 n = dot(nrm, nrm) > 0.0 ? normalize(mat3(dr.world) * nrm) : vec3(0.0);
        vec4 diffuse = (flags & 16) != 0 ? col : dr.diffuse;
        vec3 c = dr.emissive_flags.rgb + lt.ambient.rgb * dr.ambient_ref.rgb;
        int count = int(lt.ambient.w);
        for (int i = 0; i < count; i++) c += lt.lcol[i].rgb * diffuse.rgb * max(dot(n, -lt.ldir[i].xyz), 0.0);
        vcol = vec4(min(c, vec3(1.0)), diffuse.a);
    } else {
        vcol = col;
    }
}
