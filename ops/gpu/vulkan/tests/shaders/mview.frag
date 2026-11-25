#version 450
#extension GL_EXT_multiview : require
layout(location = 0) out vec4 o;
void main() { o = vec4(float(gl_ViewIndex + 1) * 0.25, 0.5, 0.0, 1.0); }
