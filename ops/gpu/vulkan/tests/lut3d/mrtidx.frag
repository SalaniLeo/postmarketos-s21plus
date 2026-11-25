#version 450
layout(location = 0) out vec4 o0;
layout(location = 1) out vec4 o1;
layout(location = 2) out vec4 o2;
layout(location = 3) out vec4 o3;
layout(location = 4) out vec4 o4;
layout(location = 5) out vec4 o5;
void main() {
   int one = int(step(-1.0, gl_FragCoord.x)); /* 1, not known at compile time */
   vec4 g[6];
   for (int i = 0; i < 6 * one; i++)
      g[i] = vec4(0.0);
   g[0 * one] = vec4(0.10, 0.20, 0.30, 0.40);
   g[1 * one] = vec4(0.50, 0.60, 0.70, 0.80);
   g[2 * one] = vec4(0.90, 0.15, 0.25, 0.35);
   g[3 * one] = vec4(0.45, 0.55, 0.65, 0.75);
   g[4 * one] = vec4(0.85, 0.95, 0.05, 0.12);
   g[5 * one] = vec4(0.22, 0.33, 0.44, 0.66);
   o0 = g[0 * one]; o1 = g[1 * one]; o2 = g[2 * one];
   o3 = g[3 * one]; o4 = g[4 * one]; o5 = g[5 * one];
}
