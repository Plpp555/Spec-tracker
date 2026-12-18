#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aNrm;
layout(location = 2) in vec4 aCol;
layout(location = 3) in uvec4 aBones;
layout(location = 4) in vec4 aWeights;
layout(location = 5) in uvec4 aInfo;
layout(location = 6) in vec4 iR0;
layout(location = 7) in vec4 iR1;
layout(location = 8) in vec4 iR2;
layout(location = 9) in uvec4 iData;

layout(location = 0) out vec3 vWorld;
layout(location = 1) out vec3 vNrm;
layout(location = 2) out vec3 vBind;
layout(location = 3) out vec4 vCol;
layout(location = 4) flat out uvec4 vInfo;
layout(location = 5) flat out uvec4 vInst;
layout(location = 6) out float vDepth;

void main() {
  vec3 sp = vec3(0.0), sn = vec3(0.0);
  vec4 hp = vec4(aPos, 1.0);
  for (int k = 0; k < 4; k++) {
    float w = aWeights[k];
    if (w <= 0.0) continue;
    uint bi = (iData.z + aBones[k]) * 3u;
    vec4 b0 = gBones[bi], b1 = gBones[bi + 1u], b2 = gBones[bi + 2u];
    sp += w * vec3(dot(b0, hp), dot(b1, hp), dot(b2, hp));
    sn += w * vec3(dot(b0.xyz, aNrm.xyz), dot(b1.xyz, aNrm.xyz), dot(b2.xyz, aNrm.xyz));
  }
  vec4 sh = vec4(sp, 1.0);
  vec3 wp = vec3(dot(iR0, sh), dot(iR1, sh), dot(iR2, sh));
  vec3 wn = vec3(dot(iR0.xyz, sn), dot(iR1.xyz, sn), dot(iR2.xyz, sn));
  vec4 clip = F.viewProj * vec4(wp, 1.0);
  gl_Position = clip;
  vWorld = wp;
  vNrm = wn;
  vBind = aPos;
  vCol = aCol;
  vInfo = aInfo;
  vInst = iData;
  vDepth = clip.w;
}
