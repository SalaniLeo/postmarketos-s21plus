#version 450
layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;
layout(location = 0) in int v_layer[];
layout(location = 0) flat out int g_layer;
void main() {
   for (int i = 0; i < 3; i++) {
      gl_Position = gl_in[i].gl_Position;
      gl_Layer = v_layer[0];
      g_layer = v_layer[0];
      EmitVertex();
   }
   EndPrimitive();
}
