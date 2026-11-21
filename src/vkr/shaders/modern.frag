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
} fr;
layout(set = 0, binding = 1) uniform Lights {
    vec4 ambient;      // w = number of lights
    vec4 ldir[4];
    vec4 lcol[4];
} lt;
layout(set = 1, binding = 0) uniform sampler2D tex;
layout(location = 0) in vec4 vcol;
layout(location = 1) in vec2 vuv;
layout(location = 2) in float vfog;
layout(location = 3) in vec3 vnrm;
layout(location = 0, index = 0) out vec4 outc;
layout(location = 0, index = 1) out vec4 outk; // per colour channel: how much of what is behind is covered (blended draws)

void main()
{
    int flags = int(dr.emissive_flags.w);
    vec4 c = vcol;
    if ((flags & 1) != 0) {
        vec3 n = dot(vnrm, vnrm) > 0.0 ? normalize(vnrm) : vec3(0.0);
        vec4 diffuse = (flags & 16) != 0 ? vcol : dr.diffuse;
        vec3 l = dr.emissive_flags.rgb + lt.ambient.rgb * dr.ambient_ref.rgb;
        int count = int(lt.ambient.w);
        for (int i = 0; i < count; i++) l += lt.lcol[i].rgb * diffuse.rgb * max(dot(n, -lt.ldir[i].xyz), 0.0);
        // The game's lights add up to more than white on many surfaces and Direct3D cuts
        // that off. Without the cut those surfaces come out brighter than the original
        // shows them (seen: a lit floor in London, the car's bonnet).
        c = vec4(min(l, vec3(1.0)), diffuse.a);
    }
    if ((flags & 2) != 0) c *= texture(tex, vuv);
    if ((flags & 4) != 0 && c.a <= dr.ambient_ref.w) discard;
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
            outc = vec4(add, a);
            outk = vec4(1.0 - keep, a);
            return;
        }
        // otherwise one amount for all channels
        float k = dot(keep, vec3(0.299, 0.587, 0.114));
        a = 1.0 - k;
        lin = add / max(a, 1e-4);
    }
    if ((flags & 64) != 0) lin *= fr.fogrange.z; // added light (glows): adding in linear light is weaker than adding display values
    outc = vec4(lin, a);
}
