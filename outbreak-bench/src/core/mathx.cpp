#include "core/mathx.h"

namespace ob {

Quat qlookRotation(Vec3 forward, Vec3 up) {
  Vec3 z = normalize(forward);
  Vec3 x = cross(up, z);
  if (lengthSq(x) < 1e-10f) x = cross(Vec3(1, 0, 0), z);
  x = normalize(x);
  Vec3 y = cross(z, x);
  float m00 = x.x, m01 = y.x, m02 = z.x;
  float m10 = x.y, m11 = y.y, m12 = z.y;
  float m20 = x.z, m21 = y.z, m22 = z.z;
  float tr = m00 + m11 + m22;
  Quat q;
  if (tr > 0.f) {
    float s = fsqrt(tr + 1.f) * 2.f;
    q.w = 0.25f * s;
    q.x = (m21 - m12) / s;
    q.y = (m02 - m20) / s;
    q.z = (m10 - m01) / s;
  } else if (m00 > m11 && m00 > m22) {
    float s = fsqrt(1.f + m00 - m11 - m22) * 2.f;
    q.w = (m21 - m12) / s;
    q.x = 0.25f * s;
    q.y = (m01 + m10) / s;
    q.z = (m02 + m20) / s;
  } else if (m11 > m22) {
    float s = fsqrt(1.f + m11 - m00 - m22) * 2.f;
    q.w = (m02 - m20) / s;
    q.x = (m01 + m10) / s;
    q.y = 0.25f * s;
    q.z = (m12 + m21) / s;
  } else {
    float s = fsqrt(1.f + m22 - m00 - m11) * 2.f;
    q.w = (m10 - m01) / s;
    q.x = (m02 + m20) / s;
    q.y = (m12 + m21) / s;
    q.z = 0.25f * s;
  }
  return qnormalize(q);
}

Mat34 inverseAffine(const Mat34& m) {
  float a = m.r[0][0], b = m.r[0][1], c = m.r[0][2];
  float d = m.r[1][0], e = m.r[1][1], f = m.r[1][2];
  float g = m.r[2][0], h = m.r[2][1], i = m.r[2][2];
  float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
  float det = a * A + b * B + c * C;
  float id = std::fabs(det) > 1e-30f ? 1.f / det : 0.f;
  Mat34 o;
  o.r[0][0] = A * id;
  o.r[0][1] = -(b * i - c * h) * id;
  o.r[0][2] = (b * f - c * e) * id;
  o.r[1][0] = B * id;
  o.r[1][1] = (a * i - c * g) * id;
  o.r[1][2] = -(a * f - c * d) * id;
  o.r[2][0] = C * id;
  o.r[2][1] = -(a * h - b * g) * id;
  o.r[2][2] = (a * e - b * d) * id;
  float tx = m.r[0][3], ty = m.r[1][3], tz = m.r[2][3];
  o.r[0][3] = -(o.r[0][0] * tx + o.r[0][1] * ty + o.r[0][2] * tz);
  o.r[1][3] = -(o.r[1][0] * tx + o.r[1][1] * ty + o.r[1][2] * tz);
  o.r[2][3] = -(o.r[2][0] * tx + o.r[2][1] * ty + o.r[2][2] * tz);
  return o;
}

// ------------------------------------------------------------------------------------------------
Mat4 mat4Identity() {
  Mat4 r;
  std::memset(r.m, 0, sizeof(r.m));
  r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.f;
  return r;
}

Mat4 mul(const Mat4& a, const Mat4& b) {
  Mat4 r;
  for (int c = 0; c < 4; c++)
    for (int row = 0; row < 4; row++) {
      float s = 0.f;
      for (int k = 0; k < 4; k++) s += a.m[k * 4 + row] * b.m[c * 4 + k];
      r.m[c * 4 + row] = s;
    }
  return r;
}

Vec4 mul(const Mat4& a, const Vec4& v) {
  return {a.m[0] * v.x + a.m[4] * v.y + a.m[8] * v.z + a.m[12] * v.w, a.m[1] * v.x + a.m[5] * v.y + a.m[9] * v.z + a.m[13] * v.w,
          a.m[2] * v.x + a.m[6] * v.y + a.m[10] * v.z + a.m[14] * v.w, a.m[3] * v.x + a.m[7] * v.y + a.m[11] * v.z + a.m[15] * v.w};
}

Mat4 mat4FromMat34(const Mat34& a) {
  Mat4 r = mat4Identity();
  for (int row = 0; row < 3; row++)
    for (int col = 0; col < 4; col++) r.m[col * 4 + row] = a.r[row][col];
  return r;
}

Mat4 mat4Translate(Vec3 t) {
  Mat4 r = mat4Identity();
  r.m[12] = t.x;
  r.m[13] = t.y;
  r.m[14] = t.z;
  return r;
}

Mat4 mat4Scale(Vec3 s) {
  Mat4 r = mat4Identity();
  r.m[0] = s.x;
  r.m[5] = s.y;
  r.m[10] = s.z;
  return r;
}

Mat4 mat4LookAt(Vec3 eye, Vec3 target, Vec3 up) {
  Vec3 f = normalize(target - eye);
  Vec3 s = cross(f, up);
  if (lengthSq(s) < 1e-10f) s = cross(f, Vec3(1, 0, 0));
  s = normalize(s);
  Vec3 u = cross(s, f);
  Mat4 r = mat4Identity();
  r.m[0] = s.x;  r.m[4] = s.y;  r.m[8] = s.z;   r.m[12] = -dot(s, eye);
  r.m[1] = u.x;  r.m[5] = u.y;  r.m[9] = u.z;   r.m[13] = -dot(u, eye);
  r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z; r.m[14] = dot(f, eye);
  return r;
}

Mat4 mat4PerspRevInf(float fovY, float aspect, float nearZ) {
  float h = fovY * 0.5f;
  float f = fcos(h) / fsin(h);
  Mat4 r;
  std::memset(r.m, 0, sizeof(r.m));
  r.m[0] = f / aspect;
  r.m[5] = -f;
  r.m[11] = -1.f;   // clip.w = -z
  r.m[14] = nearZ;  // clip.z = near (reversed-Z, infinite far)
  return r;
}

Mat4 mat4Ortho(float l, float r_, float b, float t, float nearZ, float farZ) {
  Mat4 r;
  std::memset(r.m, 0, sizeof(r.m));
  r.m[0] = 2.f / (r_ - l);
  r.m[5] = -2.f / (t - b);
  r.m[10] = -1.f / (farZ - nearZ);
  r.m[12] = -(r_ + l) / (r_ - l);
  r.m[13] = (t + b) / (t - b);
  r.m[14] = -nearZ / (farZ - nearZ);
  r.m[15] = 1.f;
  return r;
}

Mat4 mat4Inverse(const Mat4& a) {
  const float* m = a.m;
  float inv[16];
  inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
  inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
  inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
  inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
  inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
  float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  Mat4 r = mat4Identity();
  if (std::fabs(det) < 1e-30f) return r;
  float id = 1.f / det;
  for (int i = 0; i < 16; i++) r.m[i] = inv[i] * id;
  return r;
}

// ------------------------------------------------------------------------------------------------
Frustum Frustum::fromViewProj(const Mat4& vp) {
  auto row = [&](int i) { return Vec4(vp.m[i], vp.m[4 + i], vp.m[8 + i], vp.m[12 + i]); };
  Vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
  Vec4 eq[6] = {{r3.x + r0.x, r3.y + r0.y, r3.z + r0.z, r3.w + r0.w}, {r3.x - r0.x, r3.y - r0.y, r3.z - r0.z, r3.w - r0.w},
                {r3.x + r1.x, r3.y + r1.y, r3.z + r1.z, r3.w + r1.w}, {r3.x - r1.x, r3.y - r1.y, r3.z - r1.z, r3.w - r1.w},
                r2,                                                    {r3.x - r2.x, r3.y - r2.y, r3.z - r2.z, r3.w - r2.w}};
  Frustum f;
  for (int i = 0; i < 6; i++) {
    float l = fsqrt(eq[i].x * eq[i].x + eq[i].y * eq[i].y + eq[i].z * eq[i].z);
    if (l > 1e-6f) {
      f.p[i].n = Vec3(eq[i].x / l, eq[i].y / l, eq[i].z / l);
      f.p[i].d = eq[i].w / l;
      f.p[i].valid = true;
    }
  }
  return f;
}

bool Frustum::sphere(Vec3 c, float r) const {
  for (int i = 0; i < 6; i++)
    if (p[i].valid && dot(p[i].n, c) + p[i].d < -r) return false;
  return true;
}

bool Frustum::aabb(const AABB& b) const {
  for (int i = 0; i < 6; i++) {
    if (!p[i].valid) continue;
    Vec3 v(p[i].n.x >= 0 ? b.mx.x : b.mn.x, p[i].n.y >= 0 ? b.mx.y : b.mn.y, p[i].n.z >= 0 ? b.mx.z : b.mn.z);
    if (dot(p[i].n, v) + p[i].d < 0.f) return false;
  }
  return true;
}

// ------------------------------------------------------------------------------------------------
static OB_FORCEINLINE float lat2(int ix, int iy, u32 seed) { return hashf(hashCombine(hashCombine((u32)ix, (u32)iy), seed)); }
static OB_FORCEINLINE float lat3(int ix, int iy, int iz, u32 seed) {
  return hashf(hashCombine(hashCombine(hashCombine((u32)ix, (u32)iy), (u32)iz), seed));
}
static OB_FORCEINLINE float fade(float t) { return t * t * (3.f - 2.f * t); }

float valueNoise2(float x, float y, u32 seed) {
  float fx0 = std::floor(x), fy0 = std::floor(y);
  int ix = (int)fx0, iy = (int)fy0;
  float fx = fade(x - fx0), fy = fade(y - fy0);
  float a = lat2(ix, iy, seed), b = lat2(ix + 1, iy, seed), c = lat2(ix, iy + 1, seed), d = lat2(ix + 1, iy + 1, seed);
  return lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy);
}

float valueNoise3(float x, float y, float z, u32 seed) {
  float fx0 = std::floor(x), fy0 = std::floor(y), fz0 = std::floor(z);
  int ix = (int)fx0, iy = (int)fy0, iz = (int)fz0;
  float fx = fade(x - fx0), fy = fade(y - fy0), fz = fade(z - fz0);
  float c000 = lat3(ix, iy, iz, seed), c100 = lat3(ix + 1, iy, iz, seed);
  float c010 = lat3(ix, iy + 1, iz, seed), c110 = lat3(ix + 1, iy + 1, iz, seed);
  float c001 = lat3(ix, iy, iz + 1, seed), c101 = lat3(ix + 1, iy, iz + 1, seed);
  float c011 = lat3(ix, iy + 1, iz + 1, seed), c111 = lat3(ix + 1, iy + 1, iz + 1, seed);
  float x00 = lerpf(c000, c100, fx), x10 = lerpf(c010, c110, fx);
  float x01 = lerpf(c001, c101, fx), x11 = lerpf(c011, c111, fx);
  return lerpf(lerpf(x00, x10, fy), lerpf(x01, x11, fy), fz);
}

float fbm2(float x, float y, int octaves, u32 seed) {
  float s = 0.f, a = 0.5f, norm = 0.f;
  for (int i = 0; i < octaves; i++) {
    s += a * valueNoise2(x, y, seed + (u32)i * 131u);
    norm += a;
    x = x * 2.03f + 17.1f;
    y = y * 2.03f + 9.7f;
    a *= 0.5f;
  }
  return s / norm;
}

float fbm3(float x, float y, float z, int octaves, u32 seed) {
  float s = 0.f, a = 0.5f, norm = 0.f;
  for (int i = 0; i < octaves; i++) {
    s += a * valueNoise3(x, y, z, seed + (u32)i * 131u);
    norm += a;
    x = x * 2.03f + 17.1f;
    y = y * 2.03f + 9.7f;
    z = z * 2.03f + 3.3f;
    a *= 0.5f;
  }
  return s / norm;
}

static OB_FORCEINLINE int wrapi(int v, int p) {
  v %= p;
  return v < 0 ? v + p : v;
}
float valueNoise2T(float x, float y, int period, u32 seed) {
  float fx0 = std::floor(x), fy0 = std::floor(y);
  int ix = (int)fx0, iy = (int)fy0;
  float fx = fade(x - fx0), fy = fade(y - fy0);
  int x0 = wrapi(ix, period), x1 = wrapi(ix + 1, period), y0 = wrapi(iy, period), y1 = wrapi(iy + 1, period);
  float a = lat2(x0, y0, seed), b = lat2(x1, y0, seed), c = lat2(x0, y1, seed), d = lat2(x1, y1, seed);
  return lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy);
}
float fbm2T(float x, float y, int period, int octaves, u32 seed) {
  float s = 0.f, a = 0.5f, norm = 0.f;
  for (int i = 0; i < octaves; i++) {
    s += a * valueNoise2T(x, y, period, seed + (u32)i * 131u);
    norm += a;
    x *= 2.f;
    y *= 2.f;
    period *= 2;
    a *= 0.5f;
  }
  return s / norm;
}

// ------------------------------------------------------------------------------------------------
u16 floatToHalf(float f) {
  u32 x;
  std::memcpy(&x, &f, 4);
  u32 sign = (x >> 16) & 0x8000u;
  int exp = (int)((x >> 23) & 0xffu) - 127 + 15;
  u32 mant = x & 0x7fffffu;
  if (exp <= 0) {
    if (exp < -10) return (u16)sign;
    mant |= 0x800000u;
    u32 shift = (u32)(14 - exp);
    u32 half = mant >> shift;
    if ((mant >> (shift - 1)) & 1u) half++;
    return (u16)(sign | half);
  }
  if (exp >= 31) return (u16)(sign | 0x7c00u);
  u16 h = (u16)(sign | ((u32)exp << 10) | (mant >> 13));
  if (mant & 0x1000u) h++;
  return h;
}

Vec3 hsv2rgb(float h, float s, float v) {
  h = fractf(h) * 6.f;
  float c = v * s;
  float x = c * (1.f - absf(std::fmod(h, 2.f) - 1.f));
  float m = v - c;
  Vec3 r;
  int i = (int)h;
  switch (i) {
    case 0: r = Vec3(c, x, 0); break;
    case 1: r = Vec3(x, c, 0); break;
    case 2: r = Vec3(0, c, x); break;
    case 3: r = Vec3(0, x, c); break;
    case 4: r = Vec3(x, 0, c); break;
    default: r = Vec3(c, 0, x); break;
  }
  return Vec3(r.x + m, r.y + m, r.z + m);
}

}  // namespace ob
