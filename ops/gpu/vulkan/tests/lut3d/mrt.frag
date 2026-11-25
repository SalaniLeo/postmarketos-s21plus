#version 450
layout(location = 0) out vec4 o0;
layout(location = 1) out vec4 o1;
layout(location = 2) out vec4 o2;
layout(location = 3) out vec4 o3;
layout(location = 4) out vec4 o4;
layout(location = 5) out vec4 o5;
void main() {
   o0 = vec4(0.10, 0.20, 0.30, 0.40);
   o1 = vec4(0.50, 0.60, 0.70, 0.80);
   o2 = vec4(0.90, 0.15, 0.25, 0.35);
   o3 = vec4(0.45, 0.55, 0.65, 0.75);
   o4 = vec4(0.85, 0.95, 0.05, 0.12);
   o5 = vec4(0.22, 0.33, 0.44, 0.66);
}
