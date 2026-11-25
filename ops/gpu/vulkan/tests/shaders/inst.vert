#version 450
layout(location = 0) in vec2 pos;
layout(location = 1) in vec4 off_col; /* per instance: xy offset, z = red, w = instance tag */
layout(location = 0) out vec4 v_col;
void main() {
   gl_Position = vec4(pos + off_col.xy, 0.0, 1.0);
   v_col = vec4(off_col.z, float(gl_InstanceIndex) / 255.0, off_col.w, 1.0);
}
