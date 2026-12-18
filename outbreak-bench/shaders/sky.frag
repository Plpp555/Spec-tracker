#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;
void main() {
  vec2 ndc = vUV * 2.0 - 1.0;
  vec4 w = F.invViewProj * vec4(ndc, 1.0, 1.0);
  vec3 p = w.xyz / w.w;
  vec3 d = normalize(p - F.camPos.xyz);
  outColor = vec4(skyColor(d), 1.0);
}
