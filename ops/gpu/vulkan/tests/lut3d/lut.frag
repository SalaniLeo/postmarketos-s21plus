#version 450
layout(location = 0) flat in int g_layer;
layout(location = 0) out vec4 o;
void main() {
   o = vec4(floor(gl_FragCoord.x) / 31.0, floor(gl_FragCoord.y) / 31.0, float(g_layer) / 31.0, 1.0);
}
