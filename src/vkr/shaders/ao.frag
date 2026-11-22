#version 450
// Ambient occlusion from the scene's depth: how much of the half-space above each pixel's
// surface is taken up by things close by (corners, the gap under a car, the foot of a
// wall). Output: r = how open the pixel is (1 = fully), g = its distance from the camera,
// which the final pass uses to smooth without smearing across edges.
// Compiled twice: with MSAA defined the depth is a multisampled image (its first sample is read).
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;     // start, end
    mat4 light;
    vec4 sun;
    vec4 cam;
    vec4 proj;         // of the road view's projection: x scale, y scale, the two depth terms
    vec4 ao;           // radius in the scene's units, strength (0 = off), how far it reaches, 1 = the frame has fog
    vec4 rect;         // a part of the picture that belongs to another view (the map): x, y, w, h in 0..1; w = 0: none
    vec4 misc;
    vec4 viewrot[3];
    vec4 vp;           // where on the picture the road view is: x, y, width, height as fractions
} fr;

// The road view need not fill the picture (the large map takes half of it): from a place on
// the picture to a place in the view (0..1) and back.
vec2 inview(vec2 uv) { return (uv - fr.vp.xy) / fr.vp.zw; }
vec2 onpicture(vec2 v) { return v * fr.vp.zw + fr.vp.xy; }

#ifdef MSAA
layout(set = 0, binding = 3) uniform sampler2DMS depthmap;
#else
layout(set = 0, binding = 3) uniform sampler2D depthmap;
#endif
layout(location = 0) out vec2 outc;

const float FAR = 1.0e6;
ivec2 size;

float viewz(ivec2 at)
{
    float d = texelFetch(depthmap, clamp(at, ivec2(0), size - 1), 0).r;
    return d >= 0.99999 ? FAR : fr.proj.w / (d - fr.proj.z);
}

// Where a pixel's surface is, seen from the camera: x right, y up, z into the picture.
vec3 where(ivec2 at)
{
    float z = viewz(at);
    vec2 ndc = inview((vec2(at) + 0.5) / vec2(size)) * 2.0 - 1.0;
    return vec3(ndc.x * z / fr.proj.x, -ndc.y * z / fr.proj.y, z);
}

void main()
{
    const int N = 12;
    // one of 16 turns per pixel, in a 4x4 pattern that the final pass's 4x4 smoothing takes out again
    const float turn[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
#ifdef MSAA
    size = textureSize(depthmap);
#else
    size = textureSize(depthmap, 0);
#endif
    ivec2 c = ivec2(gl_FragCoord.xy);
    vec3 p = where(c);
    vec2 uv = gl_FragCoord.xy / vec2(size);
    bool other_view = fr.rect.z > 0.0 && uv.x >= fr.rect.x && uv.y >= fr.rect.y && uv.x < fr.rect.x + fr.rect.z && uv.y < fr.rect.y + fr.rect.w;
    if (fr.ao.y <= 0.0 || p.z >= fr.ao.z || other_view) { outc = vec2(1.0, p.z); return; }
    // the surface's direction from its neighbours, taking on each axis the neighbour nearer in depth (not across an edge)
    vec3 l = where(c - ivec2(1, 0)), r = where(c + ivec2(1, 0)), u = where(c - ivec2(0, 1)), d = where(c + ivec2(0, 1));
    vec3 dx = abs(l.z - p.z) < abs(r.z - p.z) ? p - l : r - p;
    vec3 dy = abs(u.z - p.z) < abs(d.z - p.z) ? p - u : d - p;
    vec3 n = normalize(cross(dx, dy));
    if (dot(n, p) > 0.0) n = -n;
    vec3 t = normalize(abs(n.y) < 0.9 ? cross(n, vec3(0.0, 1.0, 0.0)) : cross(n, vec3(1.0, 0.0, 0.0)));
    vec3 b = cross(n, t);
    float radius = fr.ao.x, angle = turn[(c.x & 3) + 4 * (c.y & 3)] / 16.0 * 6.2831853, closed = 0.0;
    for (int i = 0; i < N; i++) {
        float k = (float(i) + 0.5) / float(N);
        float a = angle + float(i) * 2.3999632, flat_part = sqrt(k) * 0.95;
        vec3 dir = (t * cos(a) + b * sin(a)) * flat_part + n * sqrt(1.0 - flat_part * flat_part);
        vec3 s = p + dir * radius * mix(0.2, 1.0, k * k);
        if (s.z < 0.05) continue;
        vec2 ndc = vec2(s.x * fr.proj.x, -s.y * fr.proj.y) / s.z;
        if (abs(ndc.x) >= 1.0 || abs(ndc.y) >= 1.0) continue;
        float z = viewz(ivec2(onpicture(ndc * 0.5 + 0.5) * vec2(size)));
        // something lies in front of the sample point, and near enough to be what shuts it in
        if (z < s.z - 0.02 - 0.002 * p.z) closed += smoothstep(0.0, 1.0, radius / max(abs(p.z - z), 1.0e-4));
    }
    // A wall meeting the ground closes a quarter of the half-space at most: doubled, so that such a corner shows.
    float open = clamp(1.0 - 2.0 * closed / float(N), 0.0, 1.0);
    open = mix(open, 1.0, smoothstep(0.6, 1.0, p.z / fr.ao.z));                       // fade out with distance
    if (fr.ao.w > 0.0) open = mix(open, 1.0, clamp((p.z - fr.fogrange.x) / (fr.fogrange.y - fr.fogrange.x), 0.0, 1.0)); // and into the fog
    outc = vec2(open, p.z);
}
