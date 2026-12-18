// Outbreak Bench - renderer per-frame work: cascades, visibility, light binning, uploads and command recording.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/fsutil.h"
#include "gfx/renderer.h"
#include "gfx/renderer_impl.h"

namespace ob {

using Impl = Renderer::Impl;

namespace {

constexpr float kClusterFar = 260.f;

inline void pushPc(VkCommandBuffer cb, VkPipelineLayout l, const void* data, u32 bytes) {
  vkCmdPushConstants(cb, l, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, bytes, data);
}

inline void setViewport(VkCommandBuffer cb, u32 w, u32 h) {
  VkViewport vp{0.f, 0.f, (float)w, (float)h, 0.f, 1.f};
  VkRect2D sc{{0, 0}, {w, h}};
  vkCmdSetViewport(cb, 0, 1, &vp);
  vkCmdSetScissor(cb, 0, 1, &sc);
}

inline void beginPass(VkCommandBuffer cb, VkRenderPass rp, VkFramebuffer fb, u32 w, u32 h, const VkClearValue* clears, u32 nClears) {
  VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  bi.renderPass = rp;
  bi.framebuffer = fb;
  bi.renderArea = {{0, 0}, {w, h}};
  bi.clearValueCount = nClears;
  bi.pClearValues = clears;
  vkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
}

// ---------------------------------------------------------------------------------------------------------------------
// cascaded shadow maps (sphere fitted, texel snapped)
void buildCascades(Impl& I, const RenderConfig& cfg, const FrameData& f, float aspect) {
  Vec3 L = normalize(f.env.sunDir);
  const float halfH = fsin(f.cam.fovY * 0.5f) / fcos(f.cam.fovY * 0.5f);
  const float halfW = halfH * aspect;
  const float e2 = halfW * halfW + halfH * halfH;
  const float near0 = maxf(f.cam.nearZ, 1.0f);
  const float farZ = cfg.shadowFar;
  float splits[kShadowCascades + 1];
  splits[0] = near0;
  for (u32 i = 1; i <= kShadowCascades; i++) {
    float u = (float)i / (float)kShadowCascades;
    float lg = near0 * std::pow(farZ / near0, u);
    float un = near0 + (farZ - near0) * u;
    splits[i] = lerpf(un, lg, 0.78f);
  }
  Vec3 fwd = normalize(f.cam.forward);
  const Vec3 lf = -L;
  const Vec3 upRef = absf(L.y) > 0.98f ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
  const Vec3 lr = normalize(cross(lf, upRef));
  const Vec3 lu = cross(lr, lf);
  for (u32 c = 0; c < kShadowCascades; c++) {
    float zn = splits[c], zf = splits[c + 1];
    float cc = (zf + zn) * (1.f + e2) * 0.5f;
    if (cc > zf) cc = zf;
    float r = fsqrt((zf - cc) * (zf - cc) + zf * zf * e2);
    r = std::ceil(r * 16.f) / 16.f;
    Vec3 center = f.cam.pos + fwd * cc;
    float texel = 2.f * r / (float)cfg.shadowSize;
    float cx = dot(center, lr), cy = dot(center, lu);
    center += lr * (std::floor(cx / texel) * texel - cx) + lu * (std::floor(cy / texel) * texel - cy);
    float back = 220.f + r;
    Vec3 eye = center + L * back;
    Mat4 lv = mat4LookAt(eye, center, lu);
    Mat4 lp = mat4Ortho(-r, r, -r, r, 0.f, back + r + 30.f);
    Cascade& cs = I.cascades[c];
    cs.viewProj = mul(lp, lv);
    cs.frustum = Frustum::fromViewProj(cs.viewProj);
    cs.splitEnd = zf;
    cs.radius = r;
    I.cascadeSplitsView[c] = zf;
  }
  I.cascadeSplitsView[3] = (float)kShadowCascades;
}

// ---------------------------------------------------------------------------------------------------------------------
// visibility lists: per pass counting sort by (mesh, lod)
void buildPass(const std::vector<MeshEntry>& meshes, const RenderConfig& cfg, const FrameData& f, Slot& s, u32 pass, const Frustum& fr, float texelWorld,
               float pxScale, float lodScale, u8* arena) {
  PassLists& L = s.lists[pass];
  L.order.clear();
  L.lodOf.clear();
  L.runs.clear();
  L.triangles = 0;
  const u32 n = std::min(f.instanceCount, cfg.maxInstances);
  std::vector<u32> vis;
  std::vector<u8> lods;
  vis.reserve(n);
  lods.reserve(n);
  const Vec3 cam = f.cam.pos;
  for (u32 i = 0; i < n; i++) {
    const DrawInstance& d = f.instances[i];
    if (pass > 0 && !d.castShadow) continue;
    if (d.mesh >= meshes.size()) continue;
    if (!fr.sphere(d.center, d.radius)) continue;
    Vec3 dv = d.center - cam;
    float dist = length(dv);
    if (pass == 0) {
      if (d.radius / maxf(dist, 0.1f) * pxScale < 0.45f) continue;
    } else if (d.radius * 2.f < texelWorld * 1.5f) {
      continue;
    }
    const MeshEntry& m = meshes[d.mesh];
    float dd = maxf(dist - d.radius, 0.f) * lodScale;
    u32 lod = dd < m.lodDist[0] ? 0 : (dd < m.lodDist[1] ? 1 : 2);
    if (pass >= 2) lod++;
    lod = std::min(lod, m.lodCount - 1);
    vis.push_back(i);
    lods.push_back((u8)lod);
  }
  const u32 keyCount = (u32)meshes.size() * 3 + 1;
  std::vector<u32> start(keyCount + 1, 0);
  for (size_t k = 0; k < vis.size(); k++) start[f.instances[vis[k]].mesh * 3 + lods[k] + 1]++;
  for (u32 k = 0; k < keyCount; k++) start[k + 1] += start[k];
  L.order.resize(vis.size());
  L.lodOf.resize(vis.size());
  std::vector<u32> cursor(start.begin(), start.end() - 1);
  for (size_t k = 0; k < vis.size(); k++) {
    u32 key = f.instances[vis[k]].mesh * 3 + lods[k];
    u32 pos = cursor[key]++;
    L.order[pos] = vis[k];
    L.lodOf[pos] = lods[k];
  }
  L.count = (u32)vis.size();
  InstanceGPU* dst = (InstanceGPU*)(arena + s.arenaOffInst[pass]);
  u32 k = 0;
  while (k < L.count) {
    const DrawInstance& d0 = f.instances[L.order[k]];
    u32 lod = L.lodOf[k];
    u32 j = k + 1;
    while (j < L.count && f.instances[L.order[j]].mesh == d0.mesh && L.lodOf[j] == lod) j++;
    L.runs.push_back({d0.mesh, lod, k, j - k});
    L.triangles += (u64)(j - k) * (meshes[d0.mesh].lod[lod].indexCount / 3);
    k = j;
  }
  for (u32 q = 0; q < L.count; q++) dst[q] = f.instances[L.order[q]].gpu;
}

void buildChunks(const Impl& I, Slot& s, u32 pass, const Frustum& fr, Vec3 cam, float detailDist) {
  std::vector<ChunkDraw>& out = s.chunkDraws[pass];
  out.clear();
  for (const StaticChunk& c : I.chunks) {
    AABB b;
    b.mn = c.mn;
    b.mx = c.mx;
    if (!fr.aabb(b)) continue;
    float dx = maxf(maxf(c.mn.x - cam.x, cam.x - c.mx.x), 0.f), dy = maxf(maxf(c.mn.y - cam.y, cam.y - c.mx.y), 0.f),
          dz = maxf(maxf(c.mn.z - cam.z, cam.z - c.mx.z), 0.f);
    float dist = fsqrt(dx * dx + dy * dy + dz * dz);
    u32 cnt = c.baseCount + ((detailDist > 0 && dist < detailDist) ? c.detailCount : 0);
    if (cnt) out.push_back({c.firstIndex, cnt});
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// clustered light binning (CPU, parallel over cluster rows)
bool tangentBounds(float c, float z, float r, float* lo, float* hi) {
  float dsq = c * c + z * z, rr = r * r;
  if (dsq <= rr * 1.0001f || z <= r) return false;
  float t = fsqrt(dsq - rr);
  float xa = c * t - z * r, za = z * t + c * r;
  float xb = c * t + z * r, zb = z * t - c * r;
  if (za <= 1e-4f || zb <= 1e-4f) return false;
  float a = xa / za, b = xb / zb;
  *lo = minf(a, b);
  *hi = maxf(a, b);
  return true;
}

void binLights(Impl& I, const RenderConfig& cfg, const FrameData& f, Slot& s, const Mat4& view, const Mat4& proj) {
  const u32 n = std::min(f.lightCount, kMaxLights);
  if (n) std::memcpy(s.lights.mapped, f.lights, (size_t)n * sizeof(LightGPU));
  const u32 gx = I.gx, gy = I.gy, gz = I.gz;
  const float nearZ = maxf(f.cam.nearZ, 0.05f), farZ = kClusterFar;
  const float A = (float)gz / std::log2(farZ / nearZ);
  const float B = -std::log2(nearZ) * A;
  const float fx = proj.m[0], fyS = proj.m[5];
  const float W = (float)I.W, H = (float)I.H;
  auto sliceOf = [&](float d) { return clampi((int)std::floor(std::log2(maxf(d, nearZ)) * A + B), 0, (int)gz - 1); };

  I.lightViews.resize(n);
  for (u32 z = 0; z < gz; z++) I.zLights[z].clear();
  jobs().parallelFor(n, 64, [&](u32 b, u32 e, u32) {
    for (u32 i = b; i < e; i++) {
      const LightGPU& l = f.lights[i];
      Impl::LightView& v = I.lightViews[i];
      Vec3 pv = transformPoint(view, Vec3(l.pos[0], l.pos[1], l.pos[2]));
      float d = -pv.z, r = l.radius;
      v.x = pv.x;
      v.y = pv.y;
      v.z = d;
      v.r = r;
      v.valid = false;
      if (d + r < nearZ || r <= 0.f) continue;
      float zmin = maxf(d - r, nearZ);
      if (zmin >= farZ) {
        v.z0 = v.z1 = (int)gz - 1;
      } else {
        v.z0 = sliceOf(zmin);
        v.z1 = sliceOf(minf(d + r, farZ));
      }
      v.tx0 = 0;
      v.tx1 = (int)gx - 1;
      v.ty0 = 0;
      v.ty1 = (int)gy - 1;
      float lo, hi;
      if (tangentBounds(pv.x, d, r, &lo, &hi)) {
        float p0 = (fx * lo * 0.5f + 0.5f) * W, p1 = (fx * hi * 0.5f + 0.5f) * W;
        if (p1 < 0.f || p0 > W) continue;
        v.tx0 = clampi((int)std::floor(p0 / (float)kClusterTile), 0, (int)gx - 1);
        v.tx1 = clampi((int)std::floor(p1 / (float)kClusterTile), 0, (int)gx - 1);
      }
      if (tangentBounds(pv.y, d, r, &lo, &hi)) {
        float p0 = (fyS * lo * 0.5f + 0.5f) * H, p1 = (fyS * hi * 0.5f + 0.5f) * H;
        if (p0 > p1) std::swap(p0, p1);
        if (p1 < 0.f || p0 > H) continue;
        v.ty0 = clampi((int)std::floor(p0 / (float)kClusterTile), 0, (int)gy - 1);
        v.ty1 = clampi((int)std::floor(p1 / (float)kClusterTile), 0, (int)gy - 1);
      }
      v.valid = true;
    }
  });
  u32 active = 0;
  for (u32 i = 0; i < n; i++) {
    const Impl::LightView& v = I.lightViews[i];
    if (!v.valid) continue;
    active++;
    for (int z = v.z0; z <= v.z1; z++) I.zLights[z].push_back(i);
  }
  I.stats_activeLights = active;

  const size_t total = (size_t)gx * gy * gz * 33;
  if (s.clusterCpu.size() != total) s.clusterCpu.assign(total, 0);
  u32* cpu = s.clusterCpu.data();
  const u32 rows = gz * gy;
  jobs().parallelFor(rows, std::max(1u, rows / (u32)(jobs().activeThreads() * 4)), [&](u32 b, u32 e, u32) {
    for (u32 row = b; row < e; row++) {
      const u32 tz = row / gy, ty = row % gy;
      const float dN = nearZ * std::exp2((float)tz / A), dF = nearZ * std::exp2((float)(tz + 1) / A);
      // per tile boxes of this row (view space, x right, y up, d forward)
      for (u32 tx = 0; tx < gx; tx++) cpu[((size_t)row * gx + tx) * 33] = 0;
      if (I.zLights[tz].empty()) continue;
      const float ny0 = ((float)(ty * kClusterTile) / H) * 2.f - 1.f;
      const float ny1 = ((float)std::min((ty + 1) * kClusterTile, I.H) / H) * 2.f - 1.f;
      for (u32 li : I.zLights[tz]) {
        const Impl::LightView& v = I.lightViews[li];
        if ((int)ty < v.ty0 || (int)ty > v.ty1) continue;
        for (int tx = v.tx0; tx <= v.tx1; tx++) {
          const float nx0 = ((float)(tx * kClusterTile) / W) * 2.f - 1.f;
          const float nx1 = ((float)std::min((u32)(tx + 1) * kClusterTile, I.W) / W) * 2.f - 1.f;
          float mnx = 1e30f, mxx = -1e30f, mny = 1e30f, mxy = -1e30f;
          const float ds[2] = {dN, dF};
          const float nxs[2] = {nx0, nx1}, nys[2] = {ny0, ny1};
          for (int a = 0; a < 2; a++)
            for (int bb = 0; bb < 2; bb++) {
              float x = nxs[bb] * ds[a] / fx;
              float y = nys[bb] * ds[a] / fyS;
              mnx = minf(mnx, x);
              mxx = maxf(mxx, x);
              mny = minf(mny, y);
              mxy = maxf(mxy, y);
            }
          float dx = maxf(maxf(mnx - v.x, v.x - mxx), 0.f), dy = maxf(maxf(mny - v.y, v.y - mxy), 0.f), dz = maxf(maxf(dN - v.z, v.z - dF), 0.f);
          if (dx * dx + dy * dy + dz * dz > v.r * v.r) continue;
          u32* c = cpu + ((size_t)row * gx + (u32)tx) * 33;
          u32 cnt = c[0];
          if (cnt < kClusterCap) {
            c[1 + cnt] = li;
            c[0] = cnt + 1;
          }
        }
      }
    }
  });
  std::memcpy(s.cluster.mapped, cpu, total * sizeof(u32));
  (void)cfg;
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
void Renderer::requestScreenshot(const std::string& path, bool presentTarget) {
  ShotRequest r;
  r.path = path;
  r.presentTarget = presentTarget;
  impl_->shots.push_back(r);
}

bool writePng(const char* path, const u8* pixels, u32 w, u32 h, u32 channels) {
#if defined(OB_WINDOWS)
  FILE* fp = _wfopen(pathFromUtf8(path).c_str(), L"wb");
#else
  FILE* fp = std::fopen(path, "wb");
#endif
  if (!fp) return false;
  static u32 crcTable[256];
  static bool init = false;
  if (!init) {
    for (u32 n = 0; n < 256; n++) {
      u32 c = n;
      for (int k = 0; k < 8; k++) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
      crcTable[n] = c;
    }
    init = true;
  }
  auto crcUpdate = [&](u32 crc, const u8* d, size_t n) {
    for (size_t i = 0; i < n; i++) crc = crcTable[(crc ^ d[i]) & 255] ^ (crc >> 8);
    return crc;
  };
  auto put32 = [](u8* p, u32 v) {
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
  };
  auto chunk = [&](const char* type, const std::vector<u8>& data) {
    u8 hdr[8];
    put32(hdr, (u32)data.size());
    std::memcpy(hdr + 4, type, 4);
    std::fwrite(hdr, 1, 8, fp);
    if (!data.empty()) std::fwrite(data.data(), 1, data.size(), fp);
    u32 crc = crcUpdate(0xffffffffu, (const u8*)type, 4);
    crc = crcUpdate(crc, data.data(), data.size()) ^ 0xffffffffu;
    u8 tail[4];
    put32(tail, crc);
    std::fwrite(tail, 1, 4, fp);
  };
  const u8 sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  std::fwrite(sig, 1, 8, fp);
  std::vector<u8> ihdr(13);
  put32(ihdr.data(), w);
  put32(ihdr.data() + 4, h);
  ihdr[8] = 8;
  ihdr[9] = channels == 4 ? 6 : (channels == 3 ? 2 : 0);
  ihdr[10] = ihdr[11] = ihdr[12] = 0;
  chunk("IHDR", ihdr);
  // raw scanlines (filter 0) wrapped into stored deflate blocks
  const size_t row = (size_t)w * channels + 1;
  std::vector<u8> raw(row * h);
  for (u32 y = 0; y < h; y++) {
    raw[y * row] = 0;
    std::memcpy(&raw[y * row + 1], pixels + (size_t)y * w * channels, (size_t)w * channels);
  }
  std::vector<u8> z;
  z.push_back(0x78);
  z.push_back(0x01);
  size_t pos = 0;
  u32 a = 1, b = 0;
  for (size_t i = 0; i < raw.size(); i++) {
    a = (a + raw[i]) % 65521u;
    b = (b + a) % 65521u;
  }
  while (pos < raw.size() || raw.empty()) {
    size_t n = std::min<size_t>(65535, raw.size() - pos);
    bool last = pos + n >= raw.size();
    z.push_back(last ? 1 : 0);
    z.push_back((u8)(n & 255));
    z.push_back((u8)(n >> 8));
    z.push_back((u8)(~n & 255));
    z.push_back((u8)((~n >> 8) & 255));
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    pos += n;
    if (last) break;
  }
  u8 ad[4];
  put32(ad, (b << 16) | a);
  z.insert(z.end(), ad, ad + 4);
  chunk("IDAT", z);
  chunk("IEND", {});
  std::fclose(fp);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
void Renderer::renderFrame(const FrameData& f) {
  Impl& I = *impl_;
  VkDevice dev = I.dev;
  if (!I.texturesReady) finishResources();
  const double tStart = nowSeconds();
  Slot& s = I.slots[I.frameCounter % kFramesInFlight];

  // ---- wait for the previous use of this slot, read back its timestamps -----------------------------------------
  VK_CHECK(vkWaitForFences(dev, 1, &s.fence, VK_TRUE, ~0ull));
  if (s.submitted && s.timestampsWritten && tsPeriodMs_ > 0) {
    u64 t[5] = {};
    VkResult r = vkGetQueryPoolResults(dev, s.queries, 0, 5, sizeof(t), t, sizeof(u64), VK_QUERY_RESULT_64_BIT);
    if (r == VK_SUCCESS) {
      auto ms = [&](u64 a, u64 b) { return b >= a ? (double)(b - a) * tsPeriodMs_ : 0.0; };
      stats_.gpuShadowMs = ms(t[0], t[1]);
      stats_.gpuMainMs = ms(t[1], t[2]);
      stats_.gpuPostMs = ms(t[2], t[3]);
      stats_.gpuPresentMs = s.presentRecorded ? ms(t[3], t[4]) : 0.0;
      stats_.gpuTotalMs = ms(t[0], t[3]);
      stats_.gpuValid = true;
    }
  }
  VK_CHECK(vkResetFences(dev, 1, &s.fence));

  if (I.needResize && I.windowAttached) {
    resizeWindow(I.windowW, I.windowH);
    I.needResize = false;
  }

  // ---- CPU preparation -----------------------------------------------------------------------------------------------
  const float aspect = (float)I.W / (float)I.H;
  const bool shadowsOn = cfg_.shadows && f.env.shadowStrength > 0.001f;
  Vec3 fwd = normalize(f.cam.forward);
  Mat4 view = mat4LookAt(f.cam.pos, f.cam.pos + fwd, f.cam.up);
  Mat4 proj = mat4PerspRevInf(f.cam.fovY, aspect, f.cam.nearZ);
  Mat4 vp = mul(proj, view);
  if (shadowsOn) buildCascades(I, cfg_, f, aspect);

  // frame uniforms
  {
    FrameUBO u;
    std::memset(&u, 0, sizeof(u));
    std::memcpy(u.view, view.m, 64);
    std::memcpy(u.proj, proj.m, 64);
    std::memcpy(u.viewProj, vp.m, 64);
    Mat4 prev = (I.havePrev && !f.cut) ? I.prevViewProj : vp;
    std::memcpy(u.prevViewProj, prev.m, 64);
    Mat4 inv = mat4Inverse(vp);
    std::memcpy(u.invViewProj, inv.m, 64);
    for (u32 c = 0; c < kShadowCascades; c++) std::memcpy(u.cascadeVP[c], I.cascades[c].viewProj.m, 64);
    for (int i = 0; i < 4; i++) u.cascadeSplits[i] = I.cascadeSplitsView[i];
    if (!shadowsOn) u.cascadeSplits[3] = 0.f;
    const Environment& e = f.env;
    auto v4 = [](float* d, Vec3 v, float w) {
      d[0] = v.x;
      d[1] = v.y;
      d[2] = v.z;
      d[3] = w;
    };
    v4(u.camPos, f.cam.pos, f.time);
    v4(u.sunDir, normalize(e.sunDir), shadowsOn ? e.shadowStrength : 0.f);
    v4(u.sunColor, e.sunColor, e.night);
    v4(u.skyZenith, e.skyZenith, e.stars);
    v4(u.skyHorizon, e.skyHorizon, e.sunDisc);
    v4(u.ambientSky, e.ambientSky, e.ambientScale);
    v4(u.ambientGround, e.ambientGround, 0.f);
    v4(u.fogColor, e.fogColor, e.fogDensity);
    u.fogParams[0] = e.fogHeightFalloff;
    u.fogParams[1] = e.fogBaseHeight;
    u.fogParams[2] = e.fogAniso;
    u.fogParams[3] = e.fogStart;
    u.screen[0] = (float)I.W;
    u.screen[1] = (float)I.H;
    u.screen[2] = 1.f / (float)I.W;
    u.screen[3] = 1.f / (float)I.H;
    u.cluster[0] = (float)I.gx;
    u.cluster[1] = (float)I.gy;
    u.cluster[2] = (float)I.gz;
    u.cluster[3] = (float)std::min(f.lightCount, kMaxLights);
    const float nearZ = maxf(f.cam.nearZ, 0.05f);
    const float A = (float)I.gz / std::log2(kClusterFar / nearZ);
    u.clusterZ[0] = nearZ;
    u.clusterZ[1] = kClusterFar;
    u.clusterZ[2] = A;
    u.clusterZ[3] = -std::log2(nearZ) * A;
    u.weather[0] = e.wetness;
    u.weather[1] = e.rain;
    u.weather[2] = e.exposure;
    u.weather[3] = e.flash;
    const float texel0 = I.cascades[0].radius > 0 ? 2.f * I.cascades[0].radius / (float)cfg_.shadowSize : 0.02f;
    u.shadowParams[0] = 1.f / (float)cfg_.shadowSize;
    u.shadowParams[1] = 0.00025f;
    u.shadowParams[2] = texel0 * 1.6f;
    u.misc[0] = (float)(f.frame & 0xffff);
    std::memcpy(s.ubo.mapped, &u, sizeof(u));
    I.prevViewProj = vp;
    I.havePrev = true;
  }

  const double tCull0 = nowSeconds();
  // arena layout
  {
    u32 off = 0;
    for (u32 p = 0; p < 1 + kShadowCascades; p++) {
      s.arenaOffInst[p] = off;
      off += cfg_.maxInstances * (u32)sizeof(InstanceGPU);
    }
    s.arenaOffAlpha = off;
    off += cfg_.maxParticles * (u32)sizeof(ParticleGPU);
    s.arenaOffAdd = off;
    off += cfg_.maxParticles * (u32)sizeof(ParticleGPU);
    s.arenaOffLines = off;
    off += cfg_.maxLines * (u32)sizeof(LineGPU);
    s.arenaOffCones = off;
    off += cfg_.maxCones * (u32)sizeof(InstanceGPU);
    s.arenaOffUi = off;
  }
  const float pxScale = (float)I.H / (2.f * (fsin(f.cam.fovY * 0.5f) / fcos(f.cam.fovY * 0.5f)));
  const float lodScale = clampf(f.cam.fovY / 0.55f, 0.3f, 1.5f);
  Frustum mainFr = Frustum::fromViewProj(vp);
  {
    const u32 passes = shadowsOn ? 1 + kShadowCascades : 1;
    for (u32 p = passes; p < 1 + kShadowCascades; p++) {
      s.lists[p].count = 0;
      s.lists[p].runs.clear();
      s.lists[p].triangles = 0;
      s.chunkDraws[p].clear();
    }
    u8* arena = s.arena.mapped;
    jobs().parallelFor(passes, 1, [&](u32 b, u32 e, u32) {
      for (u32 p = b; p < e; p++) {
        if (p == 0) {
          buildPass(meshes_, cfg_, f, s, 0, mainFr, 0.f, pxScale, lodScale, arena);
          buildChunks(I, s, 0, mainFr, f.cam.pos, 150.f);
        } else {
          const Cascade& c = I.cascades[p - 1];
          float texel = 2.f * c.radius / (float)cfg_.shadowSize;
          buildPass(meshes_, cfg_, f, s, p, c.frustum, texel, pxScale, lodScale, arena);
          buildChunks(I, s, p, c.frustum, f.cam.pos, p == 1 ? 60.f : -1.f);
        }
      }
    });
  }
  const double tCull1 = nowSeconds();

  binLights(I, cfg_, f, s, view, proj);
  const double tBin1 = nowSeconds();

  // dynamic data -----------------------------------------------------------------------------------------------------------
  {
    u8* A = s.arena.mapped;
    const u32 nb = std::min(f.boneCount, cfg_.maxBones);
    if (nb && f.bones) std::memcpy(s.bones.mapped, f.bones, (size_t)nb * sizeof(Mat34));
    // alpha particles: back to front by quantised view depth
    s.nAlpha = std::min(f.partAlphaCount, cfg_.maxParticles);
    if (s.nAlpha) {
      const u32 n = s.nAlpha;
      I.sortKeys.resize(n);
      I.sortIdx.resize(n);
      I.sortScratch.resize(n);
      const Vec3 cp = f.cam.pos;
      const float invRange = 4095.f / 300.f;
      jobs().parallelFor(n, 2048, [&](u32 b, u32 e, u32) {
        for (u32 i = b; i < e; i++) {
          const ParticleGPU& p = f.partAlpha[i];
          float d = (p.x - cp.x) * fwd.x + (p.y - cp.y) * fwd.y + (p.z - cp.z) * fwd.z;
          int k = (int)(clampf(d, 0.f, 300.f) * invRange);
          I.sortKeys[i] = (u32)(4095 - k);  // far first
        }
      });
      u32 counts[4097] = {};
      for (u32 i = 0; i < n; i++) counts[I.sortKeys[i] + 1]++;
      for (u32 k = 0; k < 4096; k++) counts[k + 1] += counts[k];
      for (u32 i = 0; i < n; i++) I.sortScratch[counts[I.sortKeys[i]]++] = f.partAlpha[i];
      std::memcpy(A + s.arenaOffAlpha, I.sortScratch.data(), (size_t)n * sizeof(ParticleGPU));
    }
    s.nAdd = std::min(f.partAddCount, cfg_.maxParticles);
    if (s.nAdd) std::memcpy(A + s.arenaOffAdd, f.partAdd, (size_t)s.nAdd * sizeof(ParticleGPU));
    s.nLines = std::min(f.lineCount, cfg_.maxLines);
    if (s.nLines) std::memcpy(A + s.arenaOffLines, f.lines, (size_t)s.nLines * sizeof(LineGPU));
    s.nCones = std::min(f.coneCount, cfg_.maxCones);
    if (s.nCones) std::memcpy(A + s.arenaOffCones, f.cones, (size_t)s.nCones * sizeof(InstanceGPU));
    s.nUi = std::min(f.uiVertexCount, cfg_.maxUiVertices);
    if (s.nUi) std::memcpy(A + s.arenaOffUi, f.ui, (size_t)s.nUi * sizeof(UiVertex));
    s.rainCount = (u32)((float)cfg_.rainInstances * saturate(f.env.rain));
  }
  const double tUp1 = nowSeconds();

  // ---- swapchain image ------------------------------------------------------------------------------------------------
  int swapIndex = -1;
  if (I.windowAttached && gfx_->hasSwapchain()) {
    uint32_t idx = 0;
    VkResult r = vkAcquireNextImageKHR(dev, gfx_->swapchain(), 0, s.acquireSem, VK_NULL_HANDLE, &idx);
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) swapIndex = (int)idx;
    else if (r == VK_ERROR_OUT_OF_DATE_KHR) I.needResize = true;
  }
  const bool havePresent = !I.windowAttached || swapIndex >= 0;

  // ---- record -----------------------------------------------------------------------------------------------------------------
  VkCommandBuffer cb = s.cb;
  VK_CHECK(vkResetCommandBuffer(cb, 0));
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  VK_CHECK(vkBeginCommandBuffer(cb, &bi));
  vkCmdResetQueryPool(cb, s.queries, 0, kTimestampCount);
  vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, s.queries, 0);
  u32 drawCalls = 0;
  u64 trisMain = 0, trisShadow = 0;
  const VkDeviceSize arenaBase = 0;
  (void)arenaBase;

  auto bindScene = [&]() { vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pipeLayout, 0, 1, &s.scene, 0, nullptr); };
  auto bindPost = [&](VkDescriptorSet set) { vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pipeLayout, 1, 1, &set, 0, nullptr); };
  auto drawStaticChunks = [&](const std::vector<ChunkDraw>& list, u64* tris) {
    if (!I.haveStatic) return;
    VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(cb, 0, 1, &I.vbStatic.buffer, &zero);
    vkCmdBindIndexBuffer(cb, I.ibStatic.buffer, 0, VK_INDEX_TYPE_UINT32);
    for (const ChunkDraw& c : list) {
      vkCmdDrawIndexed(cb, c.count, 1, c.first, 0, 0);
      *tris += c.count / 3;
      drawCalls++;
    }
  };
  auto drawSkinRuns = [&](const PassLists& L, u32 pass, u64* tris) {
    if (!I.haveSkin || L.runs.empty()) return;
    VkBuffer bufs[2] = {I.vbSkin.buffer, s.arena.buffer};
    VkDeviceSize offs[2] = {0, s.arenaOffInst[pass]};
    vkCmdBindVertexBuffers(cb, 0, 2, bufs, offs);
    vkCmdBindIndexBuffer(cb, I.ibSkin.buffer, 0, VK_INDEX_TYPE_UINT32);
    for (const DrawRun& r : L.runs) {
      const MeshRange& mr = meshes_[r.mesh].lod[r.lod];
      vkCmdDrawIndexed(cb, mr.indexCount, r.count, mr.firstIndex, mr.vertexOffset, r.firstInstance);
      *tris += (u64)r.count * (mr.indexCount / 3);
      drawCalls++;
    }
  };

  // shadows
  if (!f.uiOnly && (shadowsOn || !s.shadowInit)) {
    for (u32 c = 0; c < kShadowCascades; c++) {
      VkClearValue cv;
      cv.depthStencil = {1.f, 0};
      beginPass(cb, I.rpShadow, s.fbShadow[c], cfg_.shadowSize, cfg_.shadowSize, &cv, 1);
      setViewport(cb, cfg_.shadowSize, cfg_.shadowSize);
      if (shadowsOn) {
        bindScene();
        vkCmdPushConstants(cb, I.pipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 64, I.cascades[c].viewProj.m);
        vkCmdSetDepthBias(cb, 2.0f, 0.f, 2.5f);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pShadowStatic);
        drawStaticChunks(s.chunkDraws[1 + c], &trisShadow);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pShadowSkinned);
        drawSkinRuns(s.lists[1 + c], 1 + c, &trisShadow);
      }
      vkCmdEndRenderPass(cb);
    }
    s.shadowInit = true;
  }
  vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s.queries, 1);

  // main
  if (!f.uiOnly) {
    VkClearValue cv[2];
    cv[0].color = {{0.f, 0.f, 0.f, 1.f}};
    cv[1].depthStencil = {0.f, 0};
    beginPass(cb, I.rpMain, s.fbMain, I.W, I.H, cv, 2);
    setViewport(cb, I.W, I.H);
    bindScene();
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pStatic);
    drawStaticChunks(s.chunkDraws[0], &trisMain);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pSkinned);
    drawSkinRuns(s.lists[0], 0, &trisMain);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pSky);
    vkCmdDraw(cb, 3, 1, 0, 0);
    drawCalls++;
    VkDeviceSize o;
    if (s.nCones && I.haveSkin) {
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pCone);
      VkBuffer bufs[2] = {I.vbCone.buffer, s.arena.buffer};
      VkDeviceSize offs[2] = {0, s.arenaOffCones};
      vkCmdBindVertexBuffers(cb, 0, 2, bufs, offs);
      vkCmdBindIndexBuffer(cb, I.ibCone.buffer, 0, VK_INDEX_TYPE_UINT32);
      vkCmdDrawIndexed(cb, I.coneIndexCount, s.nCones, 0, 0, 0);
      drawCalls++;
    }
    if (s.nAlpha) {
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pParticleAlpha);
      o = s.arenaOffAlpha;
      vkCmdBindVertexBuffers(cb, 0, 1, &s.arena.buffer, &o);
      vkCmdDraw(cb, 6, s.nAlpha, 0, 0);
      drawCalls++;
    }
    if (s.nLines) {
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pLines);
      float pc[4] = {1.f, 1.f, 0.f, 0.f};
      pushPc(cb, I.pipeLayout, pc, 16);
      o = s.arenaOffLines;
      vkCmdBindVertexBuffers(cb, 0, 1, &s.arena.buffer, &o);
      vkCmdDraw(cb, 6, s.nLines, 0, 0);
      drawCalls++;
    }
    if (s.rainCount) {
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pRain);
      float pc[4] = {0.32f, 16.f, 0.8f, 9.5f};
      pushPc(cb, I.pipeLayout, pc, 16);
      vkCmdDraw(cb, 6, s.rainCount, 0, 0);
      drawCalls++;
    }
    if (s.nAdd) {
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pParticleAdd);
      o = s.arenaOffAdd;
      vkCmdBindVertexBuffers(cb, 0, 1, &s.arena.buffer, &o);
      vkCmdDraw(cb, 6, s.nAdd, 0, 0);
      drawCalls++;
    }
    vkCmdEndRenderPass(cb);
  }
  vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s.queries, 2);

  // post chain
  if (!f.uiOnly) {
    float pc[16];
    auto draw3 = [&](VkPipeline p, VkDescriptorSet set) {
      vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
      bindPost(set);
      pushPc(cb, I.pipeLayout, pc, 64);
      vkCmdDraw(cb, 3, 1, 0, 0);
      drawCalls++;
    };
    const int N = I.bloomLevels;
    for (int l = 0; l < N; l++) {
      beginPass(cb, I.rpHdr, s.fbBloom[l], I.bloomW[l], I.bloomH[l], nullptr, 0);
      setViewport(cb, I.bloomW[l], I.bloomH[l]);
      std::memset(pc, 0, sizeof(pc));
      u32 sw = l == 0 ? I.W : I.bloomW[l - 1], sh = l == 0 ? I.H : I.bloomH[l - 1];
      pc[0] = 1.f / (float)sw;
      pc[1] = 1.f / (float)sh;
      pc[2] = f.post.bloomThreshold;
      pc[3] = f.post.bloomThreshold * 0.6f + 0.05f;
      pc[4] = l == 0 ? 1.f : 0.f;
      draw3(I.pBloomDown, s.setBloomDown[l]);
      vkCmdEndRenderPass(cb);
    }
    for (int l = N - 2; l >= 0; l--) {
      beginPass(cb, I.rpHdrLoad, s.fbBloom[l], I.bloomW[l], I.bloomH[l], nullptr, 0);
      setViewport(cb, I.bloomW[l], I.bloomH[l]);
      std::memset(pc, 0, sizeof(pc));
      pc[0] = 1.f / (float)I.bloomW[l + 1];
      pc[1] = 1.f / (float)I.bloomH[l + 1];
      pc[2] = 1.f;
      pc[3] = 0.62f;
      draw3(I.pBloomUp, s.setBloomUp[l]);
      vkCmdEndRenderPass(cb);
    }
    const bool dofOn = cfg_.dof && f.post.dofCoef > 0.001f;
    if (dofOn || !s.dofInit) {
      beginPass(cb, I.rpHdr, s.fbDof, I.dofW, I.dofH, nullptr, 0);
      setViewport(cb, I.dofW, I.dofH);
      std::memset(pc, 0, sizeof(pc));
      pc[0] = 1.f / (float)I.dofW;
      pc[1] = 1.f / (float)I.dofH;
      pc[8] = f.post.focusDist;
      pc[9] = dofOn ? f.post.dofCoef : 0.f;
      pc[10] = f.post.dofMax;
      draw3(I.pDof, s.setDof);
      vkCmdEndRenderPass(cb);
      s.dofInit = true;
    }
    // composite
    beginPass(cb, I.rpLdr, s.fbLdrA, I.W, I.H, nullptr, 0);
    setViewport(cb, I.W, I.H);
    std::memset(pc, 0, sizeof(pc));
    pc[0] = f.post.bloom;
    pc[1] = f.post.vignette;
    pc[2] = f.post.grain;
    pc[3] = f.post.chroma;
    pc[4] = f.post.contrast;
    pc[5] = f.post.saturation;
    pc[6] = f.post.fade;
    pc[7] = f.post.flash;
    pc[8] = f.post.focusDist;
    pc[9] = dofOn ? f.post.dofCoef : 0.f;
    pc[10] = f.post.dofMax;
    pc[11] = (cfg_.motionBlur && !f.cut && I.frameCounter > 0) ? f.post.motionBlur : 0.f;
    pc[12] = f.post.grade;
    draw3(I.pComposite, s.setComposite);
    vkCmdEndRenderPass(cb);
    // fxaa
    beginPass(cb, I.rpLdr, s.fbLdrB, I.W, I.H, nullptr, 0);
    setViewport(cb, I.W, I.H);
    std::memset(pc, 0, sizeof(pc));
    pc[0] = 1.f / (float)I.W;
    pc[1] = 1.f / (float)I.H;
    pc[2] = cfg_.fxaa ? 1.f : 0.f;
    draw3(I.pFxaa, s.setFxaa);
    vkCmdEndRenderPass(cb);
  }

  // screenshots of the internal image are copied in the same submission
  ShotRequest shot;
  bool haveShot = false, shotIsPresent = false;
  if (!I.shots.empty()) {
    shot = I.shots.front();
    I.shots.erase(I.shots.begin());
    haveShot = true;
    shotIsPresent = shot.presentTarget && !I.windowAttached;
    const VkDeviceSize need = shotIsPresent ? (VkDeviceSize)cfg_.offscreenPresentW * cfg_.offscreenPresentH * 4 : (VkDeviceSize)I.W * I.H * 4;
    if (I.readback.size < need) {
      vkDeviceWaitIdle(dev);
      gfx_->destroyBuffer(I.readback);
      I.readback = gfx_->createBuffer(std::max<VkDeviceSize>(need, (VkDeviceSize)cfg_.offscreenPresentW * cfg_.offscreenPresentH * 4),
                                      VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemUsage::Readback);
    }
    if (!shotIsPresent) {
      VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
      b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      b.image = s.ldrB.image;
      b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      b.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
      b.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
      b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
      VkBufferImageCopy bc{};
      bc.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
      bc.imageExtent = {I.W, I.H, 1};
      vkCmdCopyImageToBuffer(cb, s.ldrB.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, I.readback.buffer, 1, &bc);
      b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
      b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      b.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
      b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
  }
  vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s.queries, 3);
  s.timestampsWritten = true;
  VK_CHECK(vkEndCommandBuffer(cb));

  // ---- presentation command buffer --------------------------------------------------------------------------------------
  s.presentRecorded = havePresent;
  if (havePresent) {
    VkCommandBuffer pb = s.cbPresent;
    VK_CHECK(vkResetCommandBuffer(pb, 0));
    VK_CHECK(vkBeginCommandBuffer(pb, &bi));
    const bool win = I.windowAttached;
    const u32 pw = win ? I.windowW : cfg_.offscreenPresentW, ph = win ? I.windowH : cfg_.offscreenPresentH;
    VkClearValue cv;
    cv.color = {{0.f, 0.f, 0.f, 1.f}};
    beginPass(pb, win ? I.rpPresentSwap : I.rpPresentOff, win ? I.swapFbs[swapIndex] : s.fbPresentOff, pw, ph, &cv, 1);
    setViewport(pb, pw, ph);
    float ia = (float)I.W / (float)I.H, ta = (float)pw / (float)ph;
    float sx = 1.f, sy = 1.f;
    if (ta > ia) sx = ia / ta;
    else sy = ta / ia;
    float pc[8] = {-sx, -sy, sx, sy, I.swapIsSrgb && win ? 1.f : 0.f, 0.f, 0.f, 0.f};
    vkCmdBindPipeline(pb, VK_PIPELINE_BIND_POINT_GRAPHICS, win ? I.pPresentSwap : I.pPresentOff);
    vkCmdBindDescriptorSets(pb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pipeLayout, 1, 1, &s.setPresent, 0, nullptr);
    vkCmdPushConstants(pb, I.pipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32, pc);
    if (!f.uiOnly) vkCmdDraw(pb, 6, 1, 0, 0);  // the 3D picture (letterboxed)
    if (s.nUi) {
      vkCmdBindPipeline(pb, VK_PIPELINE_BIND_POINT_GRAPHICS, win ? I.pUiSwap : I.pUiOff);
      vkCmdBindDescriptorSets(pb, VK_PIPELINE_BIND_POINT_GRAPHICS, I.pipeLayout, 1, 1, &I.setFont, 0, nullptr);
      float upc[4] = {2.f / (float)pw, 2.f / (float)ph, I.swapIsSrgb && win ? 1.f : 0.f, 0.f};
      vkCmdPushConstants(pb, I.pipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16, upc);
      VkDeviceSize o = s.arenaOffUi;
      vkCmdBindVertexBuffers(pb, 0, 1, &s.arena.buffer, &o);
      vkCmdDraw(pb, s.nUi, 1, 0, 0);
    }
    vkCmdEndRenderPass(pb);
    if (haveShot && shotIsPresent) {
      VkBufferImageCopy bc{};
      bc.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
      bc.imageExtent = {pw, ph, 1};
      vkCmdCopyImageToBuffer(pb, s.presentOff.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, I.readback.buffer, 1, &bc);
    }
    vkCmdWriteTimestamp(pb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s.queries, 4);
    VK_CHECK(vkEndCommandBuffer(pb));
  }
  const double tRec1 = nowSeconds();

  // ---- submit & present --------------------------------------------------------------------------------------------------------
  VkSubmitInfo si[2]{};
  si[0].sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  si[0].commandBufferCount = 1;
  si[0].pCommandBuffers = &s.cb;
  u32 nSubmit = 1;
  VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSemaphore renderDone = VK_NULL_HANDLE;
  if (havePresent) {
    si[1].sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si[1].commandBufferCount = 1;
    si[1].pCommandBuffers = &s.cbPresent;
    if (swapIndex >= 0) {
      renderDone = I.renderDone[swapIndex];
      si[1].waitSemaphoreCount = 1;
      si[1].pWaitSemaphores = &s.acquireSem;
      si[1].pWaitDstStageMask = &waitStage;
      si[1].signalSemaphoreCount = 1;
      si[1].pSignalSemaphores = &renderDone;
    }
    nSubmit = 2;
  }
  VK_CHECK(vkQueueSubmit(gfx_->queue(), nSubmit, si, s.fence));
  s.submitted = true;
  bool presented = false;
  if (swapIndex >= 0) {
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &renderDone;
    pi.swapchainCount = 1;
    VkSwapchainKHR sc = gfx_->swapchain();
    pi.pSwapchains = &sc;
    uint32_t idx = (uint32_t)swapIndex;
    pi.pImageIndices = &idx;
    VkResult r = vkQueuePresentKHR(gfx_->queue(), &pi);
    // VK_SUBOPTIMAL_KHR is expected on Android whenever the display is rotated against the identity pre-transform (the
    // compositor rotates for us): it is not an error and must not trigger a swapchain re-creation on every frame.
    if (r == VK_ERROR_OUT_OF_DATE_KHR) I.needResize = true;
    presented = r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
  }

  // ---- statistics -------------------------------------------------------------------------------------------------------------------
  stats_.cpuCullMs = (tCull1 - tCull0) * 1000.0;
  stats_.cpuBinMs = (tBin1 - tCull1) * 1000.0;
  stats_.cpuUploadMs = (tUp1 - tBin1) * 1000.0;
  stats_.cpuRecordMs = (tRec1 - tUp1) * 1000.0;
  stats_.cpuSortMs = 0;
  stats_.drawCalls = drawCalls;
  stats_.trianglesMain = trisMain + s.lists[0].triangles * 0;
  stats_.trianglesShadow = trisShadow;
  stats_.instancesVisible = s.lists[0].count;
  stats_.instancesShadow = s.lists[1].count + s.lists[2].count + s.lists[3].count;
  stats_.chunksVisible = (u32)s.chunkDraws[0].size();
  stats_.lightsActive = I.stats_activeLights;
  stats_.particles = s.nAlpha + s.nAdd;
  stats_.lines = s.nLines;
  stats_.presented = presented;
  (void)tStart;
  I.frameCounter++;

  // ---- screenshot (blocking; used for tests and the optional photo mode) ------------------------------------------------------------
  if (haveShot) {
    VK_CHECK(vkWaitForFences(dev, 1, &s.fence, VK_TRUE, ~0ull));
    const u32 w = shotIsPresent ? cfg_.offscreenPresentW : I.W, h = shotIsPresent ? cfg_.offscreenPresentH : I.H;
    std::vector<u8> rgb((size_t)w * h * 3);
    const u8* src = I.readback.mapped;
    const bool bgr = !shotIsPresent ? (gfx_->ldrFormat == VK_FORMAT_B8G8R8A8_UNORM) : (gfx_->ldrFormat == VK_FORMAT_B8G8R8A8_UNORM);
    for (size_t i = 0; i < (size_t)w * h; i++) {
      rgb[i * 3 + 0] = src[i * 4 + (bgr ? 2 : 0)];
      rgb[i * 3 + 1] = src[i * 4 + 1];
      rgb[i * 3 + 2] = src[i * 4 + (bgr ? 0 : 2)];
    }
    if (writePng(shot.path.c_str(), rgb.data(), w, h, 3)) OB_LOG("Screenshot written: %s (%ux%u)", shot.path.c_str(), w, h);
    else OB_WARN("Could not write screenshot %s", shot.path.c_str());
  }
}

}  // namespace ob
