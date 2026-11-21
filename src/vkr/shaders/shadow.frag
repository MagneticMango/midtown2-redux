#version 450
// Shadow map: nothing to colour. Cut-out textures (leaves, fences) cast cut-out shadows:
// with an alpha test at the game's reference value, with blending at half.
layout(push_constant) uniform Draw {
    mat4 world;
    vec4 diffuse;
    vec4 ambient_ref;    // w = alpha reference
    vec4 emissive_flags; // w = flags
    vec4 depth;
} dr;
layout(set = 1, binding = 0) uniform sampler2D tex;
layout(location = 0) in vec2 vuv;

void main()
{
    int flags = int(dr.emissive_flags.w);
    if ((flags & 2) != 0 && (flags & 36) != 0) {
        float a = texture(tex, vuv).a * dr.diffuse.a;
        if (a <= ((flags & 32) != 0 ? max(dr.ambient_ref.w, 0.5) : dr.ambient_ref.w)) discard;
    }
}
