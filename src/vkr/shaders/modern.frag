#version 450
// Modern mode. The picture is built in linear light in a target with headroom above white
// and brought to the screen by post.frag.
//
// The game's colours, lights and materials were made for arithmetic on display values, so
// a surface's own colour is still worked out that way (the same formula as the original
// look, but per pixel) and then converted. What happens
// between surfaces (blending, edge smoothing) happens in linear light.
layout(push_constant) uniform Draw {
    mat4 world;
    vec4 diffuse;
    vec4 ambient_ref;
    vec4 emissive_flags;
    vec4 depth;
} dr;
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
    vec4 misc;         // x = how wet the ground is (rain), y = strength of reflections (0 = off, 2 = show them alone)
} fr;
layout(set = 0, binding = 1) uniform Lights {
    vec4 ambient;      // w = number of lights
    vec4 ldir[4];
    vec4 lcol[4];
} lt;
layout(set = 0, binding = 2) uniform sampler2DShadow shadowmap; // depth of the scene as the sun sees it
layout(set = 1, binding = 0) uniform sampler2D tex;
layout(location = 0) in vec4 vcol;
layout(location = 1) in vec2 vuv;
layout(location = 2) in float vfog;
layout(location = 3) in vec3 vnrm;
layout(location = 4) in vec3 vworld;
layout(location = 0, index = 0) out vec4 outc;
layout(location = 0, index = 1) out vec4 outk; // per colour channel: how much of what is behind is covered (blended draws)

// Smooth noise over the ground, 0..1: where the puddles are.
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float patches(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}

// 0 within the sun shadows' reach, 1 beyond it.
float beyond(vec3 where) { return smoothstep(0.8, 1.0, distance(where, fr.cam.xyz) / fr.cam.w); }

// How much of the sun reaches a point: 1 = all, 0 = none.
float sunlight(vec3 where, vec3 normal)
{
    vec4 lp = fr.light * vec4(where + normal * 0.05, 1.0); // a little off the surface, so it does not shade itself
    vec3 at = vec3(lp.xy * 0.5 + 0.5, lp.z);
    if (any(lessThan(at.xy, vec2(0.0))) || any(greaterThan(at.xy, vec2(1.0))) || at.z >= 1.0) return 1.0;
    float texel = 1.0 / float(textureSize(shadowmap, 0).x), lit = 0.0;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) lit += texture(shadowmap, vec3(at.xy + vec2(x, y) * texel, at.z)); // each a smoothed comparison
    lit /= 9.0;
    return mix(lit, 1.0, beyond(where)); // fade out where the map ends
}

void main()
{
    int flags = int(dr.emissive_flags.w);
    int kind = int(dr.depth.w);
    vec4 c = vcol;
    // Sun shadows: on everything but the sky, the game's own shadows, glows, effects and
    // layers that add light. Blended surfaces take them too: the game draws everything
    // with a cut-out texture that way (trees, fences, many building fronts), and a
    // marking painted on a shaded road is in the shade as well.
    bool shadowed = fr.sun.w > 0.0 && (flags & 64) == 0 && kind != 1 && kind != 8 && kind != 9 && kind != 10;
    float sun = 1.0; // how much of the sun reaches this pixel
    vec3 flat_normal = vec3(0.0);
    if (shadowed) {
        flat_normal = normalize(cross(dFdx(vworld), dFdy(vworld)));
        if (dot(flat_normal, fr.cam.xyz - vworld) < 0.0) flat_normal = -flat_normal;
        sun = mix(1.0, sunlight(vworld, flat_normal), fr.sun.w);
    }
    bool lit_here = false; // lit by the game's lights, the sun among them: its share is taken away in the shade
    if ((flags & 1) != 0) {
        vec3 n = dot(vnrm, vnrm) > 0.0 ? normalize(vnrm) : vec3(0.0);
        vec4 diffuse = (flags & 16) != 0 ? vcol : dr.diffuse;
        vec3 l = dr.emissive_flags.rgb + lt.ambient.rgb * dr.ambient_ref.rgb;
        int count = int(lt.ambient.w);
        for (int i = 0; i < count; i++) {
            // In the sun's shadow its own light is missing; the other lights and the ambient light stay.
            bool is_sun = dot(lt.ldir[i].xyz, fr.sun.xyz) > 0.999;
            if (is_sun && dot(n, n) > 0.0) lit_here = true;
            float reaches = shadowed && is_sun ? sun : 1.0;
            l += lt.lcol[i].rgb * diffuse.rgb * max(dot(n, -lt.ldir[i].xyz), 0.0) * reaches;
        }
        // The game's lights add up to more than white on many surfaces and Direct3D cuts
        // that off. Without the cut those surfaces come out brighter than the original
        // shows them (seen: a lit floor in London, the car's bonnet).
        c = vec4(min(l, vec3(1.0)), diffuse.a);
    }
    if ((flags & 2) != 0) c *= texture(tex, vuv);
    if ((flags & 4) != 0 && c.a <= dr.ambient_ref.w) discard;
    if (shadowed && !lit_here) {
        // What the game lit beforehand (the city's vertex colours), or lights without the
        // sun (ambient light only, no normals), knows nothing of where
        // the sun stands: there the shade is darker and cooler, lit by the sky alone, and
        // a wall facing away from the sun is in the shade as well.
        // A cut-out surface (a leaf, a fence) is a thin card: lit from behind it is bright as well.
        float facing = dot(flat_normal, -fr.sun.xyz);
        if ((flags & 6) == 6 && (flags & 36) != 0) facing = abs(facing);
        float lit = mix(1.0, smoothstep(0.0, 0.15, facing), fr.sun.w) * sun;
        c.rgb *= mix(vec3(0.50, 0.55, 0.68), vec3(1.0), lit);
    }
    // The game's own flat shadows stay where the sun's do not reach: beyond the map's
    // range, and as far as the sun's are weak (overcast).
    if (kind == 8 && fr.sun.w > 0.0) c.a *= 1.0 - fr.sun.w * (1.0 - beyond(vworld));
    // How mirror-like the pixel is, for the reflection pass (kept in the picture's alpha):
    // car paint and glass always, ground that faces up when it rains, in puddles more
    // than between them, grass hardly. Wet ground is also darker.
    float mirror = 0.0;
    bool solid_kind = kind != 1 && kind != 8 && kind != 9 && kind != 10;
    if (fr.misc.y > 0.0 && solid_kind && (flags & 64) == 0) {
        if (kind == 4) mirror = 0.5;
        if (fr.misc.x > 0.0) {
            if (!shadowed) {
                flat_normal = normalize(cross(dFdx(vworld), dFdy(vworld)));
                if (dot(flat_normal, fr.cam.xyz - vworld) < 0.0) flat_normal = -flat_normal;
            }
            // Wet ground is two things. Standing water: puddles with a clear outline, of all
            // sizes, only where the ground is level; they mirror sharply and strongly. Damp
            // ground between them: a weak, drawn-out sheen that follows the surface: tar and
            // cracks (the texture's dark parts) hold water and shine, bright grains and paint
            // stand dry above it. The reflection pass reads values above about 0.5 as standing water.
            float wet = fr.misc.x * smoothstep(0.75, 0.95, flat_normal.y);
            float level = smoothstep(0.985, 0.998, flat_normal.y);
            float water = 0.5 * patches(vworld.xz * 0.07) + 0.3 * patches(vworld.xz * 0.23 + 7.3) + 0.2 * patches(vworld.xz * 0.9 + 3.1);
            float puddle = smoothstep(0.555, 0.60, water) * level;
            bool grass = c.g > c.r * 1.15 && c.g > c.b * 1.15;
            float bright = dot(c.rgb, vec3(0.299, 0.587, 0.114));
            float damp = clamp(0.42 - 0.9 * bright, 0.06, 0.34) * (0.7 + 0.6 * patches(vworld.xz * 2.7)); // by the surface's own grain
            mirror = max(mirror, wet * (grass ? 0.05 : mix(damp, 1.0, puddle)));
            c.rgb *= mix(1.0, grass ? 0.9 : mix(0.82, 0.55, puddle), wet);
        }
    }
    mirror *= clamp(vfog, 0.0, 1.0); // what the haze has swallowed mirrors nothing
    vec3 shown = mix(fr.fogcolor.rgb, c.rgb, vfog);
    if (dr.depth.z > 0.5) { // debugging: tint by what the draw belongs to (kind + 1)
        const vec3 tint[12] = vec3[12](vec3(1, 0, 1), vec3(0.3, 0.6, 1), vec3(0.6, 0.6, 0.6), vec3(0.9, 0.6, 0.2), vec3(1, 0.1, 0.1), vec3(1, 1, 0),
                                       vec3(0.1, 0.8, 0.1), vec3(0, 1, 1), vec3(0, 0, 0), vec3(1, 1, 1), vec3(0.6, 0.2, 1), vec3(1, 0, 1));
        shown = mix(shown, tint[min(int(dr.depth.z) - 1, 11)], 0.55);
    }
    vec3 lin = pow(max(shown, vec3(0.0)), vec3(2.2));
    float a = c.a;
    outk = vec4(a);
    if ((flags & 32) != 0) {
        // Blended over what is behind. The game's amounts were chosen for mixing display
        // values: shown * a + behind * (1 - a). Mixing linear light with the same amount
        // gives another picture (its flat shadows would fade). What the game's mix gives
        // cannot be written as one mix of linear light for every "behind", so per colour
        // channel we take the mix that agrees with it for a dark and for a bright one:
        // exact where the layer is black, close elsewhere.
        const float d1 = 0.15, d2 = 0.85;
        vec3 s = clamp(shown, 0.0, 1.0);
        vec3 f1 = pow(s * a + d1 * (1.0 - a), vec3(2.2)), f2 = pow(s * a + d2 * (1.0 - a), vec3(2.2));
        vec3 keep = clamp((f2 - f1) / (pow(d2, 2.2) - pow(d1, 2.2)), 0.0, 1.0); // share of what is behind that stays
        vec3 add = max(f1 - keep * pow(d1, 2.2), vec3(0.0));
        if ((flags & 128) != 0) { // the device can blend per channel: result = add + behind * keep
            outc = vec4(add, mirror);                       // alpha: how mirror-like, laid over what is behind by the layer's own amount
            outk = vec4(1.0 - keep, solid_kind ? a : 0.0);  // the game's shadows and effects leave that of the ground as it is
            return;
        }
        // otherwise one amount for all channels
        float k = dot(keep, vec3(0.299, 0.587, 0.114));
        a = 1.0 - k;
        lin = add / max(a, 1e-4);
    }
    if ((flags & 64) != 0) lin *= fr.fogrange.z; // added light (glows): adding in linear light is weaker than adding display values
    outc = vec4(lin, (flags & 96) == 0 ? mirror : a); // not blended: alpha is free to carry how mirror-like the pixel is
}
