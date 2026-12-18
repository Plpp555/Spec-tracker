// Outbreak Bench - shared shader code (frame uniforms, noise, sky, shadows, clustered lighting)
#ifndef OB_COMMON_GLSL
#define OB_COMMON_GLSL

const float PI = 3.14159265359;

layout(std140, set = 0, binding = 0) uniform FrameBlock {
  mat4 view;
  mat4 proj;
  mat4 viewProj;
  mat4 prevViewProj;
  mat4 invViewProj;
  mat4 cascadeVP[3];
  vec4 cascadeSplits;  // x,y,z = end depth of cascade 0/1/2, w = cascade count
  vec4 camPos;         // xyz, w = time
  vec4 sunDir;         // xyz towards the light, w = shadow strength
  vec4 sunColor;       // rgb radiance, w = night factor
  vec4 skyZenith;      // rgb, w = star intensity
  vec4 skyHorizon;     // rgb, w = sun disc intensity
  vec4 ambientSky;     // rgb, w = ambient scale
  vec4 ambientGround;  // rgb
  vec4 fogColor;       // rgb, w = density
  vec4 fogParams;      // x = height falloff, y = base height, z = anisotropy, w = start distance
  vec4 screen;         // w, h, 1/w, 1/h
  vec4 cluster;        // gridX, gridY, gridZ, lightCount
  vec4 clusterZ;       // near, far, A, B
  vec4 weather;        // x = wetness, y = rain, z = exposure, w = flash
  vec4 shadowParams;   // x = 1/mapSize, y = depth bias, z = normal bias
  vec4 misc;           // x = frame index, y = quality flags
} F;

layout(std430, set = 0, binding = 1) readonly buffer LightBuf { vec4 gLights[]; };
layout(std430, set = 0, binding = 2) readonly buffer ClusterBuf { uint gCluster[]; };
layout(std430, set = 0, binding = 3) readonly buffer BoneBuf { vec4 gBones[]; };
layout(set = 0, binding = 4) uniform sampler2DArrayShadow uShadow;
layout(set = 0, binding = 5) uniform sampler2D uNoise;
layout(set = 0, binding = 6) uniform sampler2D uSign;
layout(set = 0, binding = 7) uniform sampler2D uParticles;

// ---------------------------------------------------------------------------------------------------------------
// hashing / noise
float hash11(float p) {
  p = fract(p * 0.1031);
  p *= p + 33.33;
  p *= p + p;
  return fract(p);
}
float hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}
float hash13(vec3 p3) {
  p3 = fract(p3 * 0.1031);
  p3 += dot(p3, p3.zyx + 31.32);
  return fract((p3.x + p3.y) * p3.z);
}
vec2 hash22(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.xx + p3.yz) * p3.zy);
}
float vnoise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  float a = hash12(i), b = hash12(i + vec2(1, 0)), c = hash12(i + vec2(0, 1)), d = hash12(i + vec2(1, 1));
  return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
float vnoise3(vec3 p) {
  vec3 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  float a = hash13(i), b = hash13(i + vec3(1, 0, 0)), c = hash13(i + vec3(0, 1, 0)), d = hash13(i + vec3(1, 1, 0));
  float e = hash13(i + vec3(0, 0, 1)), g = hash13(i + vec3(1, 0, 1)), h = hash13(i + vec3(0, 1, 1)), k = hash13(i + vec3(1, 1, 1));
  return mix(mix(mix(a, b, f.x), mix(c, d, f.x), f.y), mix(mix(e, g, f.x), mix(h, k, f.x), f.y), f.z);
}
float fbm2(vec2 p) {
  float s = 0.0, a = 0.5;
  for (int i = 0; i < 4; i++) {
    s += a * vnoise(p);
    p = p * 2.03 + 17.1;
    a *= 0.5;
  }
  return s;
}
vec3 srgb2lin(vec3 c) { return c * c; }

// ---------------------------------------------------------------------------------------------------------------
// sky / environment
vec3 skyBase(vec3 d) {
  float t = clamp(d.y, 0.0, 1.0);
  vec3 c = mix(F.skyHorizon.rgb, F.skyZenith.rgb, pow(t, 0.45));
  // below the horizon: darken towards the ground colour
  c = mix(c, F.ambientGround.rgb * 0.6, clamp(-d.y * 3.0, 0.0, 1.0));
  return c;
}

vec3 skyColor(vec3 d) {
  vec3 c = skyBase(d);
  vec3 L = F.sunDir.xyz;
  float sd = max(dot(d, L), 0.0);
  float night = F.sunColor.w;
  // sun / moon glow and disc
  c += F.sunColor.rgb * (pow(sd, 8.0) * 0.06 + pow(sd, 128.0) * 0.5 + smoothstep(0.9996, 0.9999, sd) * F.skyHorizon.w);
  // stars
  if (night > 0.05 && d.y > 0.02) {
    vec3 sp = d * 220.0;
    float h = hash13(floor(sp));
    float star = step(0.9935, h) * smoothstep(0.0, 0.6, length(fract(sp) - 0.5) * -2.0 + 1.0);
    c += vec3(star) * F.skyZenith.w * night * smoothstep(0.02, 0.25, d.y);
  }
  // clouds
  if (d.y > 0.01) {
    vec2 cp = d.xz / (d.y + 0.22) * 1.6 + vec2(F.camPos.w * 0.004, 0.0);
    float cl = fbm2(cp * 1.7);
    cl = smoothstep(0.42, 0.78, cl) * smoothstep(0.0, 0.25, d.y);
    vec3 cloudCol = mix(F.skyHorizon.rgb * 0.55 + F.skyZenith.rgb * 0.25, F.skyHorizon.rgb * 1.1 + F.sunColor.rgb * 0.08, pow(1.0 - d.y, 3.0));
    cloudCol *= 0.6 + 0.8 * pow(sd, 3.0);
    c = mix(c, cloudCol, cl * 0.75);
  }
  return c;
}

vec3 envAmbient(vec3 n) {
  float h = n.y * 0.5 + 0.5;
  return mix(F.ambientGround.rgb, F.ambientSky.rgb, h * h) * F.ambientSky.w;
}

// ---------------------------------------------------------------------------------------------------------------
// shadows (cascaded, hardware PCF + 4 rotated taps)
const vec2 POISSON4[4] = vec2[](vec2(-0.94201624, -0.39906216), vec2(0.94558609, -0.76890725), vec2(-0.094184101, -0.92938870), vec2(0.34495938, 0.29387760));

float sunShadow(vec3 P, vec3 N, float viewDepth, float jitter) {
  if (F.sunDir.w <= 0.001) return 1.0;
  int c = viewDepth < F.cascadeSplits.x ? 0 : (viewDepth < F.cascadeSplits.y ? 1 : 2);
  if (viewDepth > F.cascadeSplits.z) return 1.0;
  if (int(F.cascadeSplits.w) <= c) return 1.0;
  vec3 Pn = P + N * (F.shadowParams.z * float(c + 1));
  vec4 sp = F.cascadeVP[c] * vec4(Pn, 1.0);
  vec2 uv = sp.xy * 0.5 + 0.5;
  float z = sp.z - F.shadowParams.y * float(c + 1);
  if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) return 1.0;
  float ang = jitter * 6.2831853;
  mat2 rot = mat2(cos(ang), sin(ang), -sin(ang), cos(ang));
  float texel = F.shadowParams.x;
  float s = 0.0;
  for (int i = 0; i < 4; i++) {
    vec2 o = rot * POISSON4[i] * texel * 1.5;
    s += texture(uShadow, vec4(uv + o, float(c), z));
  }
  s *= 0.25;
  float fade = smoothstep(F.cascadeSplits.z * 0.85, F.cascadeSplits.z, viewDepth);
  return mix(s, 1.0, fade);
}

// ---------------------------------------------------------------------------------------------------------------
// BRDF
float D_GGX(float NoH, float a) {
  float a2 = a * a;
  float d = (NoH * NoH) * (a2 - 1.0) + 1.0;
  return a2 / (PI * d * d + 1e-7);
}
float V_SmithApprox(float NoV, float NoL, float a) {
  float k = a * 0.5;
  return 0.25 / ((NoV * (1.0 - k) + k) * (NoL * (1.0 - k) + k) + 1e-5);
}
vec3 F_Schlick(vec3 f0, float VoH) { return f0 + (1.0 - f0) * pow(1.0 - VoH, 5.0); }

vec3 evalBrdf(vec3 L, vec3 N, vec3 V, vec3 diffC, vec3 f0, float a) {
  float NoL = max(dot(N, L), 0.0);
  if (NoL <= 0.0) return vec3(0.0);
  vec3 H = normalize(L + V);
  float NoV = max(dot(N, V), 1e-3);
  float NoH = max(dot(N, H), 0.0);
  float VoH = max(dot(V, H), 0.0);
  vec3 spec = D_GGX(NoH, a) * V_SmithApprox(NoV, NoL, a) * F_Schlick(f0, VoH);
  return (diffC * (1.0 / PI) + spec) * NoL;
}

float lightAtten(float d2, float radius) {
  float r2 = radius * radius;
  float x = clamp(1.0 - (d2 * d2) / (r2 * r2), 0.0, 1.0);
  return x * x / (d2 + 0.6);
}

// clustered dynamic lights ------------------------------------------------------------------------------------
uint clusterIndex(vec2 fragCoord, float viewDepth) {
  uint gx = uint(F.cluster.x), gy = uint(F.cluster.y), gz = uint(F.cluster.z);
  uint tx = min(uint(fragCoord.x) / 64u, gx - 1u);
  uint ty = min(uint(fragCoord.y) / 64u, gy - 1u);
  float zs = log2(max(viewDepth, F.clusterZ.x)) * F.clusterZ.z + F.clusterZ.w;
  uint tz = uint(clamp(zs, 0.0, float(gz) - 1.0));
  return (tz * gy + ty) * gx + tx;
}

vec3 dynamicLights(vec3 P, vec3 N, vec3 V, vec3 diffC, vec3 f0, float a, float viewDepth, vec2 fragCoord) {
  vec3 acc = vec3(0.0);
  uint base = clusterIndex(fragCoord, viewDepth) * 33u;
  uint cnt = min(gCluster[base], 32u);
  for (uint i = 0u; i < cnt; i++) {
    uint li = gCluster[base + 1u + i];
    vec4 A = gLights[li * 3u];
    vec4 B = gLights[li * 3u + 1u];
    vec4 C = gLights[li * 3u + 2u];
    vec3 toL = A.xyz - P;
    float d2 = dot(toL, toL);
    if (d2 >= A.w * A.w) continue;
    float d = sqrt(d2);
    vec3 L = toL / d;
    float att = lightAtten(d2, A.w);
    if (B.w < 1.5) {  // spot light
      float cd = dot(-L, C.xyz);
      att *= smoothstep(C.w, B.w, cd);
    }
    if (att <= 0.0) continue;
    acc += evalBrdf(L, N, V, diffC, f0, a) * B.rgb * att;
  }
  return acc;
}

// lighting accumulated at a point, ignoring the surface BRDF (used for particles)
vec3 dynamicLightsSimple(vec3 P, float viewDepth, vec2 fragCoord) {
  vec3 acc = vec3(0.0);
  uint base = clusterIndex(fragCoord, viewDepth) * 33u;
  uint cnt = min(gCluster[base], 32u);
  for (uint i = 0u; i < cnt; i++) {
    uint li = gCluster[base + 1u + i];
    vec4 A = gLights[li * 3u];
    vec4 B = gLights[li * 3u + 1u];
    vec3 toL = A.xyz - P;
    float d2 = dot(toL, toL);
    if (d2 >= A.w * A.w) continue;
    float att = lightAtten(d2, A.w);
    if (B.w < 1.5) {  // spot light: apply the cone
      vec4 C = gLights[li * 3u + 2u];
      vec3 L = toL * inversesqrt(max(d2, 1e-6));
      att *= smoothstep(C.w, B.w, dot(-L, C.xyz));
    }
    acc += B.rgb * att * 0.25;
  }
  return acc;
}

// ---------------------------------------------------------------------------------------------------------------
// fog
vec3 applyFog(vec3 col, vec3 P) {
  vec3 d = P - F.camPos.xyz;
  float dist = length(d);
  if (dist < 1e-3) return col;
  float k = max(F.fogParams.x, 1e-4);
  float h0 = F.fogParams.y;
  float dens = F.fogColor.w;
  float yc = F.camPos.y - h0;
  float dy = d.y;
  float optical;
  float kdy = k * dy;
  float base = dens * exp(-k * yc);
  if (abs(kdy) < 1e-3) optical = base * dist;
  else optical = base * (1.0 - exp(-kdy)) / kdy * dist;
  optical = max(optical - dens * F.fogParams.w * 0.0, 0.0);
  float fog = 1.0 - exp(-optical);
  vec3 V = d / dist;
  float g = F.fogParams.z;
  float cs = dot(V, F.sunDir.xyz);
  float phase = (1.0 - g * g) / (4.0 * PI * pow(1.0 + g * g - 2.0 * g * cs, 1.5));
  vec3 fogCol = F.fogColor.rgb + F.sunColor.rgb * phase * 0.55;
  return mix(col, fogCol, clamp(fog, 0.0, 1.0));
}

// ---------------------------------------------------------------------------------------------------------------
// full surface shading
vec3 shadeSurface(vec3 P, vec3 N, vec3 V, vec3 albedo, float rough, float metal, float ao, vec3 emissive, float viewDepth, vec2 fragCoord,
                  float shadowJitter) {
  float a = max(rough * rough, 0.004);
  vec3 f0 = mix(vec3(0.04), albedo, metal);
  vec3 diffC = albedo * (1.0 - metal);
  vec3 col = vec3(0.0);
  vec3 L = F.sunDir.xyz;
  float NoL = dot(N, L);
  if (NoL > 0.0) {
    float sh = sunShadow(P, N, viewDepth, shadowJitter);
    col += evalBrdf(L, N, V, diffC, f0, a) * F.sunColor.rgb * sh;
  }
  col += diffC * envAmbient(N) * ao;
  float NoV = max(dot(N, V), 1e-3);
  vec3 R = reflect(-V, N);
  vec3 env = mix(skyBase(R), 0.5 * (F.skyHorizon.rgb + F.skyZenith.rgb), rough) * F.ambientSky.w;
  vec3 fres = f0 + (max(vec3(1.0 - rough), f0) - f0) * pow(1.0 - NoV, 5.0);
  col += env * fres * ao * mix(1.0, clamp(N.y * 0.5 + 0.5, 0.2, 1.0), 0.5);
  col += dynamicLights(P, N, V, diffC, f0, a, viewDepth, fragCoord);
  col += emissive;
  return col;
}

#endif
