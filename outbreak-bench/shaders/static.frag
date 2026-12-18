#version 450
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"

layout(location = 0) in vec3 vPos;
layout(location = 1) in vec3 vNrm;
layout(location = 2) in vec2 vUV;
layout(location = 3) in vec4 vCol;
layout(location = 4) flat in uvec4 vMat;
layout(location = 5) in float vDepth;

layout(location = 0) out vec4 outColor;

const uint MAT_SOLID = 0u, MAT_FACADE = 1u, MAT_ASPHALT = 2u, MAT_SIDEWALK = 3u, MAT_CONCRETE = 4u, MAT_METAL = 5u, MAT_SIGN = 6u,
           MAT_PAINT = 7u, MAT_FOLIAGE = 8u, MAT_EMISSIVE = 9u, MAT_GLASS = 10u, MAT_ROOF = 11u, MAT_WIRE = 12u, MAT_TILE = 13u, MAT_RUBBER = 14u;

float rectMask(vec2 p, vec2 lo, vec2 hi, vec2 aa) {
  vec2 m = smoothstep(lo - aa, lo + aa, p) * (1.0 - smoothstep(hi - aa, hi + aa, p));
  return m.x * m.y;
}

// style table: x = bay width (m), y = floor height (m), window rect in cell coordinates
const vec2 FAC_DIM[6] = vec2[](vec2(1.8, 3.6), vec2(3.6, 3.0), vec2(2.4, 3.2), vec2(3.0, 3.4), vec2(1.5, 3.9), vec2(2.7, 3.3));
const vec4 FAC_WIN[6] = vec4[](vec4(0.02, 0.20, 0.98, 0.80), vec4(0.16, 0.26, 0.84, 0.94), vec4(0.20, 0.30, 0.80, 0.86),
                               vec4(0.14, 0.25, 0.86, 0.80), vec4(0.03, 0.08, 0.97, 0.92), vec4(0.18, 0.22, 0.82, 0.84));

void facade(vec2 uv, uint style, float seed, vec3 wallCol, inout vec3 albedo, inout float rough, inout float metal, inout vec3 emissive) {
  uint st = min(style, 5u);
  vec2 dim = FAC_DIM[st];
  vec4 win = FAC_WIN[st];
  vec2 g = uv / dim;
  vec2 cell = floor(g);
  vec2 f = fract(g);
  vec2 aa = max(fwidth(g), vec2(0.002));
  float night = F.sunColor.w;
  float h = hash12(cell + vec2(seed * 7.13, seed * 3.7));
  float h2 = hash12(cell * 1.7 + vec2(seed * 1.9, 11.0));
  // wall texture
  float grime = fbm2(uv * vec2(0.9, 0.35) + seed * 10.0);
  vec3 wall = wallCol * (0.78 + 0.35 * grime);
  float streak = vnoise(vec2(uv.x * 2.7 + seed * 5.0, uv.y * 0.12));
  wall *= 1.0 - 0.18 * smoothstep(0.55, 0.9, streak);
  if (st == 2u || st == 3u) {  // tile pattern
    vec2 tg = abs(fract(uv / vec2(0.3, 0.12)) - 0.5);
    float line = smoothstep(0.46, 0.5, max(tg.x, tg.y));
    wall *= 1.0 - 0.18 * line;
  }
  float win0 = rectMask(f, win.xy, win.zw, aa);
  float frameM = rectMask(f, win.xy - vec2(0.045, 0.03), win.zw + vec2(0.045, 0.03), aa);
  vec3 frameCol = vec3(0.22, 0.23, 0.25);
  vec3 col = wall;
  rough = 0.85;
  metal = 0.0;
  col = mix(col, frameCol, frameM);
  // glass
  float lit = step(1.0 - mix(0.18, 0.62, night), h);
  vec3 warm = vec3(1.0, 0.72, 0.42), cool = vec3(0.78, 0.9, 1.0), tv = vec3(0.35, 0.5, 1.0);
  vec3 lc = h2 < 0.55 ? warm : (h2 < 0.9 ? cool : tv);
  float flick = h2 > 0.9 ? 0.75 + 0.25 * sin(F.camPos.w * (3.0 + h * 5.0) + h * 40.0) : 1.0;
  float vy = (f.y - win.y) / max(win.w - win.y, 0.01);
  vec3 interior = lc * (1.2 + 1.6 * h) * flick * (0.75 + 0.5 * vy);
  // curtains / blinds
  float curtain = step(0.72, hash12(cell + vec2(3.3, seed))) * smoothstep(0.3, 0.9, 1.0 - vy);
  interior *= 1.0 - 0.7 * curtain;
  float mullion = 1.0 - smoothstep(0.0, 0.05, abs(fract(f.x * (st == 0u || st == 4u ? 2.0 : 1.0)) - 0.5) - 0.44);
  vec3 glassAlb = vec3(0.03, 0.045, 0.06);
  col = mix(col, glassAlb, win0 * (1.0 - 0.0 * mullion));
  rough = mix(rough, 0.06, win0);
  metal = mix(metal, 0.0, win0);
  emissive = interior * lit * win0 * (0.4 + 1.2 * night) * 1.0;
  if (st == 1u) {  // balcony slab + rail
    float slab = rectMask(f, vec2(-0.1, -0.02), vec2(1.1, 0.07), aa);
    col = mix(col, wallCol * 0.7, slab);
    float rail = rectMask(f, vec2(0.05, 0.07), vec2(0.95, 0.30), aa) * (0.5 + 0.5 * step(0.5, fract(uv.x * 6.0)));
    col = mix(col, vec3(0.12), rail * 0.55);
  }
  if (st == 4u) {  // curtain wall: reflective
    rough = mix(rough, 0.04, win0);
    metal = mix(metal, 0.1, win0);
  }
  albedo = col;
}

void main() {
  vec3 N = normalize(vNrm);
  vec3 V = normalize(F.camPos.xyz - vPos);
  uint mat = vMat.x;
  float rough = float(vMat.y) / 255.0;
  float emisAmt = float(vMat.z) / 255.0 * 8.0;
  uint extra = vMat.w;
  vec3 albedo = srgb2lin(vCol.rgb);
  float ao = vCol.a;
  vec3 emissive = vec3(0.0);
  float metal = 0.0;
  float wet = F.weather.x;
  float night = F.sunColor.w;

  if (mat == MAT_FACADE) {
    facade(vUV, extra & 7u, float(extra >> 3u), albedo, albedo, rough, metal, emissive);
    // wet streaks near the ground
    rough = mix(rough, rough * 0.7, wet * 0.5);
  } else if (mat == MAT_ASPHALT) {
    float n1 = fbm2(vPos.xz * 0.35);
    float n2 = vnoise(vPos.xz * 7.0);
    float cracks = smoothstep(0.78, 0.8, vnoise(vPos.xz * 1.7 + 4.0)) * 0.5;
    albedo = albedo * (0.7 + 0.6 * n2) * (0.8 + 0.4 * n1) * (1.0 - cracks * 0.5);
    float puddle = smoothstep(0.52, 0.64, fbm2(vPos.xz * 0.22 + 13.0)) * wet;
    rough = mix(0.88, 0.1, puddle * 0.85);
    rough = mix(rough, 0.45, wet * 0.35 * (1.0 - puddle));
    albedo *= mix(1.0, 0.45, wet);
    // tyre tracks
    float lane = fract(vPos.x / 3.5 + 0.5);
    albedo *= 1.0 - 0.15 * smoothstep(0.1, 0.2, abs(lane - 0.5)) * smoothstep(0.35, 0.28, abs(lane - 0.5));
  } else if (mat == MAT_SIDEWALK) {
    vec2 tp = vPos.xz / 0.45;
    vec2 tf = abs(fract(tp) - 0.5);
    float line = smoothstep(0.47, 0.5, max(tf.x, tf.y));
    float n = vnoise(vPos.xz * 9.0);
    albedo = albedo * (0.8 + 0.4 * n) * (1.0 - 0.35 * line);
    if (extra == 1u) {  // tactile paving (yellow blocks)
      vec2 d = abs(fract(vPos.xz / 0.3) - 0.5);
      float dots = smoothstep(0.34, 0.28, length(d));
      albedo = mix(albedo, vec3(0.62, 0.5, 0.05), 0.85);
      albedo *= 0.8 + 0.4 * dots;
    }
    float puddle = smoothstep(0.55, 0.7, fbm2(vPos.xz * 0.3 + 5.0)) * wet;
    rough = mix(0.85, 0.2, puddle);
    albedo *= mix(1.0, 0.6, wet);
  } else if (mat == MAT_CONCRETE) {
    float n = fbm2(vPos.xz * 1.3 + vPos.y * 0.7);
    float st = vnoise(vec2((vPos.x + vPos.z) * 3.0, vPos.y * 0.15));
    albedo = albedo * (0.75 + 0.5 * n) * (1.0 - 0.2 * smoothstep(0.55, 0.9, st));
    rough = 0.9;
  } else if (mat == MAT_ROOF) {
    float n = fbm2(vPos.xz * 0.8);
    albedo = albedo * (0.7 + 0.6 * n);
    rough = mix(0.8, 0.3, wet);
  } else if (mat == MAT_METAL) {
    metal = 0.75;
    albedo *= 0.9 + 0.2 * vnoise(vPos.xz * 11.0 + vPos.y * 7.0);
    float rust = smoothstep(0.62, 0.8, fbm2(vPos.xz * 2.0 + vPos.y * 1.5));
    albedo = mix(albedo, vec3(0.28, 0.12, 0.05), rust * 0.6);
    metal *= 1.0 - rust * 0.6;
    rough = mix(rough, 0.8, rust);
  } else if (mat == MAT_PAINT) {
    float wear = vnoise(vPos.xz * 6.0);
    albedo *= 0.8 + 0.3 * wear;
    rough = mix(0.55, 0.25, wet);
  } else if (mat == MAT_SIGN) {
    vec4 t = texture(uSign, vUV);
    vec3 txtCols[8] = vec3[](vec3(0.95), vec3(1.0, 0.85, 0.1), vec3(0.9, 0.08, 0.06), vec3(0.2, 0.9, 1.0), vec3(0.2, 0.9, 0.3), vec3(0.03), vec3(1.0, 0.3, 0.7), vec3(1.0, 0.55, 0.1));
    vec3 tc = txtCols[extra & 7u];
    float border = t.g;
    vec3 panel = albedo;
    vec3 c = mix(panel, tc, t.r);
    c = mix(c, tc * 0.9, border * 0.8);
    float flick = (extra & 8u) != 0u ? (0.65 + 0.35 * step(0.0, sin(F.camPos.w * 7.0 + vPos.x * 3.0))) : 1.0;
    albedo = c;
    emissive = c * emisAmt * (0.25 + 0.75 * night) * flick;
    rough = 0.45;
  } else if (mat == MAT_FOLIAGE) {
    float lf = vnoise3(vPos * 3.5);
    float lf2 = vnoise3(vPos * 11.0);
    albedo = mix(albedo * 0.5, albedo * 1.25, lf) * (0.8 + 0.4 * lf2);
    rough = 0.8;
    ao *= 0.5 + 0.5 * smoothstep(0.0, 0.7, lf);
  } else if (mat == MAT_EMISSIVE) {
    emissive = albedo * emisAmt;
    albedo *= 0.3;
  } else if (mat == MAT_GLASS) {
    float inside = hash12(floor(vPos.xz * 1.5) + floor(vPos.y * 0.8));
    albedo = vec3(0.02, 0.03, 0.04);
    emissive = srgb2lin(vCol.rgb) * emisAmt * (0.4 + 0.8 * inside) * (0.3 + 0.7 * night);
    rough = 0.05;
  } else if (mat == MAT_TILE) {
    vec2 tg = abs(fract(vUV / 0.25) - 0.5);
    albedo *= 1.0 - 0.25 * smoothstep(0.46, 0.5, max(tg.x, tg.y));
    rough = 0.4;
  } else if (mat == MAT_RUBBER) {
    albedo *= 0.8;
    rough = 0.95;
  } else {
    // solid: tiny variation to avoid flat colours
    albedo *= 0.92 + 0.16 * vnoise3(vPos * 2.0);
  }

  vec3 col = shadeSurface(vPos, N, V, albedo, rough, metal, ao, emissive, vDepth, gl_FragCoord.xy, hash12(gl_FragCoord.xy));
  col = applyFog(col, vPos);
  outColor = vec4(col, 1.0);
}
