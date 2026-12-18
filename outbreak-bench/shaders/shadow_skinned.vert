#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
layout(location = 0) in vec3 aPos;
layout(location = 3) in uvec4 aBones;
layout(location = 4) in vec4 aWeights;
layout(location = 6) in vec4 iR0;
layout(location = 7) in vec4 iR1;
layout(location = 8) in vec4 iR2;
layout(location = 9) in uvec4 iData;
layout(push_constant) uniform PC { mat4 vp; } pc;

vec3 skinPos(vec3 p, uint boff) {
  vec3 r = vec3(0.0);
  for (int k = 0; k < 4; k++) {
    float w = aWeights[k];
    if (w <= 0.0) continue;
    uint bi = (boff + aBones[k]) * 3u;
    vec4 b0 = gBones[bi], b1 = gBones[bi + 1u], b2 = gBones[bi + 2u];
    vec4 hp = vec4(p, 1.0);
    r += w * vec3(dot(b0, hp), dot(b1, hp), dot(b2, hp));
  }
  return r;
}

void main() {
  vec3 sp = skinPos(aPos, iData.z);
  vec4 hp = vec4(sp, 1.0);
  vec3 wp = vec3(dot(iR0, hp), dot(iR1, hp), dot(iR2, hp));
  gl_Position = pc.vp * vec4(wp, 1.0);
}
