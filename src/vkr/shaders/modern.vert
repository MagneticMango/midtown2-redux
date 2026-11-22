#version 450
// Modern mode: the vertex stage only places the vertex; colour is worked out per pixel.
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;     // start, end, gain for additive draws, exposure
    mat4 light;        // world -> the sun's view of the shadowed area
    vec4 sun;          // the way sunlight travels; w = strength of its shadows, 0 = none
    vec4 cam;          // where the camera is; w = how far from it shadows reach
} fr;
layout(push_constant) uniform Draw {
    mat4 world;
    vec4 diffuse;
    vec4 ambient_ref;    // material ambient, w = alpha reference
    vec4 emissive_flags; // material emissive, w = flags
    vec4 depth;          // x, y: the depth range this draw is mapped into; z: tint by kind; w: kind
} dr;
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 nrm;
layout(location = 2) in vec4 col;
layout(location = 3) in vec2 uv;
layout(location = 0) out vec4 vcol;
layout(location = 1) out vec2 vuv;
layout(location = 2) out float vfog; // 1 = no fog, 0 = all fog
layout(location = 3) out vec3 vnrm;  // in the world; zero for a vertex without a normal
layout(location = 4) out vec3 vworld; // where the vertex is in the world

invariant gl_Position;

void main()
{
    int flags = int(dr.emissive_flags.w);
    gl_Position = fr.viewproj * (dr.world * vec4(pos, 1.0));
    if (int(dr.depth.w) == 9) {
        // A glow is a square turned to the camera, standing in the middle of its lamp: the
        // lamp's own body cut through it (seen: the lanterns of Chinatown). Its depth is
        // taken from a point up to a metre and a half nearer the camera, so that the lamp
        // does not hide its own glow while a wall in front of it still does.
        vec3 at = (dr.world * vec4(pos, 1.0)).xyz, to = fr.cam.xyz - at;
        float dist = max(length(to), 1e-3);
        vec4 nearer = fr.viewproj * vec4(at + to / dist * min(1.5, 0.5 * dist), 1.0);
        gl_Position.z = nearer.z / nearer.w * gl_Position.w;
    }
    gl_Position.z = dr.depth.x * gl_Position.w + gl_Position.z * (dr.depth.y - dr.depth.x);
    vuv = uv;
    vfog = (flags & 8) != 0 ? clamp((fr.fogrange.y - gl_Position.w) / (fr.fogrange.y - fr.fogrange.x), 0.0, 1.0) : 1.0;
    vcol = col;
    vworld = (dr.world * vec4(pos, 1.0)).xyz;
    vnrm = dot(nrm, nrm) > 0.0 ? mat3(dr.world) * nrm : vec3(0.0);
}
