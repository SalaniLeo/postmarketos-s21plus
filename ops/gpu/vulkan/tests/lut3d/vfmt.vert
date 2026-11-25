#version 450
layout(location = 0) in vec4 a;
layout(location = 0) flat out vec4 v;
void main() {
   /* 4 vertices as points at fixed pixels: x = vertex index */
   gl_Position = vec4(-1.0 + (float(gl_VertexIndex) + 0.5) * (2.0 / 8.0), 0.0, 0.0, 1.0);
   gl_PointSize = 1.0;
   v = a;
}
