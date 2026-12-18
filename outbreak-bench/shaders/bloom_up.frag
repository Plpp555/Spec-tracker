#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "post_common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;
// p0 = (texel.xy of source, radius, weight)
void main() {
  vec2 t = pc.p0.xy * pc.p0.z;
  vec2 uv = vUV;
  vec3 a = texture(uTex0, uv + t * vec2(-1, 1)).rgb, b = texture(uTex0, uv + t * vec2(0, 1)).rgb, c = texture(uTex0, uv + t * vec2(1, 1)).rgb;
  vec3 d = texture(uTex0, uv + t * vec2(-1, 0)).rgb, e = texture(uTex0, uv).rgb, f = texture(uTex0, uv + t * vec2(1, 0)).rgb;
  vec3 g = texture(uTex0, uv + t * vec2(-1, -1)).rgb, h = texture(uTex0, uv + t * vec2(0, -1)).rgb, i = texture(uTex0, uv + t * vec2(1, -1)).rgb;
  vec3 r = (e * 4.0 + (b + d + f + h) * 2.0 + (a + c + g + i)) * (1.0 / 16.0);
  outColor = vec4(r * pc.p0.w, 1.0);
}
