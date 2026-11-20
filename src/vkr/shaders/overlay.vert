#version 450
// A horizontal band of the 2D layer (HUD, menus), drawn over the finished picture.
layout(push_constant) uniform Band { vec4 rows; } p; // first and last row as 0..1 from the top
layout(location = 0) out vec2 uv;

void main()
{
    vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    uv = vec2(corner.x, mix(p.rows.x, p.rows.y, corner.y));
    gl_Position = vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0); // the viewport is flipped: +1 is the top
}
