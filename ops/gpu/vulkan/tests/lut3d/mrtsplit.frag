#version 450
layout(location = 0) out vec4 o0;
layout(location = 1) out vec4 o1;
layout(location = 2) out vec4 o2;
layout(location = 3) out vec4 o3;
layout(location = 4) out vec4 o4;
layout(location = 5) out vec4 o5;
void main() {
   /* non-constant but known: every pixel of the test reads back gl_FragCoord-independent values */
   float k = step(-1.0, gl_FragCoord.x); /* 1.0 */
   o0.xyz = vec3(0.10, 0.20, 0.30) * k;
   o1.xyz = vec3(0.50, 0.60, 0.70) * k;
   o2.xyz = vec3(0.90, 0.15, 0.25) * k;
   o3.xyz = vec3(0.45, 0.55, 0.65) * k;
   o4.xyz = vec3(0.85, 0.95, 0.05) * k;
   o5.xyz = vec3(0.22, 0.33, 0.44) * k;
   o0.w = 0.40 * k;
   o1.w = 0.80 * k;
   o2.w = 0.35 * k;
   o3.w = 0.75 * k;
   o4.w = 0.12 * k;
   o5.w = 0.66 * k;
}
