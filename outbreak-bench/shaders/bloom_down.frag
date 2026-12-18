#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "post_common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;
// p0 = (texel.xy of source, threshold, knee), p1.x = 1 for the first (prefilter) pass
vec3 fetch(vec2 uv) { return min(texture(uTex0, uv).rgb, vec3(24.0)); }
void main() {
  vec2 t = pc.p0.xy;
  vec2 uv = vUV;
  vec3 a = fetch(uv + t * vec2(-2, 2)), b = fetch(uv + t * vec2(0, 2)), c = fetch(uv + t * vec2(2, 2));
  vec3 d = fetch(uv + t * vec2(-2, 0)), e = fetch(uv), f = fetch(uv + t * vec2(2, 0));
  vec3 g = fetch(uv + t * vec2(-2, -2)), h = fetch(uv + t * vec2(0, -2)), i = fetch(uv + t * vec2(2, -2));
  vec3 j = fetch(uv + t * vec2(-1, 1)), k = fetch(uv + t * vec2(1, 1)), l = fetch(uv + t * vec2(-1, -1)), m = fetch(uv + t * vec2(1, -1));
  vec3 r;
  if (pc.p1.x > 0.5) {
    // Karis average on the five 4-tap groups to suppress fireflies
    vec3 g0 = (a + b + d + e) * 0.25, g1 = (b + c + e + f) * 0.25, g2 = (d + e + g + h) * 0.25, g3 = (e + f + h + i) * 0.25, g4 = (j + k + l + m) * 0.25;
    float w0 = 1.0 / (1.0 + lumaOf(g0)), w1 = 1.0 / (1.0 + lumaOf(g1)), w2 = 1.0 / (1.0 + lumaOf(g2)), w3 = 1.0 / (1.0 + lumaOf(g3)), w4 = 1.0 / (1.0 + lumaOf(g4));
    r = (g0 * w0 * 0.125 + g1 * w1 * 0.125 + g2 * w2 * 0.125 + g3 * w3 * 0.125 + g4 * w4 * 0.5) / (w0 * 0.125 + w1 * 0.125 + w2 * 0.125 + w3 * 0.125 + w4 * 0.5);
    float br = max(r.r, max(r.g, r.b));
    float knee = pc.p0.w;
    float soft = clamp(br - pc.p0.z + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee + 1e-4);
    float contrib = max(soft, br - pc.p0.z) / max(br, 1e-4);
    r *= contrib;
  } else {
    r = e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
  }
  outColor = vec4(r, 1.0);
}
