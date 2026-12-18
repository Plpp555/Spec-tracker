#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
layout(location = 0) in vec3 vWorld;
layout(location = 1) in vec3 vLocal;
layout(location = 2) in vec4 vTint;
layout(location = 3) flat in vec3 vAx0;
layout(location = 4) flat in vec3 vAx1;
layout(location = 5) flat in vec3 vAx2;
layout(location = 0) out vec4 outColor;
void main() {
  vec3 V = normalize(F.camPos.xyz - vWorld);
  float rl = length(vLocal.xy);
  vec2 rad = rl > 1e-4 ? vLocal.xy / rl : vec2(1.0, 0.0);
  // lateral surface normal of the unit cone (45 degrees in local space) carried into world space
  vec3 nl = vec3(rad * 0.70710678, -0.70710678);
  vec3 nW = normalize(vAx0 * nl.x + vAx1 * nl.y + vAx2 * nl.z);
  // a thin shell seen at grazing angles is the silhouette of the volume: thin there, thick where it faces the viewer
  float facing = abs(dot(nW, V));
  float along = clamp(1.0 - vLocal.z, 0.0, 1.0);
  float dust = 0.7 + 0.6 * vnoise3(vWorld * 0.35 + vec3(0.0, F.camPos.w * 0.25, 0.0));
  float a = (0.04 + pow(facing, 1.6)) * (0.3 + 0.7 * along * along) * dust * 0.5;
  float dist = length(vWorld - F.camPos.xyz);
  a *= smoothstep(0.0, 5.0, dist);
  outColor = vec4(vTint.rgb * vTint.a * a, 0.0);
}
