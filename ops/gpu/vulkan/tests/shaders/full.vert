#version 450
layout(push_constant) uniform PC { vec4 color; float depth; } pc;
layout(location = 0) out vec4 v_col;
void main() {
   vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
   gl_Position = vec4(p * 2.0 - 1.0, pc.depth, 1.0);
   v_col = pc.color;
}
