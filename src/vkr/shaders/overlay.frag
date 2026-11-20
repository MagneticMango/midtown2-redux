#version 450
layout(set = 1, binding = 0) uniform sampler2D tex;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outc;

void main()
{
    outc = texture(tex, uv);
    if (outc.a < 0.5) discard;
}
