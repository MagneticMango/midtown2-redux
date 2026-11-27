#version 450
// Motion vectors, first part (research 84): how far each pixel's surface moved on the
// picture since the last frame because the camera moved. Its place in the world comes
// from the scene's depth (as in ao.frag), its place in the last frame from the last
// frame's camera. Output rg: this frame's place minus the last frame's, in fractions of
// the picture; 100 = not known (a cut, another view's part of the picture). The objects
// that moved themselves are drawn over this afterwards (motion.vert, motion.frag).
// Compiled twice: with MSAA defined the depth is a multisampled image (its first sample is read).
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;
    mat4 light;
    vec4 sun;
    vec4 cam;          // where the camera is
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
    mat4 prevviewproj; // the last frame's camera of this view
    vec4 motion;       // x = 1: the last frame's camera is known (no cut); zw = this frame's shift (temporal smoothing), clip space
} fr;
#ifdef MSAA
layout(set = 0, binding = 3) uniform sampler2DMS depthmap;
#else
layout(set = 0, binding = 3) uniform sampler2D depthmap;
#endif
layout(location = 0) out vec2 outc;

void main()
{
#ifdef MSAA
    vec2 size = vec2(textureSize(depthmap));
#else
    vec2 size = vec2(textureSize(depthmap, 0));
#endif
    vec2 uv = gl_FragCoord.xy / size;
    bool other_view = fr.rect.z > 0.0 && uv.x >= fr.rect.x && uv.y >= fr.rect.y && uv.x < fr.rect.x + fr.rect.z && uv.y < fr.rect.y + fr.rect.w;
    if (fr.motion.x < 0.5 || other_view) { outc = vec2(100.0); return; }
    float d = texelFetch(depthmap, ivec2(gl_FragCoord.xy), 0).r;
    vec2 ndc = (uv - fr.vp.xy) / fr.vp.zw * 2.0 - 1.0 - vec2(fr.motion.z, -fr.motion.w); // y down, as in ao.frag; without this frame's shift
    vec3 v;                                             // the surface, seen from the camera: x right, y up, z into the picture
    vec4 at;
    if (d >= 0.99999) {
        // the sky: a direction only, far away; its motion is the camera's turn
        v = vec3(ndc.x / fr.proj.x, -ndc.y / fr.proj.y, 1.0) * 1.0e5;
    } else {
        float z = fr.proj.w / (d - fr.proj.z);
        v = vec3(ndc.x * z / fr.proj.x, -ndc.y * z / fr.proj.y, z);
    }
    at = fr.prevviewproj * vec4(fr.cam.xyz + vec3(dot(fr.viewrot[0].xyz, v), dot(fr.viewrot[1].xyz, v), dot(fr.viewrot[2].xyz, v)), 1.0);
    if (at.w <= 1.0e-4) { outc = vec2(100.0); return; } // behind the last frame's camera
    vec2 was = vec2(0.5 + 0.5 * at.x / at.w, 0.5 - 0.5 * at.y / at.w) * fr.vp.zw + fr.vp.xy;
    outc = (ndc * vec2(0.5, 0.5) + 0.5) * fr.vp.zw + fr.vp.xy - was; // (where it would be unshifted, minus where it was)
}
