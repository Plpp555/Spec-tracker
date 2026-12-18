#include "assets/mesh_builder.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ob {

Style makeStyle(Vec3 color, u8 mat, u8 rough, u8 emis, u8 extra) {
  Style s;
  s.color = color;
  s.mat = mat;
  s.rough = rough;
  s.emis = emis;
  s.extra = extra;
  return s;
}

Vec3 rgbHex(u32 hex) { return hexColor(hex); }

static float det3(const Mat34& m) {
  return m.r[0][0] * (m.r[1][1] * m.r[2][2] - m.r[1][2] * m.r[2][1]) - m.r[0][1] * (m.r[1][0] * m.r[2][2] - m.r[1][2] * m.r[2][0]) +
         m.r[0][2] * (m.r[1][0] * m.r[2][1] - m.r[1][1] * m.r[2][0]);
}

// normal matrix: cofactor matrix of the upper 3x3 (== det * inverse transpose), sign corrected for mirrored transforms
static Mat34 normalMatrix(const Mat34& m) {
  Mat34 n;
  const float(*a)[4] = m.r;
  n.r[0][0] = a[1][1] * a[2][2] - a[1][2] * a[2][1];
  n.r[0][1] = a[1][2] * a[2][0] - a[1][0] * a[2][2];
  n.r[0][2] = a[1][0] * a[2][1] - a[1][1] * a[2][0];
  n.r[1][0] = a[0][2] * a[2][1] - a[0][1] * a[2][2];
  n.r[1][1] = a[0][0] * a[2][2] - a[0][2] * a[2][0];
  n.r[1][2] = a[0][1] * a[2][0] - a[0][0] * a[2][1];
  n.r[2][0] = a[0][1] * a[1][2] - a[0][2] * a[1][1];
  n.r[2][1] = a[0][2] * a[1][0] - a[0][0] * a[1][2];
  n.r[2][2] = a[0][0] * a[1][1] - a[0][1] * a[1][0];
  for (int i = 0; i < 3; i++) n.r[i][3] = 0.f;
  if (det3(m) < 0.f)
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++) n.r[i][j] = -n.r[i][j];
  return n;
}

void MeshBuilder::push(const Mat34& m) {
  stack_.push_back(mul(stack_.back(), m));
  nstack_.push_back(normalMatrix(stack_.back()));
  flip_ = det3(stack_.back()) < 0.f;
}
void MeshBuilder::pop() {
  if (stack_.size() > 1) {
    stack_.pop_back();
    nstack_.pop_back();
  }
  flip_ = det3(stack_.back()) < 0.f;
}
void MeshBuilder::pushTRS(Vec3 t, Quat q, float s) { push(mat34FromQTS(q, t, s)); }

u32 MeshBuilder::emit(Vec3 lp, Vec3 ln, float u, float v) {
  const Mat34& m = stack_.back();
  GVert g;
  g.p = transformPoint(m, lp);
  g.n = normalize(transformDir(nstack_.back(), ln));
  g.u = u;
  g.v = v;
  g.r = unorm8(style.color.x);
  g.g = unorm8(style.color.y);
  g.b = unorm8(style.color.z);
  float aoT = 1.f;
  if (style.aoTop != style.aoBottom) aoT = lerpf(style.aoBottom, style.aoTop, saturate((g.p.y - style.aoY0) / (style.aoY1 - style.aoY0 + 1e-6f)));
  else aoT = style.aoTop;
  g.ao = unorm8(aoT * style.ao);
  g.mat = style.mat;
  g.rough = style.rough;
  g.emis = style.emis;
  g.extra = style.extra;
  g.slot = style.slot;
  if (style.ramp) {
    float t = saturate(dot(g.p - style.rampOrigin, style.rampDir) / style.rampLen);
    t = t * t * (3.f - 2.f * t);
    u8 w1 = (u8)(t * 255.f + 0.5f);
    g.bone[0] = style.bone0;
    g.bone[1] = style.bone1;
    g.weight[0] = (u8)(255 - w1);
    g.weight[1] = w1;
  } else {
    g.bone[0] = style.bone0;
    g.weight[0] = 255;
  }
  verts.push_back(g);
  return (u32)verts.size() - 1;
}

void MeshBuilder::triIdx(u32 a, u32 b, u32 c) {
  idx.push_back(a);
  if (flip_) {
    idx.push_back(c);
    idx.push_back(b);
  } else {
    idx.push_back(b);
    idx.push_back(c);
  }
}

void MeshBuilder::tri(Vec3 a, Vec3 b, Vec3 c) {
  Vec3 n = normalize(cross(b - a, c - a));
  u32 ia = emit(a, n, 0, 0), ib = emit(b, n, 1, 0), ic = emit(c, n, 0, 1);
  triIdx(ia, ib, ic);
}

void MeshBuilder::quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d, float uo, float vo) {
  Vec3 n = cross(b - a, c - a);
  if (lengthSq(n) < 1e-14f) n = cross(c - a, d - a);
  n = normalize(n);
  Vec3 e1 = normalize(b - a), e2 = normalize(d - a);
  auto uv = [&](Vec3 p, float* u, float* v) {
    *u = dot(p - a, e1) + uo;
    *v = dot(p - a, e2) + vo;
  };
  float u[4], v[4];
  Vec3 ps[4] = {a, b, c, d};
  u32 id[4];
  for (int i = 0; i < 4; i++) {
    uv(ps[i], &u[i], &v[i]);
    id[i] = emit(ps[i], n, u[i], v[i]);
  }
  triIdx(id[0], id[1], id[2]);
  triIdx(id[0], id[2], id[3]);
}

void MeshBuilder::quadUV(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec2 ua, Vec2 ub, Vec2 uc, Vec2 ud) {
  Vec3 n = cross(b - a, c - a);
  if (lengthSq(n) < 1e-14f) n = cross(c - a, d - a);
  n = normalize(n);
  u32 i0 = emit(a, n, ua.x, ua.y), i1 = emit(b, n, ub.x, ub.y), i2 = emit(c, n, uc.x, uc.y), i3 = emit(d, n, ud.x, ud.y);
  triIdx(i0, i1, i2);
  triIdx(i0, i2, i3);
}

void MeshBuilder::box(Vec3 c, Vec3 h) {
  float x0 = c.x - h.x, x1 = c.x + h.x, y0 = c.y - h.y, y1 = c.y + h.y, z0 = c.z - h.z, z1 = c.z + h.z;
  quad({x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1});  // +X
  quad({x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0});  // -X
  quad({x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1});  // +Z
  quad({x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0});  // -Z
  quad({x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0});  // +Y
  quad({x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1});  // -Y
}

void MeshBuilder::boxNoBottom(Vec3 c, Vec3 h) {
  float x0 = c.x - h.x, x1 = c.x + h.x, y0 = c.y - h.y, y1 = c.y + h.y, z0 = c.z - h.z, z1 = c.z + h.z;
  quad({x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1});
  quad({x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0});
  quad({x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1});
  quad({x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0});
  quad({x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0});
}

void MeshBuilder::disc(Vec3 c, float r, int segs, bool up) {
  Vec3 n(0, up ? 1.f : -1.f, 0);
  u32 ic = emit(c, n, 0.f, 0.f);
  std::vector<u32> ring(segs);
  for (int i = 0; i < segs; i++) {
    float a = kTwoPi * (float)i / (float)segs;
    ring[i] = emit(c + Vec3(r * fcos(a), 0.f, r * fsin(a)), n, r * fcos(a), r * fsin(a));
  }
  for (int i = 0; i < segs; i++) {
    u32 a = ring[i], b = ring[(i + 1) % segs];
    if (up) triIdx(ic, b, a);
    else triIdx(ic, a, b);
  }
}

void MeshBuilder::cylinder(Vec3 base, float h, float r0, float r1, int segs, bool capBottom, bool capTop) {
  float slope = (r0 - r1) / std::max(h, 1e-5f);
  std::vector<u32> bot(segs + 1), top(segs + 1);
  float circ0 = kTwoPi * r0;
  for (int i = 0; i <= segs; i++) {
    float a = kTwoPi * (float)i / (float)segs;
    float ca = fcos(a), sa = fsin(a);
    Vec3 n = normalize(Vec3(ca, slope, sa));
    float u = circ0 * (float)i / (float)segs;
    bot[i] = emit(base + Vec3(r0 * ca, 0.f, r0 * sa), n, u, 0.f);
    top[i] = emit(base + Vec3(r1 * ca, h, r1 * sa), n, u, h);
  }
  for (int i = 0; i < segs; i++) {
    triIdx(bot[i], top[i + 1], bot[i + 1]);
    triIdx(bot[i], top[i], top[i + 1]);
  }
  if (capBottom && r0 > 1e-5f) disc(base, r0, segs, false);
  if (capTop && r1 > 1e-5f) disc(base + Vec3(0, h, 0), r1, segs, true);
}

void MeshBuilder::ellipticCylinder(Vec3 base, float h, float rx, float rz, int segs, bool capTop, bool capBottom) {
  std::vector<u32> bot(segs + 1), top(segs + 1);
  for (int i = 0; i <= segs; i++) {
    float a = kTwoPi * (float)i / (float)segs;
    float ca = fcos(a), sa = fsin(a);
    Vec3 n = normalize(Vec3(ca / rx, 0.f, sa / rz));
    float u = kTwoPi * 0.5f * (rx + rz) * (float)i / (float)segs;
    bot[i] = emit(base + Vec3(rx * ca, 0.f, rz * sa), n, u, 0.f);
    top[i] = emit(base + Vec3(rx * ca, h, rz * sa), n, u, h);
  }
  for (int i = 0; i < segs; i++) {
    triIdx(bot[i], top[i + 1], bot[i + 1]);
    triIdx(bot[i], top[i], top[i + 1]);
  }
  auto cap = [&](float y, bool up) {
    Vec3 n(0, up ? 1.f : -1.f, 0);
    u32 ic = emit(base + Vec3(0, y, 0), n, 0, 0);
    std::vector<u32> ring(segs);
    for (int i = 0; i < segs; i++) {
      float a = kTwoPi * (float)i / (float)segs;
      ring[i] = emit(base + Vec3(rx * fcos(a), y, rz * fsin(a)), n, rx * fcos(a), rz * fsin(a));
    }
    for (int i = 0; i < segs; i++) {
      if (up) triIdx(ic, ring[(i + 1) % segs], ring[i]);
      else triIdx(ic, ring[i], ring[(i + 1) % segs]);
    }
  };
  if (capTop) cap(h, true);
  if (capBottom) cap(0.f, false);
}

void MeshBuilder::ellipsoid(Vec3 c, Vec3 r, int segs, int rings, float topClip, float bottomClip) {
  float th0 = facos(clampf(topClip, -1.f, 1.f)), th1 = facos(clampf(bottomClip, -1.f, 1.f));
  std::vector<std::vector<u32>> grid(rings + 1, std::vector<u32>(segs + 1));
  for (int j = 0; j <= rings; j++) {
    float th = lerpf(th0, th1, (float)j / (float)rings);
    float st = fsin(th), ct = fcos(th);
    for (int i = 0; i <= segs; i++) {
      float a = kTwoPi * (float)i / (float)segs;
      Vec3 d(st * fcos(a), ct, st * fsin(a));
      Vec3 p = c + Vec3(d.x * r.x, d.y * r.y, d.z * r.z);
      Vec3 n = normalize(Vec3(d.x / r.x, d.y / r.y, d.z / r.z));
      grid[j][i] = emit(p, n, kTwoPi * r.x * (float)i / (float)segs * st, th * r.y);
    }
  }
  for (int j = 0; j < rings; j++)
    for (int i = 0; i < segs; i++) {
      u32 p00 = grid[j][i], p01 = grid[j][i + 1], p10 = grid[j + 1][i], p11 = grid[j + 1][i + 1];
      triIdx(p10, p01, p11);
      triIdx(p10, p00, p01);
    }
}

void MeshBuilder::sphere(Vec3 c, float r, int segs, int rings) { ellipsoid(c, Vec3(r, r, r), segs, rings); }

void MeshBuilder::lathe(const std::vector<Vec2>& prof, int segs, bool smooth) {
  const int n = (int)prof.size();
  if (n < 2) return;
  std::vector<Vec2> segN(n - 1);
  for (int i = 0; i < n - 1; i++) {
    float dr = prof[i + 1].x - prof[i].x, dy = prof[i + 1].y - prof[i].y;
    float l = std::sqrt(dr * dr + dy * dy) + 1e-9f;
    segN[i] = Vec2(dy / l, -dr / l);
  }
  std::vector<std::vector<u32>> grid(n, std::vector<u32>(segs + 1));
  float arc = 0.f;
  for (int j = 0; j < n; j++) {
    Vec2 nn;
    if (smooth) {
      Vec2 a = segN[std::max(j - 1, 0)], b = segN[std::min(j, n - 2)];
      nn = Vec2(a.x + b.x, a.y + b.y);
    } else {
      nn = segN[std::min(j, n - 2)];
    }
    float nl = std::sqrt(nn.x * nn.x + nn.y * nn.y) + 1e-9f;
    nn = Vec2(nn.x / nl, nn.y / nl);
    if (j > 0) {
      float dr = prof[j].x - prof[j - 1].x, dy = prof[j].y - prof[j - 1].y;
      arc += std::sqrt(dr * dr + dy * dy);
    }
    for (int i = 0; i <= segs; i++) {
      float a = kTwoPi * (float)i / (float)segs;
      float ca = fcos(a), sa = fsin(a);
      Vec3 p(prof[j].x * ca, prof[j].y, prof[j].x * sa);
      Vec3 nr(nn.x * ca, nn.y, nn.x * sa);
      grid[j][i] = emit(p, nr, kTwoPi * std::max(prof[j].x, 0.01f) * (float)i / (float)segs, arc);
    }
  }
  for (int j = 0; j < n - 1; j++)
    for (int i = 0; i < segs; i++) {
      u32 b0 = grid[j][i], b1 = grid[j][i + 1], t0 = grid[j + 1][i], t1 = grid[j + 1][i + 1];
      if (prof[j].x < 1e-6f) {
        triIdx(b0, t0, t1);  // pole at the bottom: single triangle
      } else if (prof[j + 1].x < 1e-6f) {
        triIdx(b0, t1, b1);
      } else {
        triIdx(b0, t1, b1);
        triIdx(b0, t0, t1);
      }
    }
}

void MeshBuilder::capsule(Vec3 a, Vec3 b, float ra, float rb, int segs, int rings, bool capA, bool capB) {
  Vec3 d = b - a;
  float L = length(d);
  if (L < 1e-5f) {
    sphere(a, std::max(ra, rb), segs, rings * 2);
    return;
  }
  Quat q = qlookRotation(d / L, std::abs(d.y / L) > 0.98f ? Vec3(1, 0, 0) : Vec3(0, 1, 0));
  Quat full = q * qX(kHalfPi);  // qlookRotation maps +Z to the axis; qX(90 deg) maps the lathe axis +Y to +Z
  std::vector<Vec2> prof;
  if (capA)
    for (int k = 0; k <= rings; k++) {
      float phi = kHalfPi * (float)k / (float)rings;
      prof.push_back(Vec2(ra * fsin(phi), -ra * fcos(phi)));
    }
  else prof.push_back(Vec2(ra, 0.f));
  prof.push_back(Vec2(rb, L));
  if (capB)
    for (int k = 1; k <= rings; k++) {
      float phi = kHalfPi * (float)k / (float)rings;
      prof.push_back(Vec2(rb * fcos(phi), L + rb * fsin(phi)));
    }
  push(mat34FromQTS(full, a, 1.f));
  lathe(prof, segs, true);
  pop();
}

void MeshBuilder::prism(const std::vector<Vec2>& fp, float y0, float y1, bool top, bool bottom) {
  const int n = (int)fp.size();
  if (n < 3) return;
  Vec3 cen(0, 0, 0);
  for (auto& p : fp) cen += Vec3(p.x, 0, p.y);
  cen = cen / (float)n;
  for (int i = 0; i < n; i++) {
    Vec2 p = fp[i], q = fp[(i + 1) % n];
    Vec3 a(p.x, y0, p.y), b(q.x, y0, q.y), c(q.x, y1, q.y), d(p.x, y1, p.y);
    Vec3 nrm = cross(b - a, c - a);
    Vec3 mid = (a + c) * 0.5f;
    Vec3 outward = Vec3(mid.x - cen.x, 0, mid.z - cen.z);
    if (dot(nrm, outward) < 0.f) quad(b, a, d, c);
    else quad(a, b, c, d);
  }
  auto cap = [&](float y, bool up) {
    Vec3 n3(0, up ? 1.f : -1.f, 0);
    u32 ic = emit(Vec3(cen.x, y, cen.z), n3, cen.x, cen.z);
    std::vector<u32> ring(n);
    for (int i = 0; i < n; i++) ring[i] = emit(Vec3(fp[i].x, y, fp[i].y), n3, fp[i].x, fp[i].y);
    for (int i = 0; i < n; i++) {
      u32 a = ring[i], b = ring[(i + 1) % n];
      Vec3 pa(fp[i].x, y, fp[i].y), pb(fp[(i + 1) % n].x, y, fp[(i + 1) % n].y);
      Vec3 gn = cross(pa - Vec3(cen.x, y, cen.z), pb - Vec3(cen.x, y, cen.z));
      bool ccwUp = gn.y > 0.f;
      if (ccwUp == up) triIdx(ic, a, b);
      else triIdx(ic, b, a);
    }
  };
  if (top) cap(y1, true);
  if (bottom) cap(y0, false);
}

void MeshBuilder::taperedBox(Vec3 c, Vec3 hb, Vec3 ht) {
  Vec3 b[4] = {{c.x - hb.x, c.y - hb.y, c.z - hb.z}, {c.x + hb.x, c.y - hb.y, c.z - hb.z}, {c.x + hb.x, c.y - hb.y, c.z + hb.z}, {c.x - hb.x, c.y - hb.y, c.z + hb.z}};
  Vec3 t[4] = {{c.x - ht.x, c.y + hb.y, c.z - ht.z}, {c.x + ht.x, c.y + hb.y, c.z - ht.z}, {c.x + ht.x, c.y + hb.y, c.z + ht.z}, {c.x - ht.x, c.y + hb.y, c.z + ht.z}};
  // use ht.y as the top half height offset
  for (int i = 0; i < 4; i++) t[i].y = c.y + ht.y;
  for (int i = 0; i < 4; i++) {
    int j = (i + 1) % 4;
    Vec3 a = b[i], bb = b[j], cc = t[j], d = t[i];
    Vec3 nrm = cross(bb - a, cc - a);
    Vec3 mid = (a + cc) * 0.5f - c;
    if (dot(nrm, Vec3(mid.x, 0, mid.z)) < 0.f) quad(bb, a, d, cc);
    else quad(a, bb, cc, d);
  }
  quad(t[3], t[2], t[1], t[0]);  // top (+Y)
  quad(b[0], b[1], b[2], b[3]);  // bottom (-Y)
}

AABB MeshBuilder::bounds() const {
  AABB b;
  for (auto& v : verts) b.expand(v.p);
  return b;
}

void MeshBuilder::append(const MeshBuilder& o) {
  u32 base = (u32)verts.size();
  verts.insert(verts.end(), o.verts.begin(), o.verts.end());
  for (u32 i : o.idx) idx.push_back(base + i);
}

void MeshBuilder::append(const MeshBuilder& o, const Mat34& m) {
  u32 base = (u32)verts.size();
  const bool fl = det3(m) < 0.f;
  const Mat34 nm = normalMatrix(m);
  for (const GVert& v : o.verts) {
    GVert g = v;
    g.p = transformPoint(m, v.p);
    g.n = normalize(transformDir(nm, v.n));
    verts.push_back(g);
  }
  for (size_t i = 0; i + 2 < o.idx.size(); i += 3) {
    idx.push_back(base + o.idx[i]);
    idx.push_back(base + o.idx[fl ? i + 2 : i + 1]);
    idx.push_back(base + o.idx[fl ? i + 1 : i + 2]);
  }
}

void MeshBuilder::mirrorX(size_t vFrom, size_t iFrom, const u8* boneMap) {
  size_t vEnd = verts.size(), iEnd = idx.size();
  u32 base = (u32)vEnd;
  for (size_t i = vFrom; i < vEnd; i++) {
    GVert g = verts[i];
    g.p.x = -g.p.x;
    g.n.x = -g.n.x;
    if (boneMap)
      for (int k = 0; k < 4; k++) g.bone[k] = boneMap[g.bone[k]];
    verts.push_back(g);
  }
  for (size_t i = iFrom; i + 2 < iEnd; i += 3) {
    idx.push_back(base + (idx[i] - (u32)vFrom));
    idx.push_back(base + (idx[i + 2] - (u32)vFrom));
    idx.push_back(base + (idx[i + 1] - (u32)vFrom));
  }
}

void MeshBuilder::appendToSkin(SkinMeshData& out) const {
  u32 base = (u32)out.verts.size();
  out.verts.reserve(out.verts.size() + verts.size());
  for (const GVert& g : verts) {
    SkinVertex v;
    v.px = g.p.x;
    v.py = g.p.y;
    v.pz = g.p.z;
    v.nx = snorm8(g.n.x);
    v.ny = snorm8(g.n.y);
    v.nz = snorm8(g.n.z);
    v.nw = 0;
    v.r = g.r;
    v.g = g.g;
    v.b = g.b;
    v.emis = g.emis;
    for (int k = 0; k < 4; k++) {
      v.bone[k] = g.bone[k];
      v.weight[k] = g.weight[k];
    }
    v.slot = g.slot;
    v.ao = g.ao;
    v.rough = g.rough;
    v.extra = g.extra;
    out.verts.push_back(v);
  }
  out.indices.reserve(out.indices.size() + idx.size());
  for (u32 i : idx) out.indices.push_back(base + i);
}

u32 MeshBuilder::appendToStatic(StaticSceneData& out) const {
  u32 base = (u32)out.verts.size();
  u32 first = (u32)out.indices.size();
  out.verts.reserve(out.verts.size() + verts.size());
  for (const GVert& g : verts) {
    StaticVertex v;
    v.px = g.p.x;
    v.py = g.p.y;
    v.pz = g.p.z;
    v.nx = snorm8(g.n.x);
    v.ny = snorm8(g.n.y);
    v.nz = snorm8(g.n.z);
    v.nw = 0;
    v.u = g.u;
    v.v = g.v;
    v.r = g.r;
    v.g = g.g;
    v.b = g.b;
    v.ao = g.ao;
    v.mat = g.mat;
    v.rough = g.rough;
    v.emis = g.emis;
    v.extra = g.extra;
    out.verts.push_back(v);
  }
  out.indices.reserve(out.indices.size() + idx.size());
  for (u32 i : idx) out.indices.push_back(base + i);
  return first;
}

}  // namespace ob
