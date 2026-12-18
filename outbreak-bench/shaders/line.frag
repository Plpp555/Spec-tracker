#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vColor;
layout(location = 2) in float vFade;
layout(push_constant) uniform PC { vec4 params; } pc;
layout(location = 0) out vec4 outColor;
void main() {
  float e = 1.0 - abs(vUV.y);
  float a = e * e * vFade;
  if (pc.params.y > 0.5) a *= smoothstep(0.0, 0.2, vUV.x) * smoothstep(1.0, 0.7, vUV.x);
  a *= vColor.a;
  outColor = vec4(vColor.rgb * pc.params.x * a, a);
}
