#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"

layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vColor;
layout(location = 2) in vec3 vLight;
layout(location = 3) in vec3 vWorld;
layout(location = 4) in float vDepth;
layout(location = 0) out vec4 outColor;

void main() {
  vec4 t = texture(uParticles, vUV);
  float a = t.a * vColor.a;
  // fade when very close to the camera (no soft particles available inside the opaque pass)
#ifdef ADDITIVE
  a *= smoothstep(0.8, 3.2, vDepth);  // muzzle flashes right next to the lens must not white out the frame
#else
  a *= smoothstep(0.3, 1.5, vDepth);
#endif
#ifdef ADDITIVE
  vec3 col = vColor.rgb * t.rgb * a * 4.0;
  float dist = length(vWorld - F.camPos.xyz);
  col *= exp(-dist * F.fogColor.w * 0.5);
  outColor = vec4(col, 0.0);
#else
  vec3 col = vColor.rgb * t.rgb * vLight;
  col = applyFog(col, vWorld);
  outColor = vec4(col * a, a);
#endif
}
