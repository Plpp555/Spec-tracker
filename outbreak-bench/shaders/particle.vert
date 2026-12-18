#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"

layout(location = 0) in vec4 iPosSize;
layout(location = 1) in vec4 iColor;
layout(location = 2) in vec2 iRotStretch;
layout(location = 3) in uint iFrameFlags;

layout(location = 0) out vec2 vUV;
layout(location = 1) out vec4 vColor;
layout(location = 2) out vec3 vLight;
layout(location = 3) out vec3 vWorld;
layout(location = 4) out float vDepth;

const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));

void main() {
  vec2 c = CORNERS[gl_VertexIndex];
  float sz = iPosSize.w;
  float cs = cos(iRotStretch.x), sn = sin(iRotStretch.x);
  vec2 rc = vec2(c.x * cs - c.y * sn, c.x * sn + c.y * cs);
  uint frame = iFrameFlags & 0xffffu;
  uint flags = iFrameFlags >> 16u;
  vec3 right = vec3(F.view[0][0], F.view[1][0], F.view[2][0]);
  vec3 up = vec3(F.view[0][1], F.view[1][1], F.view[2][1]);
  vec3 wp;
  if ((flags & 1u) != 0u) wp = iPosSize.xyz + vec3(rc.x, 0.0, rc.y) * sz;
  else wp = iPosSize.xyz + (right * rc.x + up * rc.y) * sz;
  vec4 clip = F.viewProj * vec4(wp, 1.0);
  gl_Position = clip;
  vec2 uv = c * 0.5 + 0.5;
  vec2 origin = vec2(float(frame & 3u), float((frame >> 2u) & 3u)) * 0.25;
  vUV = origin + uv * 0.25;
  vColor = iColor;
  vWorld = wp;
  vDepth = clip.w;
#ifdef LIT
  vec4 cc = F.viewProj * vec4(iPosSize.xyz, 1.0);
  vec2 ndc = cc.xy / max(cc.w, 1e-3);
  vec2 fc = (ndc * 0.5 + 0.5) * F.screen.xy;
  fc = clamp(fc, vec2(0.0), F.screen.xy - 1.0);
  vec3 amb = envAmbient(vec3(0.0, 1.0, 0.0)) * 0.9;
  vec3 dyn = dynamicLightsSimple(iPosSize.xyz, cc.w, fc) * 2.0;
  dyn = 2.6 * (1.0 - exp(-dyn / 2.6));  // soft clamp: puffs next to muzzle flashes must not blow out
  vLight = amb + F.sunColor.rgb * 0.18 * max(F.sunDir.y * 0.6 + 0.4, 0.0) + dyn;
#else
  vLight = vec3(1.0);
#endif
}
