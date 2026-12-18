#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "post_common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;
// uTex0 = scene HDR, uTex1 = DOF (half res), uTex2 = bloom (half res), uTex3 = depth
// p0 = (bloom, vignette, grain, chroma)  p1 = (contrast, saturation, fade, flash)
// p2 = (focus, coef, maxR, motionBlur)   p3 = (teal/orange grade strength, anamorphic streak, 0, 0)

vec3 acesFilm(vec3 x) {
  const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
  return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
  vec2 uv = vUV;
  float depth = texture(uTex3, uv).r;
  float viewZ = linearDepth(depth);
  vec3 sharp;
  float mb = pc.p2.w;
  if (mb > 0.001) {
    vec4 ndc = vec4(uv * 2.0 - 1.0, depth, 1.0);
    vec4 wp = F.invViewProj * ndc;
    wp /= wp.w;
    vec4 pp = F.prevViewProj * wp;
    vec2 prevUV = pp.xy / pp.w * 0.5 + 0.5;
    vec2 vel = (uv - prevUV) * mb;
    float vl = length(vel);
    float maxV = 0.03;
    if (vl > maxV) vel *= maxV / vl;
    sharp = vec3(0.0);
    const int N = 8;
    float j = hash12(gl_FragCoord.xy + F.misc.x) - 0.5;
    for (int i = 0; i < N; i++) {
      float t = (float(i) + j) / float(N - 1) - 0.5;
      sharp += texture(uTex0, uv + vel * t).rgb;
    }
    sharp /= float(N);
  } else {
    sharp = texture(uTex0, uv).rgb;
  }
  float ca = pc.p0.w;
  if (ca > 0.0001) {
    vec2 off = (uv - 0.5) * ca;
    sharp.r = texture(uTex0, uv + off).r;
    sharp.b = texture(uTex0, uv - off).b;
  }
  float coc = cocPx(viewZ, pc.p2.x, pc.p2.y, pc.p2.z);
  vec3 blurred = texture(uTex1, uv).rgb;
  vec3 col = mix(sharp, blurred, smoothstep(0.4, 2.2, coc));
  // bloom + anamorphic streak share the bloom buffer
  vec3 bloom = texture(uTex2, uv).rgb;
  col += bloom * pc.p0.x;
  float exposure = F.weather.z;
  col *= exposure;
  col += vec3(F.weather.w);  // lightning / explosion flash
  vec3 c = acesFilm(col);
  float l = lumaOf(c);
  c = mix(vec3(l), c, pc.p1.y);
  c = clamp((c - 0.18) * pc.p1.x + 0.18, 0.0, 1.0);
  vec3 shadowTint = vec3(0.80, 0.98, 1.08), highTint = vec3(1.10, 1.0, 0.84);
  c *= mix(vec3(1.0), mix(shadowTint, highTint, smoothstep(0.08, 0.75, l)), pc.p3.x);
  // vignette
  vec2 q = (uv - 0.5) * vec2(F.screen.x / F.screen.y, 1.0);
  float v = 1.0 - pc.p0.y * smoothstep(0.35, 1.25, length(q));
  c *= v;
  // film grain
  float g = hash12(gl_FragCoord.xy + vec2(F.misc.x * 13.37, F.misc.x * 7.1)) - 0.5;
  c += g * pc.p0.z * (1.0 - l * 0.6);
  c = mix(c, vec3(1.0), pc.p1.w);
  c *= 1.0 - pc.p1.z;
  c = clamp(c, 0.0, 1.0);
  outColor = vec4(pow(c, vec3(1.0 / 2.2)), 1.0);
}
