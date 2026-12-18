#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"

layout(push_constant) uniform PC { vec4 params; } pc;  // x = alpha, y = half box size, z = streak length, w = fall speed

layout(location = 0) out vec2 vUV;
layout(location = 1) out vec4 vColor;
layout(location = 2) out float vFade;

const vec2 Q[6] = vec2[](vec2(0, -1), vec2(1, -1), vec2(1, 1), vec2(0, -1), vec2(1, 1), vec2(0, 1));

void main() {
  float id = float(gl_InstanceIndex);
  float S = pc.params.y;
  vec3 r = vec3(hash11(id * 1.37 + 0.1), hash11(id * 2.11 + 7.0), hash11(id * 3.73 + 13.0));
  vec3 seed = (r - 0.5) * 2.0 * S;
  float speed = pc.params.w * (0.85 + 0.3 * hash11(id * 5.1));
  seed.y -= F.camPos.w * speed;
  vec3 rel = seed - F.camPos.xyz;
  rel = mod(rel + S, 2.0 * S) - S;
  vec3 base = F.camPos.xyz + rel;
  vec3 dir = normalize(vec3(0.12, -1.0, 0.04));
  float len = pc.params.z * (0.7 + 0.6 * hash11(id * 7.7));
  vec3 a = base, b = base + dir * len;
  vec2 q = Q[gl_VertexIndex];
  vec3 mid = (a + b) * 0.5;
  vec3 toCam = F.camPos.xyz - mid;
  float dist = length(toCam);
  vec3 side = cross(b - a, toCam);
  float sl = length(side);
  side = sl > 1e-6 ? side / sl : vec3(1.0, 0.0, 0.0);
  float pxWorld = dist * 2.0 / (abs(F.proj[1][1]) * F.screen.y);
  float w = max(0.012, pxWorld * 1.2);
  vec3 p = mix(a, b, q.x) + side * q.y * w * 0.5;
  gl_Position = F.viewProj * vec4(p, 1.0);
  vUV = q;
  float fade = 1.0 - smoothstep(0.6, 1.0, length(rel) / (S * 1.2));
  vColor = vec4(F.ambientSky.rgb * 1.5 + F.sunColor.rgb * 0.12 + vec3(0.1), pc.params.x * fade * (0.5 + 0.5 * hash11(id * 9.1)));
  vFade = 1.0;
}
