#version 450
/* Position and colour from gl_VertexIndex: vertices 3..5 cover the right half, 0..2 the left half. */
layout(location = 0) out vec4 v_col;
void main() {
   int i = gl_VertexIndex;
   int t = i % 3;
   float x0 = (i >= 3) ? 0.0 : -1.0;
   vec2 p = t == 0 ? vec2(x0, -1.0) : t == 1 ? vec2(x0 + 1.0, -1.0) : vec2(x0 + 0.5, 1.0);
   gl_Position = vec4(p, 0.0, 1.0);
   v_col = vec4(float(i) / 255.0, 1.0, 0.0, 1.0);
}
