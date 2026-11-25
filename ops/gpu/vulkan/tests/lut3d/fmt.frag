#version 450
layout(location = 0) out vec4 o;
void main() {
   /* x: 0..31 -> value ramp, y selects channel pattern */
   float v = floor(gl_FragCoord.x) / 8.0;   /* 0 .. 3.875 (HDR) */
   int row = int(gl_FragCoord.y);
   o = vec4(v, v * 0.5 + float(row & 3) * 0.25, v * 0.25 + float(row >> 2) * 0.125, 1.0);
}
