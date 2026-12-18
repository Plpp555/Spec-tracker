#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
layout(location = 0) in vec3 vWorld;
layout(location = 1) in vec3 vLocal;
layout(location = 2) in vec4 vTint;
layout(location = 0) out vec4 outColor;
void main() {
  vec3 V = normalize(F.camPos.xyz - vWorld);
  vec3 radial = normalize(vec3(vLocal.xy, 0.0) + 1e-5);
  // surface normal of the unit cone (apex at origin, base at z = 1)
  vec3 n = normalize(vec3(radial.xy, -0.2));
  // transform normal approximately using the view vector only: edge falloff
  float rr = length(vLocal.xy) / max(vLocal.z, 1e-3);
  float along = clamp(1.0 - vLocal.z, 0.0, 1.0);
  float dust = 0.65 + 0.7 * vnoise3(vWorld * 0.35 + vec3(0.0, F.camPos.w * 0.25, 0.0));
  float core = pow(max(1.0 - rr, 0.0), 0.7);
  float a = (0.15 + core) * (0.25 + along * along) * dust;
  float dist = length(vWorld - F.camPos.xyz);
  a *= smoothstep(0.0, 4.0, dist);
  outColor = vec4(vTint.rgb * vTint.a * a, 0.0);
}
