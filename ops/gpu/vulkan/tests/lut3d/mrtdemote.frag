#version 450
#extension GL_EXT_demote_to_helper_invocation : require
layout(location = 0) out vec4 o0;
layout(location = 1) out vec4 o1;
layout(location = 2) out vec4 o2;
layout(location = 3) out vec4 o3;
layout(location = 4) out vec4 o4;
layout(set = 0, binding = 0) uniform U { vec4 c[8]; } u;
void main() {
   vec3 n = normalize(vec3(gl_FragCoord.x / 600.0, gl_FragCoord.y / 270.0, 0.5));
   o1.xyz = n * 0.5 + 0.5;
   /* dithered discard like UE4 LOD fade: demote pixels on odd columns that are multiples of 7 */
   if (fract(cos(dot(floor(gl_FragCoord.xy), vec2(12.9898, 78.233))) * 1000.0) < u.c[1].x)
      demote;
   o1.w = 0.333;
   o0 = vec4(clamp(u.c[0].xyz, 0.0, 1.0), 0.0);
   o2.xy = clamp(u.c[2].xy, 0.0, 1.0);
   o2.z = 0.25;
   o2.w = 0.631;
   o3.xyz = clamp(u.c[3].xyz, 0.0, 1.0);
   o3.w = 1.0;
   o4 = vec4(0.0);
}
