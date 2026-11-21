#version 450
// From the linear picture with headroom to what the screen shows: exposure, a shoulder
// that bends everything above the knee into the range below white instead of cutting it
// off, then display values. Below the knee the picture is left exactly as it is.
layout(set = 0, binding = 0) uniform Frame {
    mat4 viewproj;
    vec4 fogcolor;
    vec4 fogrange;     // w = exposure
    mat4 light;
    vec4 sun;
    vec4 cam;
} fr;
layout(set = 1, binding = 0) uniform sampler2D scene;
layout(location = 0) out vec4 outc;

void main()
{
    const float knee = 0.85;
    vec3 c = texelFetch(scene, ivec2(gl_FragCoord.xy), 0).rgb * fr.fogrange.w;
    vec3 over = max(c - knee, vec3(0.0)) / (1.0 - knee);
    c = mix(c, knee + (1.0 - knee) * (1.0 - exp(-over)), step(vec3(knee), c));
    outc = vec4(pow(max(c, vec3(0.0)), vec3(1.0 / 2.2)), 1.0);
}
