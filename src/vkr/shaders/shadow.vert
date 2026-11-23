#version 450
// The scene as the sun sees it: depth only, for the shadow map.
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;
    mat4 light;        // world -> the sun's view of the shadowed area
    vec4 sun;          // the way sunlight travels; w = strength of its shadows, 0 = none
    vec4 cam;          // where the camera is; w = how far from it shadows reach
    vec4 proj;
    vec4 ao;
    vec4 rect;
    vec4 misc;         // x = how wet the ground is (rain), y = strength of reflections (0 = off, 2 = show them alone), z = time in seconds, w = 1: the sky map is there
    vec4 viewrot[3];
    vec4 vp;
    vec4 local;        // x = number of lights at places for this view, y = their strength, z = rain rings on standing water (0 = none), w = surface detail (0 = none)
    vec4 relief;       // x = metres the windows marked in the maps sit back in the wall (0 = flat), y = grain on the ground (0 = none)
    vec4 ground;       // x = metres the joints between pavement slabs are deep, y = wheel tracks on roads, z = rain water gathers in tracks and joints, w = grass blades' height
    vec4 plants;       // x = wind, y = made-up detail on trunks, z = time in seconds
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

// Wind in palms and trees (draws marked 4096). A tree is drawn about its own middle; the
// renderer puts the height of its foot and its full height into two otherwise empty
// places of the world matrix. The trunk bends more the higher up, the leaves flutter more
// the further out; gusts travel over the city so that trees do not sway in step.
vec3 swayed(vec3 at, vec3 local, vec3 origin, float foot, float tall)
{
    float up = clamp((local.y - foot) / max(tall, 1.0), 0.0, 1.0), t = fr.plants.z;
    float phase = origin.x * 0.37 + origin.z * 0.23, reach = length(local.xz);
    float gust = 0.55 + 0.45 * sin(t * 0.31 + origin.x * 0.021 + origin.z * 0.013);
    float bend = (0.45 + 0.6 * sin(t * 0.9 + phase) + 0.25 * sin(t * 1.7 + phase * 1.3)) * gust;
    vec3 d = vec3(0.94, 0.0, 0.33) * bend * up * up * 0.032 * tall;
    d.y += sin(t * 2.3 + phase + reach * 1.1) * 0.09 * reach * up * gust;
    d.xz += vec2(sin(t * 3.1 + local.x * 0.8 + phase), cos(t * 2.7 + local.z * 0.8 + phase)) * 0.035 * reach * up;
    return at + d * fr.plants.x;
}

void main()
{
    mat4 world = dr.world;
    vec4 at;
    if ((int(dr.emissive_flags.w) & 4096) != 0) {
        float foot = world[0].w, tall = world[1].w;
        world[0].w = 0.0; world[1].w = 0.0;
        at = world * vec4(pos, 1.0);
        if (fr.plants.x > 0.0) at.xyz = swayed(at.xyz, pos, world[3].xyz, foot, tall);
    } else at = world * vec4(pos, 1.0);
    gl_Position = fr.light * at;
    vuv = uv;
}
