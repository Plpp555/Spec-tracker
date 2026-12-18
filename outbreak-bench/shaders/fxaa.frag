#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "post_common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;
// p0 = (1/w, 1/h, strength, 0)
void main() {
  vec2 rcp = pc.p0.xy;
  vec2 uv = vUV;
  vec3 rgbNW = texture(uTex0, uv + vec2(-1.0, -1.0) * rcp).rgb;
  vec3 rgbNE = texture(uTex0, uv + vec2(1.0, -1.0) * rcp).rgb;
  vec3 rgbSW = texture(uTex0, uv + vec2(-1.0, 1.0) * rcp).rgb;
  vec3 rgbSE = texture(uTex0, uv + vec2(1.0, 1.0) * rcp).rgb;
  vec3 rgbM = texture(uTex0, uv).rgb;
  vec3 lw = vec3(0.299, 0.587, 0.114);
  float lNW = dot(rgbNW, lw), lNE = dot(rgbNE, lw), lSW = dot(rgbSW, lw), lSE = dot(rgbSE, lw), lM = dot(rgbM, lw);
  float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
  float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
  if (lMax - lMin < max(0.03, lMax * 0.1)) {
    outColor = vec4(rgbM, 1.0);
    return;
  }
  vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));
  float dirReduce = max((lNW + lNE + lSW + lSE) * 0.25 * 0.25, 1.0 / 128.0);
  float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
  dir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * rcp;
  vec3 rgbA = 0.5 * (texture(uTex0, uv + dir * (1.0 / 3.0 - 0.5)).rgb + texture(uTex0, uv + dir * (2.0 / 3.0 - 0.5)).rgb);
  vec3 rgbB = rgbA * 0.5 + 0.25 * (texture(uTex0, uv + dir * -0.5).rgb + texture(uTex0, uv + dir * 0.5).rgb);
  float lB = dot(rgbB, lw);
  vec3 r = (lB < lMin || lB > lMax) ? rgbA : rgbB;
  outColor = vec4(r, 1.0);
}
