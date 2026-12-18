#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
layout(location = 0) in vec3 aPos;
layout(location = 6) in vec4 iR0;
layout(location = 7) in vec4 iR1;
layout(location = 8) in vec4 iR2;
layout(location = 9) in uvec4 iData;
layout(location = 0) out vec3 vWorld;
layout(location = 1) out vec3 vLocal;
layout(location = 2) out vec4 vTint;
layout(location = 3) flat out vec3 vAx0;
layout(location = 4) flat out vec3 vAx1;
layout(location = 5) flat out vec3 vAx2;
void main() {
  // inverse-transpose axes (columns of the instance matrix divided by their squared length)
  vec3 c0 = vec3(iR0.x, iR1.x, iR2.x), c1 = vec3(iR0.y, iR1.y, iR2.y), c2 = vec3(iR0.z, iR1.z, iR2.z);
  vAx0 = c0 / max(dot(c0, c0), 1e-8);
  vAx1 = c1 / max(dot(c1, c1), 1e-8);
  vAx2 = c2 / max(dot(c2, c2), 1e-8);
  vec4 hp = vec4(aPos, 1.0);
  vec3 wp = vec3(dot(iR0, hp), dot(iR1, hp), dot(iR2, hp));
  gl_Position = F.viewProj * vec4(wp, 1.0);
  vWorld = wp;
  vLocal = aPos;
  vTint = vec4(float(iData.x & 255u), float((iData.x >> 8u) & 255u), float((iData.x >> 16u) & 255u), 255.0) / 255.0;
  vTint.a = uintBitsToFloat(iData.w);
}
