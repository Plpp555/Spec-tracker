// Outbreak Bench - math library (float only, deterministic trig, right-handed, Y-up)
// Vulkan conventions: reversed-Z infinite projection, Y flipped in clip space.
#pragma once

#include "core/common.h"

namespace ob {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kHalfPi = 1.57079632679489661923f;
constexpr float kDeg2Rad = 0.01745329251994329577f;
constexpr float kRad2Deg = 57.2957795130823208768f;

// ---------------------------------------------------------------------------------------------
// Scalar helpers. The trig functions are polynomial approximations so that every platform and
// every CPU vendor executes exactly the same arithmetic (no libm differences, no vendor intrinsics).
// ---------------------------------------------------------------------------------------------
OB_FORCEINLINE float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
OB_FORCEINLINE int clampi(int x, int a, int b) { return x < a ? a : (x > b ? b : x); }
OB_FORCEINLINE float saturate(float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }
OB_FORCEINLINE float lerpf(float a, float b, float t) { return a + (b - a) * t; }
OB_FORCEINLINE float sqr(float x) { return x * x; }
OB_FORCEINLINE float minf(float a, float b) { return a < b ? a : b; }
OB_FORCEINLINE float maxf(float a, float b) { return a > b ? a : b; }
OB_FORCEINLINE float absf(float a) { return a < 0.f ? -a : a; }
OB_FORCEINLINE float signf(float a) { return a < 0.f ? -1.f : 1.f; }
OB_FORCEINLINE float fractf(float x) { return x - std::floor(x); }
OB_FORCEINLINE float sstep(float e0, float e1, float x) {
  float t = saturate((x - e0) / (e1 - e0));
  return t * t * (3.f - 2.f * t);
}
OB_FORCEINLINE float remapf(float x, float a, float b, float c, float d) { return c + (d - c) * ((x - a) / (b - a)); }
OB_FORCEINLINE float fsqrt(float x) { return std::sqrt(x); }

OB_FORCEINLINE float fsin(float x) {
  x -= kTwoPi * std::floor(x * 0.15915494309189535f + 0.5f);  // [-pi, pi]
  if (x > kHalfPi)
    x = kPi - x;
  else if (x < -kHalfPi)
    x = -kPi - x;
  float x2 = x * x;
  return x * (1.0f + x2 * (-0.16666667f + x2 * (0.008333333f + x2 * (-0.0001984127f + x2 * 2.7557319e-6f))));
}
OB_FORCEINLINE float fcos(float x) { return fsin(x + kHalfPi); }
OB_FORCEINLINE float fatan(float x) {  // |error| < 1e-5 on [-1,1]
  float a = absf(x);
  bool inv = a > 1.f;
  float z = inv ? 1.f / a : a;
  float z2 = z * z;
  float r = z * (0.9998660f + z2 * (-0.3302995f + z2 * (0.1801410f + z2 * (-0.0851330f + z2 * 0.0208351f))));
  if (inv) r = kHalfPi - r;
  return x < 0.f ? -r : r;
}
OB_FORCEINLINE float fatan2(float y, float x) {
  if (x == 0.f) return y > 0.f ? kHalfPi : (y < 0.f ? -kHalfPi : 0.f);
  float r = fatan(y / x);
  if (x < 0.f) r += (y >= 0.f ? kPi : -kPi);
  return r;
}
OB_FORCEINLINE float facos(float x) {
  x = clampf(x, -1.f, 1.f);
  return fatan2(fsqrt(1.f - x * x), x);
}
OB_FORCEINLINE float wrapAngle(float a) { return a - kTwoPi * std::floor((a + kPi) * 0.15915494309189535f); }
OB_FORCEINLINE float angleDiff(float a, float b) { return wrapAngle(a - b); }

// ---------------------------------------------------------------------------------------------
struct Vec2 {
  float x = 0, y = 0;
  Vec2() = default;
  constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}
};
struct Vec3 {
  float x = 0, y = 0, z = 0;
  Vec3() = default;
  constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
  constexpr explicit Vec3(float s) : x(s), y(s), z(s) {}
};
struct Vec4 {
  float x = 0, y = 0, z = 0, w = 0;
  Vec4() = default;
  constexpr Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
  Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
};

OB_FORCEINLINE Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
OB_FORCEINLINE Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
OB_FORCEINLINE Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }
OB_FORCEINLINE float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
OB_FORCEINLINE float length(Vec2 a) { return fsqrt(a.x * a.x + a.y * a.y); }

OB_FORCEINLINE Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
OB_FORCEINLINE Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
OB_FORCEINLINE Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
OB_FORCEINLINE Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
OB_FORCEINLINE Vec3 operator*(float s, Vec3 a) { return {a.x * s, a.y * s, a.z * s}; }
OB_FORCEINLINE Vec3 operator*(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
OB_FORCEINLINE Vec3 operator/(Vec3 a, float s) { float r = 1.f / s; return {a.x * r, a.y * r, a.z * r}; }
OB_FORCEINLINE Vec3& operator+=(Vec3& a, Vec3 b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
OB_FORCEINLINE Vec3& operator-=(Vec3& a, Vec3 b) { a.x -= b.x; a.y -= b.y; a.z -= b.z; return a; }
OB_FORCEINLINE Vec3& operator*=(Vec3& a, float s) { a.x *= s; a.y *= s; a.z *= s; return a; }
OB_FORCEINLINE float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
OB_FORCEINLINE Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
OB_FORCEINLINE float lengthSq(Vec3 a) { return dot(a, a); }
OB_FORCEINLINE float length(Vec3 a) { return fsqrt(dot(a, a)); }
OB_FORCEINLINE Vec3 normalize(Vec3 a) {
  float l = length(a);
  return l > 1e-20f ? a * (1.f / l) : Vec3(0, 1, 0);
}
OB_FORCEINLINE Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
OB_FORCEINLINE Vec3 vmin(Vec3 a, Vec3 b) { return {minf(a.x, b.x), minf(a.y, b.y), minf(a.z, b.z)}; }
OB_FORCEINLINE Vec3 vmax(Vec3 a, Vec3 b) { return {maxf(a.x, b.x), maxf(a.y, b.y), maxf(a.z, b.z)}; }
OB_FORCEINLINE float distance(Vec3 a, Vec3 b) { return length(a - b); }
OB_FORCEINLINE Vec3 reflect(Vec3 i, Vec3 n) { return i - n * (2.f * dot(n, i)); }

// ---------------------------------------------------------------------------------------------
struct Quat {
  float x = 0, y = 0, z = 0, w = 1;
  Quat() = default;
  Quat(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
};
OB_FORCEINLINE Quat operator*(Quat a, Quat b) {
  return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
          a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
OB_FORCEINLINE Quat qnormalize(Quat q) {
  float l = fsqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  if (l < 1e-20f) return Quat();
  float r = 1.f / l;
  return {q.x * r, q.y * r, q.z * r, q.w * r};
}
OB_FORCEINLINE Quat qaxis(Vec3 axis, float angle) {
  float h = angle * 0.5f;
  float s = fsin(h);
  return {axis.x * s, axis.y * s, axis.z * s, fcos(h)};
}
OB_FORCEINLINE Quat qX(float a) { float h = a * 0.5f; return {fsin(h), 0, 0, fcos(h)}; }
OB_FORCEINLINE Quat qY(float a) { float h = a * 0.5f; return {0, fsin(h), 0, fcos(h)}; }
OB_FORCEINLINE Quat qZ(float a) { float h = a * 0.5f; return {0, 0, fsin(h), fcos(h)}; }
// Euler: rotate about Z (roll), then X (pitch), then Y (yaw) in parent space: q = Y * X * Z
OB_FORCEINLINE Quat qEuler(float pitchX, float yawY, float rollZ) { return qY(yawY) * qX(pitchX) * qZ(rollZ); }
OB_FORCEINLINE Vec3 qrotate(Quat q, Vec3 v) {
  Vec3 u(q.x, q.y, q.z);
  Vec3 t = cross(u, v) * 2.f;
  return v + t * q.w + cross(u, t);
}
OB_FORCEINLINE Quat qnlerp(Quat a, Quat b, float t) {
  float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
  float s = d < 0.f ? -1.f : 1.f;
  Quat r(a.x + (b.x * s - a.x) * t, a.y + (b.y * s - a.y) * t, a.z + (b.z * s - a.z) * t, a.w + (b.w * s - a.w) * t);
  return qnormalize(r);
}
Quat qlookRotation(Vec3 forward, Vec3 up);  // maps +Z to forward

// ---------------------------------------------------------------------------------------------
// 3x4 affine matrix (rows), the layout uploaded to the GPU for instances and bones.
struct Mat34 {
  float r[3][4];
  Mat34() { setIdentity(); }
  void setIdentity() {
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 4; j++) r[i][j] = (i == j) ? 1.f : 0.f;
  }
};
OB_FORCEINLINE Mat34 mat34FromQTS(Quat q, Vec3 t, float s) {
  Mat34 m;
  float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
  float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
  m.r[0][0] = (1.f - 2.f * (yy + zz)) * s; m.r[0][1] = 2.f * (xy - wz) * s;         m.r[0][2] = 2.f * (xz + wy) * s;         m.r[0][3] = t.x;
  m.r[1][0] = 2.f * (xy + wz) * s;         m.r[1][1] = (1.f - 2.f * (xx + zz)) * s; m.r[1][2] = 2.f * (yz - wx) * s;         m.r[1][3] = t.y;
  m.r[2][0] = 2.f * (xz - wy) * s;         m.r[2][1] = 2.f * (yz + wx) * s;         m.r[2][2] = (1.f - 2.f * (xx + yy)) * s; m.r[2][3] = t.z;
  return m;
}
// a * b : apply b first, then a
OB_FORCEINLINE Mat34 mul(const Mat34& a, const Mat34& b) {
  Mat34 o;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) o.r[i][j] = a.r[i][0] * b.r[0][j] + a.r[i][1] * b.r[1][j] + a.r[i][2] * b.r[2][j];
    o.r[i][3] = a.r[i][0] * b.r[0][3] + a.r[i][1] * b.r[1][3] + a.r[i][2] * b.r[2][3] + a.r[i][3];
  }
  return o;
}
OB_FORCEINLINE Vec3 transformPoint(const Mat34& m, Vec3 p) {
  return {m.r[0][0] * p.x + m.r[0][1] * p.y + m.r[0][2] * p.z + m.r[0][3],
          m.r[1][0] * p.x + m.r[1][1] * p.y + m.r[1][2] * p.z + m.r[1][3],
          m.r[2][0] * p.x + m.r[2][1] * p.y + m.r[2][2] * p.z + m.r[2][3]};
}
OB_FORCEINLINE Vec3 transformDir(const Mat34& m, Vec3 p) {
  return {m.r[0][0] * p.x + m.r[0][1] * p.y + m.r[0][2] * p.z, m.r[1][0] * p.x + m.r[1][1] * p.y + m.r[1][2] * p.z,
          m.r[2][0] * p.x + m.r[2][1] * p.y + m.r[2][2] * p.z};
}
Mat34 inverseAffine(const Mat34& m);

// ---------------------------------------------------------------------------------------------
// 4x4 matrix, column-major (m[col*4+row]) so it can be uploaded as-is to GLSL mat4.
struct Mat4 {
  float m[16];
};
Mat4 mat4Identity();
Mat4 mul(const Mat4& a, const Mat4& b);
Mat4 mat4FromMat34(const Mat34& a);
Mat4 mat4Translate(Vec3 t);
Mat4 mat4Scale(Vec3 s);
Mat4 mat4LookAt(Vec3 eye, Vec3 target, Vec3 up);  // view matrix (RH, looks down -Z)
Mat4 mat4PerspRevInf(float fovY, float aspect, float nearZ);
Mat4 mat4Ortho(float l, float r, float b, float t, float nearZ, float farZ);  // view-space box, Vulkan depth 0..1
Mat4 mat4Inverse(const Mat4& a);
Vec4 mul(const Mat4& a, const Vec4& v);
OB_FORCEINLINE Vec3 transformPoint(const Mat4& a, Vec3 p) {
  Vec4 r = mul(a, Vec4(p, 1.f));
  return {r.x, r.y, r.z};
}

// ---------------------------------------------------------------------------------------------
struct AABB {
  Vec3 mn{1e30f, 1e30f, 1e30f}, mx{-1e30f, -1e30f, -1e30f};
  void expand(Vec3 p) { mn = vmin(mn, p); mx = vmax(mx, p); }
  void expand(const AABB& b) { mn = vmin(mn, b.mn); mx = vmax(mx, b.mx); }
  Vec3 center() const { return (mn + mx) * 0.5f; }
  Vec3 extent() const { return (mx - mn) * 0.5f; }
  bool valid() const { return mx.x >= mn.x; }
};

struct Plane {
  Vec3 n;
  float d = 0;
  bool valid = false;
};
struct Frustum {
  Plane p[6];
  static Frustum fromViewProj(const Mat4& vp);
  bool sphere(Vec3 c, float r) const;
  bool aabb(const AABB& b) const;
};

// ---------------------------------------------------------------------------------------------
// Hashing / random numbers / noise (all deterministic, counter based where it matters)
OB_FORCEINLINE u32 hash32(u32 x) {
  x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
  return x;
}
OB_FORCEINLINE u32 hashCombine(u32 a, u32 b) { return hash32(a ^ (b + 0x9e3779b9U + (a << 6) + (a >> 2))); }
OB_FORCEINLINE float hashf(u32 x) { return (hash32(x) >> 8) * (1.0f / 16777216.0f); }
OB_FORCEINLINE float hashf2(u32 a, u32 b) { return (hashCombine(a, b) >> 8) * (1.0f / 16777216.0f); }

struct Rng {
  u64 state = 0x853c49e6748fea9bULL;
  u64 inc = 0xda3e39cb94b95bdbULL;
  explicit Rng(u64 seed = 1, u64 seq = 7) { state = 0; inc = (seq << 1u) | 1u; next(); state += seed; next(); }
  u32 next() {
    u64 old = state;
    state = old * 6364136223846793005ULL + inc;
    u32 xs = (u32)(((old >> 18u) ^ old) >> 27u);
    u32 rot = (u32)(old >> 59u);
    return (xs >> rot) | (xs << ((~rot + 1u) & 31));
  }
  float f() { return (next() >> 8) * (1.0f / 16777216.0f); }
  float range(float a, float b) { return a + (b - a) * f(); }
  int irange(int a, int b) { return a + (int)(next() % (u32)(b - a + 1)); }  // inclusive
  bool chance(float p) { return f() < p; }
  Vec3 inSphere() {
    for (int i = 0; i < 16; i++) {
      Vec3 v(range(-1, 1), range(-1, 1), range(-1, 1));
      if (lengthSq(v) <= 1.f) return v;
    }
    return Vec3(0, 1, 0);
  }
};

float valueNoise2(float x, float y, u32 seed);
float valueNoise3(float x, float y, float z, u32 seed);
float fbm2(float x, float y, int octaves, u32 seed);
float fbm3(float x, float y, float z, int octaves, u32 seed);
// tileable variant (period in lattice cells)
float valueNoise2T(float x, float y, int period, u32 seed);
float fbm2T(float x, float y, int period, int octaves, u32 seed);

// ---------------------------------------------------------------------------------------------
// Packing helpers
OB_FORCEINLINE u8 unorm8(float v) { return (u8)(saturate(v) * 255.f + 0.5f); }
OB_FORCEINLINE i8 snorm8(float v) { return (i8)(int)(clampf(v, -1.f, 1.f) * 127.f + (v < 0 ? -0.5f : 0.5f)); }
OB_FORCEINLINE u32 packRGBA8(float r, float g, float b, float a) {
  return (u32)unorm8(r) | ((u32)unorm8(g) << 8) | ((u32)unorm8(b) << 16) | ((u32)unorm8(a) << 24);
}
OB_FORCEINLINE u32 packRGBA8(Vec3 c, float a = 1.f) { return packRGBA8(c.x, c.y, c.z, a); }
u16 floatToHalf(float f);
// 0xRRGGBB sRGB-encoded hex -> Vec3 (no conversion; the shaders treat vertex colours as sRGB)
OB_FORCEINLINE Vec3 hexColor(u32 rgb) {
  return {((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f};
}
Vec3 hsv2rgb(float h, float s, float v);
OB_FORCEINLINE float srgbToLinear(float c) { return c * c; }

}  // namespace ob
