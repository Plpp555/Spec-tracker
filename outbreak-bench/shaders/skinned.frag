#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"

layout(location = 0) in vec3 vWorld;
layout(location = 1) in vec3 vNrm;
layout(location = 2) in vec3 vBind;
layout(location = 3) in vec4 vCol;
layout(location = 4) flat in uvec4 vInfo;
layout(location = 5) flat in uvec4 vInst;
layout(location = 6) in float vDepth;

layout(location = 0) out vec4 outColor;

vec3 camoJsdf(vec3 p, float seed) {
  float n = fbm2(p.xy * 9.0 + p.z * 7.0 + seed);
  float m = vnoise(p.yz * 6.0 + p.x * 5.0 + seed * 2.0);
  vec3 tan_ = vec3(0.42, 0.38, 0.22), olive = vec3(0.17, 0.22, 0.09), dgreen = vec3(0.06, 0.10, 0.05), brown = vec3(0.17, 0.11, 0.06);
  vec3 c = olive;
  c = mix(c, tan_, step(0.56, n));
  c = mix(c, brown, step(0.62, m) * (1.0 - step(0.56, n)));
  c = mix(c, dgreen, step(0.7, n * 0.6 + m * 0.5));
  return c;
}
vec3 camoVehicle(vec3 p, float seed) {
  float n = fbm2(p.xz * 0.9 + p.y * 0.6 + seed);
  vec3 olive = vec3(0.13, 0.17, 0.08), black = vec3(0.025, 0.03, 0.025), brown = vec3(0.14, 0.1, 0.05);
  vec3 c = olive;
  c = mix(c, brown, step(0.5, n));
  c = mix(c, black, step(0.66, n));
  return c;
}

void main() {
  vec3 N = normalize(vNrm);
  if (!gl_FrontFacing) N = -N;
  vec3 V = normalize(F.camPos.xyz - vWorld);
  uint slot = vInfo.x;
  float ao = float(vInfo.y) / 255.0;
  float rough = float(vInfo.z) / 255.0;
  uint extra = vInfo.w;
  uint flags = vInst.y >> 16u;
  float seed = float(vInst.y & 0xffffu);
  vec3 albedo = srgb2lin(vCol.rgb);
  float emisAmt = vCol.a * 8.0;
  vec3 tint = vec3(float(vInst.x & 255u), float((vInst.x >> 8u) & 255u), float((vInst.x >> 16u) & 255u)) * (2.0 / 255.0);
  tint = tint * tint;
  float metal = 0.0;
  vec3 emissive = vec3(0.0);
  bool zombie = (flags & 1u) != 0u;

  if ((extra & 1u) != 0u) albedo = camoJsdf(vBind, seed * 0.01);
  if ((extra & 2u) != 0u) albedo = camoVehicle(vWorld * 0.35 - vec3(0.0), seed * 0.01);
  if (slot == 1u || slot == 2u || slot == 3u) albedo *= tint;
  if (slot == 4u && (extra & 1u) == 0u) albedo *= mix(vec3(1.0), tint, 0.4);
  if (slot == 5u) { metal = 0.7; rough = max(rough, 0.28); }
  if (slot == 0u) {
    if (zombie) albedo = mix(albedo, vec3(0.30, 0.34, 0.27), 0.7) * (0.7 + 0.5 * tint);
    else albedo *= mix(vec3(1.0), tint, 0.35);
  }
  if (zombie) {
    float blood = smoothstep(0.58, 0.72, fbm2(vBind.xy * 7.0 + vBind.z * 5.0 + seed));
    float dirt = fbm2(vBind.xz * 5.0 + seed * 0.3);
    albedo = mix(albedo, vec3(0.22, 0.015, 0.012), blood * (slot == 0u ? 0.8 : 0.9));
    albedo *= 0.55 + 0.45 * dirt;
    if (slot == 0u) { rough = 0.55; }
  }
  if ((flags & 8u) != 0u) albedo *= 0.55;
  if (slot == 7u) {
    bool on = (flags & 4u) != 0u;
    emissive = albedo * emisAmt * (on ? 1.0 : 0.06);
    if ((flags & 32u) != 0u) emissive *= 0.5 + 0.5 * step(0.0, sin(F.camPos.w * 18.0 + seed));
    albedo *= 0.25;
  } else {
    emissive = albedo * emisAmt * 0.3;
  }
  if ((flags & 2u) != 0u) {  // burning: flickering embers on the lower part
    float fl = vnoise(vec2(vBind.y * 5.0 - F.camPos.w * 3.0, seed)) * smoothstep(1.2, 0.0, vBind.y);
    emissive += vec3(1.0, 0.35, 0.05) * fl * 2.5;
  }
  float wet = F.weather.x;
  rough = mix(rough, rough * 0.7, wet * 0.5);
  vec3 col = shadeSurface(vWorld, N, V, albedo, rough, metal, ao, emissive, vDepth, gl_FragCoord.xy, hash12(gl_FragCoord.xy + 3.0));
  // cinematic rim light from the sky / moon
  float rim = pow(1.0 - max(dot(N, V), 0.0), 3.0);
  col += rim * (F.ambientSky.rgb * 0.8 + F.sunColor.rgb * 0.05) * ao * 0.6;
  col = applyFog(col, vWorld);
  outColor = vec4(col, 1.0);
}
