// Outbreak Bench - cinematic director (see director.h).
#include "camera/director.h"

namespace ob {

namespace {

constexpr float kSensorW = 24.89f;  // Super 35 mm gate width
constexpr float kAspect = 2.39f;    // anamorphic delivery

OB_FORCEINLINE float fovFromFocal(float mm) { return 2.f * fatan(0.5f * (kSensorW / kAspect) / mm); }
OB_FORCEINLINE float ease(float u) { u = saturate(u); return u * u * (3.f - 2.f * u); }
OB_FORCEINLINE float easeInOut(float u) {
  u = saturate(u);
  return u < 0.5f ? 4.f * u * u * u : 1.f - 4.f * (1.f - u) * (1.f - u) * (1.f - u);
}
OB_FORCEINLINE float easeOut(float u) { u = saturate(u); return 1.f - (1.f - u) * (1.f - u); }

float noise1(float x, u32 seed) {
  float i = std::floor(x);
  float f = x - i;
  float a = hashf2((u32)(i32)i, seed), b = hashf2((u32)(i32)i + 1u, seed);
  f = f * f * (3.f - 2.f * f);
  return (a + (b - a) * f) * 2.f - 1.f;
}

const ShotInfo kShots[] = {
    {"空撮", "Aerial establishing", 0.f, 9.f},
    {"阻止線", "Line dolly", 9.f, 16.5f},
    {"射手", "Rifleman close-up", 16.5f, 22.5f},
    {"クレーン", "Crane reveal", 22.5f, 29.5f},
    {"戦車", "Tank orbit", 29.5f, 38.f},
    {"東側防衛線", "Eastern barricade", 38.f, 45.f},
    {"交差点", "Overhead crossing", 45.f, 54.f},
    {"ヘリ", "Helicopter point of view", 54.f, 61.f},
    {"バレットタイム", "Bullet time", 61.f, 75.f},
    {"突破", "Breach", 75.f, 82.f},
    {"炎上", "Burning avenue", 82.f, 89.f},
    {"夜明け", "Dawn pull-back", 89.f, 102.f},
};
constexpr int kShotCount = (int)(sizeof(kShots) / sizeof(kShots[0]));

struct Caption {
  const char* main;
  const char* sub;
};
const Caption kCaptions[kShotCount] = {
    {"東都市 中央大通り", "臨時阻止線 ― 避難完了まで あと47分"},
    {"自衛隊 第一阻止線", "北方より 感染者の大群が接近中"},
    {"「射撃を許可する」", nullptr},
    {"数千の感染者", "阻止線に向かって押し寄せる"},
    {"戦車 主砲 斉射", nullptr},
    {"自警団 ― 東側バリケードを死守", nullptr},
    {"中央交差点", "感染者が通りを埋め尽くす"},
    {"ヘリコプター 上空支援", "サーチライトが地上を照らす"},
    {"――ほんの一瞬の攻防", nullptr},
    {"西側防御線 突破される", "全員 後退せよ"},
    {"炎上する大通り", "装甲車 機銃掃射"},
    {"夜明け", "戦いは まだ終わらない"},
};

struct EnvKey {
  Vec3 sunDir, sunColor;
  float shadow, night;
  Vec3 zenith, horizon;
  float stars, sunDisc;
  Vec3 ambSky, ambGnd;
  Vec3 fog;
  float fogDensity, exposure, bloom, saturation;
};

const EnvKey kDusk = {normalize(Vec3(-0.28f, 0.17f, -0.94f)), Vec3(3.6f, 1.95f, 0.85f), 1.0f, 0.12f, Vec3(0.12f, 0.20f, 0.46f),
                      Vec3(0.95f, 0.58f, 0.36f), 0.f, 1.f, Vec3(0.34f, 0.36f, 0.50f), Vec3(0.16f, 0.13f, 0.12f), Vec3(0.70f, 0.50f, 0.40f),
                      0.0030f, 1.0f, 0.40f, 1.08f};
const EnvKey kBlue = {normalize(Vec3(-0.25f, 0.34f, -0.9f)), Vec3(0.80f, 0.88f, 1.55f), 0.9f, 0.55f, Vec3(0.025f, 0.055f, 0.17f),
                      Vec3(0.42f, 0.30f, 0.40f), 0.3f, 0.f, Vec3(0.12f, 0.14f, 0.28f), Vec3(0.06f, 0.06f, 0.09f), Vec3(0.14f, 0.15f, 0.25f),
                      0.0036f, 1.1f, 0.50f, 1.0f};
const EnvKey kNight = {normalize(Vec3(-0.30f, 0.62f, 0.72f)), Vec3(0.60f, 0.74f, 1.35f), 0.85f, 1.0f, Vec3(0.012f, 0.022f, 0.07f),
                       Vec3(0.09f, 0.075f, 0.12f), 1.f, 0.f, Vec3(0.085f, 0.105f, 0.22f), Vec3(0.04f, 0.04f, 0.06f), Vec3(0.06f, 0.07f, 0.11f),
                       0.0050f, 1.15f, 0.55f, 0.95f};
const EnvKey kDawn = {normalize(Vec3(0.8f, 0.16f, -0.5f)), Vec3(3.4f, 1.75f, 0.80f), 1.0f, 0.2f, Vec3(0.10f, 0.17f, 0.40f),
                      Vec3(1.0f, 0.52f, 0.30f), 0.f, 1.f, Vec3(0.30f, 0.30f, 0.42f), Vec3(0.14f, 0.11f, 0.10f), Vec3(0.65f, 0.48f, 0.40f),
                      0.0038f, 1.0f, 0.45f, 1.05f};

EnvKey mixKey(const EnvKey& a, const EnvKey& b, float t) {
  EnvKey r;
  r.sunDir = normalize(lerp(a.sunDir, b.sunDir, t));
  r.sunColor = lerp(a.sunColor, b.sunColor, t);
  r.shadow = lerpf(a.shadow, b.shadow, t);
  r.night = lerpf(a.night, b.night, t);
  r.zenith = lerp(a.zenith, b.zenith, t);
  r.horizon = lerp(a.horizon, b.horizon, t);
  r.stars = lerpf(a.stars, b.stars, t);
  r.sunDisc = lerpf(a.sunDisc, b.sunDisc, t);
  r.ambSky = lerp(a.ambSky, b.ambSky, t);
  r.ambGnd = lerp(a.ambGnd, b.ambGnd, t);
  r.fog = lerp(a.fog, b.fog, t);
  r.fogDensity = lerpf(a.fogDensity, b.fogDensity, t);
  r.exposure = lerpf(a.exposure, b.exposure, t);
  r.bloom = lerpf(a.bloom, b.bloom, t);
  r.saturation = lerpf(a.saturation, b.saturation, t);
  return r;
}

EnvKey timeOfDay(float t) {
  if (t < 12.f) return kDusk;
  if (t < 32.f) return mixKey(kDusk, kBlue, ease((t - 12.f) / 20.f));
  if (t < 46.f) return mixKey(kBlue, kNight, ease((t - 32.f) / 14.f));
  if (t < 84.f) return kNight;
  if (t < 99.f) return mixKey(kNight, kDawn, ease((t - 84.f) / 15.f));
  return kDawn;
}

float rainAmount(float t) {
  if (t < 42.f) return 0.f;
  if (t < 50.f) return ease((t - 42.f) / 8.f);
  if (t < 82.f) return 1.f;
  if (t < 92.f) return 1.f - ease((t - 82.f) / 10.f);
  return 0.f;
}
float wetAmount(float t) {
  if (t < 44.f) return 0.f;
  if (t < 62.f) return ease((t - 44.f) / 18.f);
  if (t < 90.f) return 1.f;
  return lerpf(1.f, 0.55f, ease((t - 90.f) / 10.f));
}

}  // namespace

int Director::shotCount() { return kShotCount; }
const ShotInfo& Director::shotInfo(int i) { return kShots[clampi(i, 0, kShotCount - 1)]; }
int Director::shotAt(float t) {
  for (int i = kShotCount - 1; i >= 0; i--)
    if (t >= kShots[i].start) return i;
  return 0;
}

void Director::reset() {
  t_ = 0.f;
  lastShot_ = -1;
  firedTank_ = startedHero_ = breached_ = false;
  lastTimeScale_ = 1.f;
  f_ = DirectorFrame();
}

float Director::preStep(Sim& sim, float dt) {
  t_ += dt;
  const float t = t_;
  // ---- scripted events -------------------------------------------------------------------------------------------
  if (!firedTank_ && t >= 29.7f) {
    firedTank_ = true;
    int ti = sim.tankVehicle(1);
    if (ti >= 0) {
      Vec3 from = sim.vehicles()[(size_t)ti].pos;
      Vec3 tgt = sim.nearestZombie(from, 34.f, 70.f, 0x7A11u);
      if (tgt.y < -500.f) tgt = Vec3(3.f, 0.f, -30.f);
      sim.aimTankAt(1, tgt, 2.6f);
    }
  }
  if (!startedHero_ && t >= 58.5f) {
    startedHero_ = true;
    sim.startHeroRun();
  }
  if (!breached_ && t >= 76.2f) {
    breached_ = true;
    sim.triggerBreach();
  }
  // ---- time scale --------------------------------------------------------------------------------------------------
  float scale = 1.f;
  if (t >= kShots[2].start && t < kShots[2].end + 0.2f) {
    float w = ease((t - kShots[2].start) / 0.8f) * (1.f - ease((t - (kShots[2].end - 0.9f)) / 0.9f));
    scale = lerpf(1.f, 0.4f, w);
  }
  if (t >= kShots[8].start - 1.f && t < kShots[8].end + 2.f) {
    int hp = sim.heroPhase();
    float ht = sim.heroPhaseTime();
    if (hp == 1)
      scale = lerpf(1.f, 0.3f, ease((ht - 3.0f) / 0.9f));
    else if (hp == 2)
      scale = 0.22f;
    else if (hp == 3)
      scale = lerpf(0.22f, 1.f, ease((ht - 0.5f) / 1.9f));
  }
  lastTimeScale_ = scale;
  f_.timeScale = scale;
  return scale;
}

void Director::finishCamera(Rig& r, const Sim& sim) {
  Vec3 fwd = normalize(r.target - r.pos);
  const float t = t_;
  float trauma = saturate(sim.shakeAt(r.pos));
  float tt = trauma * trauma;
  float hand = r.shake;
  float rotAmp = 0.0055f * hand + 0.03f * tt;
  float posAmp = 0.012f * hand + 0.10f * tt;
  float fy = noise1(t * 1.3f, 11u) * 0.7f + noise1(t * 5.1f, 12u) * 0.3f + noise1(t * 13.f, 13u) * tt;
  float fp = noise1(t * 1.1f, 21u) * 0.7f + noise1(t * 4.7f, 22u) * 0.3f + noise1(t * 12.f, 23u) * tt;
  float fr = noise1(t * 0.9f, 31u) * 0.6f + noise1(t * 3.9f, 32u) * 0.4f;
  Vec3 right = normalize(cross(fwd, Vec3(0, 1, 0)));
  Vec3 up = cross(right, fwd);
  fwd = normalize(fwd + right * (fy * rotAmp) + up * (fp * rotAmp));
  right = normalize(cross(fwd, Vec3(0, 1, 0)));
  up = cross(right, fwd);
  float roll = r.roll + fr * rotAmp * 0.8f;
  Quat qr = qaxis(fwd, roll);
  up = qrotate(qr, up);
  Vec3 pos = r.pos + right * (noise1(t * 2.3f, 41u) * posAmp) + up * (noise1(t * 2.1f, 42u) * posAmp);
  f_.cam.pos = pos;
  f_.cam.forward = fwd;
  f_.cam.up = up;
  f_.cam.fovY = fovFromFocal(r.focal);
  f_.cam.nearZ = 0.12f;
  f_.focalMm = r.focal;
  float focus = r.focus > 0.f ? r.focus : length(r.target - r.pos);
  f_.post.focusDist = focus;
  // aperture: shallower depth of field for long lenses
  float lens = r.focal / 50.f;
  f_.post.dofCoef = r.dof * lens * lens;
  f_.post.dofMax = 26.f;
}

void Director::environment(const Sim& sim) {
  const float t = t_;
  EnvKey k = timeOfDay(t);
  float rain = rainAmount(t);
  float wet = wetAmount(t);
  Environment& e = f_.env;
  e = Environment();
  e.sunDir = k.sunDir;
  e.sunColor = k.sunColor * (1.f - 0.35f * rain);
  e.shadowStrength = k.shadow * (1.f - 0.4f * rain);
  e.night = k.night;
  e.skyZenith = k.zenith * (1.f - 0.4f * rain) + Vec3(0.03f, 0.035f, 0.045f) * rain * (1.f - k.night * 0.7f);
  e.skyHorizon = k.horizon * (1.f - 0.35f * rain) + Vec3(0.05f, 0.05f, 0.06f) * rain;
  e.stars = k.stars * (1.f - rain);
  e.sunDisc = k.sunDisc * (1.f - rain);
  e.ambientSky = k.ambSky;
  e.ambientGround = k.ambGnd;
  e.fogColor = k.fog * (1.f - 0.2f * rain) + Vec3(0.05f) * rain * (1.f - k.night * 0.6f);
  e.fogDensity = k.fogDensity + 0.0032f * rain;
  e.wetness = wet;
  e.rain = rain;
  e.exposure = k.exposure;
  e.flash = sim.flash();
  f_.night = k.night;
  f_.wet = wet;

  PostParams& p = f_.post;
  p.bloom = k.bloom;
  p.bloomThreshold = 1.0f;
  p.vignette = 0.38f;
  p.grain = 0.035f;
  p.chroma = 0.0025f + 0.004f * (1.f - lastTimeScale_);
  p.contrast = 1.08f;
  p.saturation = k.saturation;
  p.grade = 0.55f;
  p.motionBlur = 0.5f;
  p.flash = 0.f;
  p.fade = 0.f;
}

void Director::composeMenu(const Sim& sim, float time) {
  const float savedT = t_;
  t_ = 5.0f;  // dusk, no rain
  environment(sim);
  t_ = 20.f + time;  // only drives the handheld noise
  Rig r;
  r.pos = Vec3(7.f * fsin(time * 0.10f), 2.15f + 0.2f * fsin(time * 0.17f), 45.f);
  r.target = Vec3(1.5f * fsin(time * 0.10f + 1.f), 1.9f, 6.f);
  r.focal = 30.f;
  r.focus = 14.f;
  r.dof = 5.f;
  r.shake = 0.25f;
  finishCamera(r, sim);
  f_.post.fade = 0.f;
  f_.cut = false;
  f_.shot = 0;
  f_.shotTime = time;
  f_.caption = nullptr;
  f_.captionSub = nullptr;
  f_.captionAlpha = f_.titleAlpha = f_.endAlpha = 0.f;
  t_ = savedT;
}

void Director::compose(const Sim& sim) {
  const float t = t_;
  const int shot = shotAt(t);
  const ShotInfo& si = kShots[shot];
  const float s = t - si.start;
  const float dur = si.end - si.start;
  const float u = saturate(s / dur);
  f_.cut = shot != lastShot_ && lastShot_ >= 0;
  lastShot_ = shot;
  f_.shot = shot;
  f_.shotTime = s;
  environment(sim);

  Rig r;
  const Vec3 S = sim.agentPos(sim.heroSoldier());
  switch (shot) {
    case 0: {  // aerial establishing shot at dusk
      float e = easeInOut(u);
      r.pos = lerp(Vec3(-34.f, 112.f, 245.f), Vec3(-5.f, 46.f, 104.f), e) + Vec3(fsin(u * kPi) * 12.f, 0.f, 0.f);
      r.target = lerp(Vec3(0.f, 0.f, -40.f), Vec3(0.f, 2.f, 4.f), e);
      r.focal = lerpf(24.f, 30.f, e);
      r.shake = 0.12f;
      break;
    }
    case 1: {  // dolly in behind the line, focus pull from the soldiers to the horde
      r.pos = Vec3(-2.6f + 0.9f * u, 1.75f - 0.2f * u, 44.f - 11.f * u);
      r.target = Vec3(1.0f + 0.8f * u, 1.7f, 0.f);
      r.focal = 32.f;
      r.focus = lerpf(8.f, 36.f, easeInOut(saturate((u - 0.15f) / 0.7f)));
      r.dof = 9.f;
      r.shake = 0.3f;
      break;
    }
    case 2: {  // close-up of the rifleman (over the shoulder), slow motion
      r.pos = S + Vec3(-2.3f + 0.4f * u, 1.2f - 0.05f * u, 1.9f - 0.4f * u);
      r.target = S + Vec3(0.3f, 1.15f, -0.9f);
      r.focal = 40.f + 15.f * u;
      r.focus = length(S + Vec3(0.f, 1.0f, 0.f) - r.pos);
      r.dof = 20.f;
      r.shake = 0.2f;
      break;
    }
    case 3: {  // crane up and over the line
      float e = easeInOut(u);
      r.pos = lerp(Vec3(0.6f, 1.25f, 40.5f), Vec3(-0.5f, 8.6f, 30.5f), e);
      r.target = lerp(Vec3(0.5f, 1.7f, 8.f), Vec3(0.f, 1.2f, -8.f), e);
      r.focal = lerpf(30.f, 24.f, e);
      r.focus = lerpf(12.f, 40.f, e);
      r.dof = 6.f;
      r.shake = 0.15f;
      break;
    }
    case 4: {  // orbit around the right tank, main gun fires
      int ti = sim.tankVehicle(1);
      const VehicleInst& tk = sim.vehicles()[(size_t)ti];
      Vec3 c = tk.pos + Vec3(0.f, 1.9f, 0.f);
      float a = tk.yaw + tk.turret;
      Vec3 fwd(fsin(a), 0.f, fcos(a));
      float phi = 0.2f + 1.15f * easeInOut(u);
      float rad = 9.2f - 1.4f * u;
      r.pos = c + Vec3(fsin(phi) * rad, -0.1f + 1.7f * u + 0.2f, fcos(phi) * rad);
      r.target = c + fwd * 3.0f + Vec3(0.f, 0.2f, 0.f);
      r.focal = 32.f;
      r.focus = length(r.target - r.pos);
      r.dof = 7.f;
      r.shake = 0.25f;
      break;
    }
    case 5: {  // behind the vigilantes at the eastern barricade: burning wrecks, strobing police cars, the horde beyond
      r.pos = Vec3(22.5f + 5.5f * u, 1.7f, 3.f - 2.f * u);
      r.target = Vec3(52.f, 1.7f + 0.2f * u, -1.f + 2.5f * u);
      r.focal = 30.f;
      r.focus = lerpf(12.f, 34.f, easeInOut(saturate((u - 0.2f) / 0.6f)));
      r.dof = 9.f;
      r.shake = 0.4f;
      break;
    }
    case 6: {  // overhead crane orbit above the scramble crossing
      Vec3 c(0.f, 0.f, 4.f);
      float psi = -0.6f + 1.2f * easeInOut(u);
      float rad = 11.f - 2.f * u;
      float h = 38.f + 14.f * u;
      r.pos = c + Vec3(fsin(psi) * rad, h, fcos(psi) * rad);
      r.target = c + Vec3(0.f, 1.f, 0.f);
      r.focal = lerpf(17.f, 22.f, u);
      r.roll = 0.12f * fsin(u * kPi);
      r.shake = 0.12f;
      break;
    }
    case 7: {  // helicopter point of view with the search light
      const HeliState& h = sim.heli();
      Vec3 hf(fsin(h.yaw), 0.f, fcos(h.yaw));
      r.pos = h.pos + hf * 2.2f + Vec3(0.f, -1.1f, 0.f);
      r.target = h.lightTarget + Vec3(fsin(s * 0.8f) * 6.f, 0.f, 0.f);
      r.focal = 30.f;
      r.roll = h.roll * 0.6f;
      r.shake = 0.5f;
      break;
    }
    case 8: {  // bullet time: the hero zombie charges down the lane, leaps over the pile and takes a head shot
      // camera on a high dolly behind the rifleman's left shoulder; it looks over the heads of the horde pressing on the sandbags
      struct Key {
        float t;
        Vec3 pos;
        float focal;
      };
      static const Key K[] = {
          {61.0f, Vec3(-2.0f, 3.3f, 33.2f), 38.f}, {65.9f, Vec3(0.0f, 2.75f, 31.0f), 46.f}, {68.6f, Vec3(0.4f, 2.5f, 30.3f), 50.f},
          {71.5f, Vec3(-0.7f, 2.9f, 31.2f), 38.f}, {75.0f, Vec3(-3.0f, 3.7f, 33.8f), 30.f},
      };
      const int nK = (int)(sizeof(K) / sizeof(K[0]));
      int seg = 0;
      while (seg < nK - 2 && t >= K[seg + 1].t) seg++;
      float su = saturate((t - K[seg].t) / (K[seg + 1].t - K[seg].t));
      su = su * su * (3.f - 2.f * su);
      const Key& k0 = K[std::max(seg - 1, 0)];
      const Key& k1 = K[seg];
      const Key& k2 = K[seg + 1];
      const Key& k3 = K[std::min(seg + 2, nK - 1)];
      auto cr = [&](float a, float b, float c, float d) {
        return 0.5f * ((2.f * b) + (-a + c) * su + (2.f * a - 5.f * b + 4.f * c - d) * su * su + (-a + 3.f * b - 3.f * c + d) * su * su * su);
      };
      r.pos = Vec3(cr(k0.pos.x, k1.pos.x, k2.pos.x, k3.pos.x), cr(k0.pos.y, k1.pos.y, k2.pos.y, k3.pos.y), cr(k0.pos.z, k1.pos.z, k2.pos.z, k3.pos.z));
      r.focal = lerpf(k1.focal, k2.focal, su);
      Vec3 Z = sim.agentPos(sim.heroZombie());
      Vec3 look = Z + Vec3(0.f, sim.heroPhase() >= 3 ? 0.7f : 1.1f, 0.f);
      if (sim.heroPhase() >= 3) look = lerp(look, S + Vec3(0.2f, 0.9f, -2.2f), ease((sim.heroPhaseTime() - 0.3f) / 2.2f) * 0.75f);
      r.target = look;
      r.focus = length(look - r.pos);
      r.dof = 6.f;
      r.shake = 0.15f;
      break;
    }
    case 9: {  // the western barricade is breached
      float e = easeInOut(u);
      r.pos = lerp(Vec3(-2.f, 4.4f, 41.f), Vec3(-7.f, 5.4f, 37.f), e);
      r.target = lerp(Vec3(-11.f, 1.0f, 24.5f), Vec3(-10.f, 1.2f, 21.f), e);
      r.focal = 27.f;
      r.focus = length(r.target - r.pos);
      r.dof = 5.f;
      r.shake = 0.5f;
      break;
    }
    case 10: {  // dolly through the gap between the tank and the armoured carrier: soldiers advance towards the burning avenue
      float e = easeInOut(u);
      r.pos = Vec3(-9.0f + 0.1f * u, lerpf(1.9f, 2.0f, u), lerpf(39.5f, 34.0f, e));
      r.target = Vec3(-6.0f - 2.0f * u, 1.8f, -10.f);
      r.focal = lerpf(28.f, 33.f, e);
      r.focus = lerpf(9.f, 48.f, easeInOut(saturate((u - 0.35f) / 0.5f)));
      r.dof = 6.f;
      r.shake = 0.3f;
      break;
    }
    default: {  // dawn: pull back and rise over the battlefield
      float e = easeInOut(u);
      r.pos = lerp(Vec3(3.2f, 2.0f, 37.5f), Vec3(10.f, 36.f, 82.f), e);
      r.target = lerp(Vec3(0.f, 2.6f, 6.f), Vec3(-4.f, 9.f, -30.f), e);
      r.focal = lerpf(34.f, 24.f, e);
      r.focus = lerpf(14.f, 60.f, e);
      r.dof = 5.f * (1.f - e);
      r.shake = 0.18f;
      break;
    }
  }
  finishCamera(r, sim);

  // fades and cards
  float fade = 0.f;
  if (t < 1.4f) fade = 1.f - ease(t / 1.4f);
  if (t > kDuration - 2.5f) fade = ease((t - (kDuration - 2.5f)) / 2.2f);
  f_.post.fade = fade;
  if (f_.cut) f_.post.motionBlur = 0.f;
  f_.titleAlpha = ease((t - 1.2f) / 1.2f) * (1.f - ease((t - 6.8f) / 1.2f));
  f_.endAlpha = ease((t - 97.5f) / 1.5f);
  // captions: fade in/out within each shot (not during the title)
  const Caption& c = kCaptions[shot];
  f_.caption = c.main;
  f_.captionSub = c.sub;
  float ca = ease(s / 0.5f) * (1.f - ease((s - (dur - 0.6f)) / 0.5f));
  if (shot == 0) ca = 0.f;
  if (shot == kShotCount - 1) ca *= 1.f - f_.endAlpha;
  f_.captionAlpha = ca;
}

}  // namespace ob
