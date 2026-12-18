#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aNrm;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec4 aCol;
layout(location = 4) in uvec4 aMat;

layout(location = 0) out vec3 vPos;
layout(location = 1) out vec3 vNrm;
layout(location = 2) out vec2 vUV;
layout(location = 3) out vec4 vCol;
layout(location = 4) flat out uvec4 vMat;
layout(location = 5) out float vDepth;

void main() {
  vec4 clip = F.viewProj * vec4(aPos, 1.0);
  gl_Position = clip;
  vPos = aPos;
  vNrm = aNrm.xyz;
  vUV = aUV;
  vCol = aCol;
  vMat = aMat;
  vDepth = clip.w;
}
