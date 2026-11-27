#version 450
// Depth of field (research 87): the camera focused on the player's car, the street around
// it sharp, and what lies farther softer the farther it is, as through a lens focused at a
// few times the car's distance (the circle of confusion of a thin lens: its largest size
// times 1 - that distance / distance); nothing nearer is blurred. (Focused on the car
// itself, a lens that softens the far city at all softens the street at 10 to 30 m nearly
// as much: it looked like a miniature, research 87.)
// The focus is the nearest surface in a small grid in the lower middle of the road view,
// where the car stands in the chase views (and the road just ahead in the bumper view),
// kept within a range. A gather over a disc of up to the pixel's own circle: a sample
// counts only as far as its own circle reaches the pixel, so the sharp car is not smeared
// over the blurred background beside it, and nothing blurred is laid over the car.
// Compiled twice: with MSAA defined the depth is a multisampled image (its first sample).
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;
    mat4 light;
    vec4 sun;
    vec4 cam;
    vec4 proj;         // of the road view's projection: x scale, y scale, the two depth terms
    vec4 ao;
    vec4 rect;         // a part of the picture that belongs to another view (the map): x, y, w, h in 0..1; w = 0: none
    vec4 misc;
    vec4 viewrot[3];
    vec4 vp;           // where on the picture the road view is: x, y, width, height as fractions
    vec4 local;
    vec4 relief;
    vec4 ground;
    vec4 plants;
    vec4 test;
    mat4 prevviewproj;
    vec4 motion;
    vec4 taa;
    vec4 enh[12];      // [4]: x the largest radius in pixels, y z the nearest and farthest focus (metres), w how many times the focus stays sharp
} fr;
#ifdef MSAA
layout(set = 0, binding = 3) uniform sampler2DMS depthmap;
#else
layout(set = 0, binding = 3) uniform sampler2D depthmap;
#endif
layout(set = 1, binding = 0) uniform sampler2D scene;
layout(location = 0) out vec4 outc;

const int TAPS = 24;

float dist_at(ivec2 p)
{
    float d = texelFetch(depthmap, p, 0).r;
    return d >= 0.99999 ? 1.0e5 : fr.proj.w / (d - fr.proj.z);
}

void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(scene, 0) - 1;
    vec2 size = vec2(textureSize(scene, 0)), uv = gl_FragCoord.xy / size;
    vec3 c = texelFetch(scene, at, 0).rgb;
    bool other_view = fr.rect.z > 0.0 && uv.x >= fr.rect.x && uv.y >= fr.rect.y && uv.x < fr.rect.x + fr.rect.z && uv.y < fr.rect.y + fr.rect.w;
    bool outside = any(lessThan(uv, fr.vp.xy)) || any(greaterThan(uv, fr.vp.xy + fr.vp.zw));
    if (other_view || outside) { outc = vec4(c, 1.0); return; }
    // the focus: the nearest of 5 x 3 points in the lower middle of the road view
    float focus = 1.0e5;
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 5; x++) {
            vec2 p = fr.vp.xy + fr.vp.zw * vec2(0.42 + 0.04 * float(x), 0.66 + 0.08 * float(y));
            focus = min(focus, dist_at(clamp(ivec2(p * size), ivec2(0), last)));
        }
    focus = clamp(focus, fr.enh[4].y, fr.enh[4].z) * fr.enh[4].w;
    float coc_of_c = fr.enh[4].x * clamp(1.0 - focus / dist_at(at), 0.0, 1.0);
    if (coc_of_c < 0.5) { outc = vec4(c, 1.0); return; } // in focus (the car), or nearer
    vec3 sum = c;
    float weight = 1.0;
    const float golden = 2.39996323; // the golden angle: taps spread evenly over the disc
    for (int k = 0; k < TAPS; k++) {
        float r = coc_of_c * sqrt((float(k) + 0.5) / float(TAPS)), a = golden * float(k);
        vec2 o = r * vec2(cos(a), sin(a));
        ivec2 q = clamp(at + ivec2(round(o)), ivec2(0), last);
        float coc_s = fr.enh[4].x * clamp(1.0 - focus / dist_at(q), 0.0, 1.0);
        float w = clamp(coc_s - r + 1.0, 0.0, 1.0); // the sample's own circle reaches this pixel
        sum += texture(scene, uv + o / size).rgb * w;
        weight += w;
    }
    outc = vec4(sum / weight, 1.0);
}
