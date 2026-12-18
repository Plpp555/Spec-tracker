#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "post_common.glsl"
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;
// half resolution gather. uTex0 = HDR scene, uTex1 = depth. p2 = (focus, coef, maxR, 0)
const int TAPS = 28;
void main() {
  vec3 center = texture(uTex0, vUV).rgb;
  float dC = linearDepth(texture(uTex1, vUV).r);
  float cocC = cocPx(dC, pc.p2.x, pc.p2.y, pc.p2.z);
  float R = cocC * 0.5;  // half-resolution pixels
  vec2 texel = pc.p0.xy;
  if (R < 0.6) {
    // still need background pixels that bleed over; sample a small neighbourhood
    R = max(R, 0.0);
  }
  vec3 sum = center;
  float wsum = 1.0;
  float rmax = pc.p2.z * 0.5;
  // an in-focus pixel can still receive blur from nearer, out-of-focus samples
  float Rg = max(R, 0.0);
  float golden = 2.39996323;
  float rot = hash12(gl_FragCoord.xy) * 6.2831853;
  for (int i = 0; i < TAPS; i++) {
    float fi = (float(i) + 0.5) / float(TAPS);
    float rad = sqrt(fi) * max(Rg, rmax * 0.25);
    float ang = float(i) * golden + rot;
    vec2 o = vec2(cos(ang), sin(ang)) * rad;
    vec2 suv = vUV + o * texel;
    vec3 c = min(texture(uTex0, suv).rgb, vec3(32.0));
    float ds = linearDepth(texture(uTex1, suv).r);
    float cs = cocPx(ds, pc.p2.x, pc.p2.y, pc.p2.z) * 0.5;
    float dist = rad;
    float w = 0.0;
    if (ds < dC) w = smoothstep(dist - 0.7, dist + 0.7, cs);              // nearer sample blurs onto us when its own circle covers us
    else w = smoothstep(dist - 0.7, dist + 0.7, min(cs, Rg));           // farther samples limited by our own circle
    w *= 1.0 + 0.5 * clamp(lumaOf(c) * 0.15, 0.0, 4.0);                 // bokeh highlights
    sum += c * w;
    wsum += w;
  }
  outColor = vec4(sum / wsum, 1.0);
}
