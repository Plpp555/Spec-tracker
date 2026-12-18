#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"

layout(location = 0) in vec4 iA;
layout(location = 1) in vec3 iB;
layout(location = 2) in vec4 iCol;
layout(push_constant) uniform PC { vec4 params; } pc;  // x = intensity, y = fade ends (1/0)

layout(location = 0) out vec2 vUV;
layout(location = 1) out vec4 vColor;
layout(location = 2) out float vFade;

const vec2 Q[6] = vec2[](vec2(0, -1), vec2(1, -1), vec2(1, 1), vec2(0, -1), vec2(1, 1), vec2(0, 1));

void main() {
  vec2 q = Q[gl_VertexIndex];
  vec3 a = iA.xyz, b = iB;
  vec3 mid = (a + b) * 0.5;
  vec3 toCam = F.camPos.xyz - mid;
  float dist = length(toCam);
  vec3 side = cross(b - a, toCam);
  float sl = length(side);
  side = sl > 1e-6 ? side / sl : vec3(0.0, 1.0, 0.0);
  float pxWorld = dist * 2.0 / (abs(F.proj[1][1]) * F.screen.y);
  float w = max(iA.w, pxWorld * 1.6);
  vec3 p = mix(a, b, q.x) + side * q.y * w * 0.5;
  gl_Position = F.viewProj * vec4(p, 1.0);
  vUV = q;
  vColor = iCol;
  vFade = iA.w / w;
}
