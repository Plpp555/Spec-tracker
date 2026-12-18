// Outbreak Bench - simulation: zombie crowd, defenders (JSDF and neighbourhood watch), vehicles, ballistics,
// particles and dynamic lights.
//
// Everything runs on a fixed time step and is deterministic: results never depend on the number of threads or on
// thread scheduling (double buffered neighbour state, ordered event resolution, counter based random numbers).
#pragma once

#include <vector>

#include "assets/anim.h"
#include "assets/city.h"
#include "assets/models.h"
#include "core/jobs.h"
#include "gfx/renderer.h"

namespace ob {

enum Team : u8 { TEAM_ZOMBIE = 0, TEAM_JSDF = 1, TEAM_VIG = 2 };
enum AState : u8 { AS_FREE = 0, AS_MOVE, AS_ATTACK, AS_AIM, AS_STAGGER, AS_DYING, AS_DEAD, AS_LAUNCHED, AS_CRAWL, AS_IDLE };
enum AFlags : u8 { AF_HERO = 1, AF_KNEEL = 2, AF_STATIC = 4, AF_RUNNER = 8, AF_BURN = 16, AF_GIBBED = 32, AF_ELEVATED = 64, AF_BITTEN = 128 };

struct Agent {
  float x = 0, y = 0, z = 0;
  float yaw = 0;
  float vx = 0, vz = 0;
  float phase = 0;
  float hp = 100.f;
  float t = 0.f;           // time in the current state
  float cool = 0.f;        // fire / attack cooldown
  float rest = 0.f;        // pause between bursts
  float recoil = 0.f;
  float flash = 0.f;       // muzzle flash timer
  float aimYaw = 0.f, aimPitch = 0.f;  // relative to the body
  float speed = 1.f;       // preferred speed
  float lean = 0.f, sway = 0.f, armsUp = 0.f;
  float vy = 0.f, spin = 0.f, bodyPitch = 0.f;
  float fall = 0.f;
  float scale = 1.f;
  float groundY = 0.f;     // standing height (rooftops, bridge)
  i32 target = -1;
  u16 model = 0;
  u8 team = 0, state = AS_FREE, gait = 0, weapon = 0, burst = 0, flags = 0, pad = 0;
  u32 seed = 0, tint = 0x80808080u;
};

enum PKind : u8 { PK_SMOKE = 0, PK_FIRE, PK_SPARK, PK_MUZZLE, PK_BLOOD, PK_DEBRIS, PK_CASING, PK_DECAL, PK_GLOW, PK_DUST, PK_RING, PK_EMBER };

struct Particle {
  Vec3 p, v;
  float life = 0.f, maxLife = 0.f;
  float size0 = 1.f, size1 = 1.f;
  float rot = 0.f, rotV = 0.f;
  float drag = 0.f, grav = 0.f;
  u32 c0 = 0xffffffffu, c1 = 0x00ffffffu;
  u16 sprite = 0;
  u8 kind = 0;
  u8 flags = 0;  // bit0: additive, bit1: flat on the ground
};

struct LightFx {
  Vec3 p, color;
  float radius = 8.f, life = 0.f, maxLife = 0.1f;
  float intensity = 1.f;
};

struct Tracer {
  Vec3 a, b;
  float age = 0.f;
  float speed = 700.f;
  float len = 10.f;
  u32 color = 0xff40d0ffu;
  float width = 0.05f;
};

struct Emitter {
  Vec3 p;
  float fireRate = 0.f;    // flame puffs per second
  float smokeRate = 10.f;  // smoke puffs per second
  float size = 2.f;
  float acc = 0.f, acc2 = 0.f;
  u32 seed = 0;
  float until = 1e9f;
};

struct VehicleInst {
  u16 model = 0;
  Vec3 pos;
  float yaw = 0, pitch = 0, roll = 0;
  float scale = 1.f;
  u32 tint = 0x80808080u;
  u32 flags = 0;          // InstFlags
  float turret = 0, gun = 0, recoil = 0;   // tank / APC articulation
  float rotor = 0, tailRotor = 0;           // helicopter
  bool castShadow = true;
};

struct HeliState {
  Vec3 pos{0, 70, 0};
  float yaw = 0, pitch = 0, roll = 0;
  Vec3 lightTarget{0, 0, -40};
  Vec3 lightPos{0, 70, 0};
  bool active = false;
  int vehicle = -1;
};

struct GunPost {
  int vehicle = -1;
  u8 kind = 0;  // 0 APC remote weapon station, 1 helicopter door gun
  u8 weapon = W_LMG;
  int target = -1;
  float cool = 0.f, rest = 0.f;
  int burst = 0;
  u32 seed = 0;
  Vec3 muzzle;
  bool active = true;
};

struct SimConfig {
  u32 seed = 1;
  u32 zombieMax = 1800;
  u32 jsdf = 36, vigilantes = 42;
  u32 particleMax = 40000;
  u32 corpseMax = 450;
  float fxScale = 1.f;          // particle density
  float streamPerSecond = 18.f;  // zombies spawned per second at the outer gates
  bool heliAndEvents = true;    // scripted vehicles and explosions (off for pure crowd throughput tests)
};

struct SimStats {
  u32 zombiesAlive = 0, zombiesDead = 0, defendersAlive = 0, defendersTotal = 0;
  u32 shotsThisTick = 0, killsThisTick = 0;
  u64 totalKills = 0, totalShots = 0, totalBites = 0;
  u32 particlesLive = 0, lightsDynamic = 0;
  u32 agentsVisible = 0;
  double msSim = 0, msHash = 0, msZombies = 0, msDefenders = 0, msResolve = 0, msParticles = 0, msBuild = 0;
};

struct RenderParams {
  CameraState cam;
  float aspect = 2.39f;
  float night = 0.f;  // street lamps / neon / lit windows
  float wet = 0.f;
  float drawDistance = 340.f;
  float shadowDistance = 95.f;
  float lampRange = 150.f;
  u32 maxInstances = 8192;
  u32 maxBones = 8192 * 18;
  u32 maxParticles = 65536;
  u32 maxLines = 16384;
  u32 maxLights = kMaxLights;
  u32 maxCones = 64;
};

struct RenderLists {
  std::vector<DrawInstance> inst;
  std::vector<Mat34> bones;
  std::vector<ParticleGPU> alpha, add;
  std::vector<LineGPU> lines;
  std::vector<InstanceGPU> cones;
  std::vector<LightGPU> lights;
};

class Sim {
 public:
  void init(const CityData* city, const ModelLibrary* lib, const SimConfig& cfg);
  // advance the simulation by dt seconds (dt <= 1/15)
  void step(float dt);
  // culls, animates (parallel) and gathers everything the renderer needs
  void buildRenderLists(const RenderParams& rp, RenderLists* out);

  double time() const { return time_; }
  u32 tick() const { return tick_; }
  const SimStats& stats() const { return stats_; }
  const std::vector<Agent>& agents() const { return ag_; }
  const std::vector<VehicleInst>& vehicles() const { return veh_; }
  const HeliState& heli() const { return heli_; }
  const CityData* city() const { return city_; }
  u32 defenderCount() const { return nDef_; }
  u64 checksum() const;

  // hero actors used by the cinematic camera
  int heroSoldier() const { return heroSoldier_; }
  int heroVigilante() const { return heroVig_; }
  int heroZombie() const { return heroZombie_; }
  Vec3 agentPos(int i) const { return Vec3(ag_[(size_t)i].x, ag_[(size_t)i].y, ag_[(size_t)i].z); }
  float heroPhaseTime() const { return heroT_; }   // time since the hero zombie started running (sim seconds)
  int heroPhase() const { return heroPhase_; }     // 0 idle, 1 running, 2 leaping, 3 dead, 4 finished
  float heroLeapTime() const { return heroLeapT_; }
  void startHeroRun();
  void triggerBreach();
  int tankVehicle(int i) const { return tankIdx_[i]; }
  int apcVehicle(int i) const { return apcIdx_[i]; }
  Vec3 vehicleMuzzle(int vehicleIndex) const;
  float shakeAt(Vec3 p) const;  // camera shake impulse (0..1) from explosions near p
  float flash() const { return flash_; }  // global lightning-like flash from big explosions (0..1)
  void queueExplosion(Vec3 p, float radius, float delay);
  void aimTankAt(int tank, Vec3 p, float fireDelay);
  bool flowDirAt(float x, float z, float* dx, float* dz) const;
  Vec3 nearestZombie(Vec3 from, float minDist, float maxDist, u32 salt) const;  // sample an alive zombie position

  float timeScale = 1.f;
  bool breached = false;

 private:
  struct ShotEvent {
    Vec3 muzzle;
    i32 target = -1;
    u8 weapon = 0, team = 0;
    u8 forceHit = 0, fromGun = 0;
    u32 shooter = 0;
    float spreadMul = 1.f;
  };
  struct ShotRec {
    Vec3 muzzle;
    i32 target = -1;
    u8 count = 0;
  };
  struct PendingExplosion {
    Vec3 p;
    float radius, delay;
  };
  struct TankPlan {
    float fireIn = -1.f;
    Vec3 aim;
    bool has = false;
    bool fired = false;
  };

  friend struct SimWorld;
  const CityData* city_ = nullptr;
  const ModelLibrary* lib_ = nullptr;
  SimConfig cfg_;
  double time_ = 0;
  u32 tick_ = 0;
  float dt_ = 1.f / 30.f;
  SimStats stats_;

  // agents
  std::vector<Agent> ag_;
  u32 nDef_ = 0, zFirst_ = 0, zSlots_ = 0;
  std::vector<u32> freeList_;
  std::vector<u32> corpseQueue_;
  size_t corpseHead_ = 0;
  std::vector<i32> attackEv_;
  std::vector<ShotRec> shotRec_;
  std::vector<ShotEvent> shotQueue_;
  std::vector<GunPost> posts_;
  int heroSoldier_ = 0, heroVig_ = 0, heroZombie_ = -1;
  int heroPhase_ = 0;
  float heroT_ = 0.f, heroLeapT_ = 0.f, heliHeroW_ = 0.f;
  Vec3 heroLeapFrom_, heroLeapTo_;
  u32 aliveZ_ = 0;

  // world
  std::vector<u8> fine_;     // 0.5 m collision grid (1 = walkable)
  int fineN_ = 0;
  float fineCell_ = 0.5f;
  std::vector<u8> coarse_;   // 2 m path grid
  std::vector<float> flowDist_[2];
  std::vector<Vec2> flowDir_[2];
  int flowSet_ = 0;
  struct Barrier {
    Vec3 pos;
    float yaw;
    u16 model;
    bool breachRemoved;
  };
  std::vector<Barrier> barriers_;
  std::vector<u8> parkedActive_;
  std::vector<float> roadX0_, roadX1_, roadZ0_, roadZ1_;  // carriageway intervals (ground height lookup)
  float groundHeight(float x, float z) const;
  bool fineWalkable(float x, float z) const;
  void blockFineRect(float x0, float z0, float x1, float z1, u8 value);
  void blockCoarseRect(float x0, float z0, float x1, float z1, u8 value);
  void buildFlow(int set, const std::vector<Vec2>& seeds);
  Vec2 sampleFlow(int set, float x, float z) const;

  // spatial hash of living zombies (2 m cells), rebuilt every tick
  int hashN_ = 0;
  std::vector<u32> hashStart_, hashList_;
  std::vector<float> hashX_, hashZ_;
  // scratch of the parallel (deterministic, thread count independent) counting sort
  std::vector<u32> hashCell_, hashBand_, hashCnt_, hashSeg_, hashBandBase_, hashBlockAlive_, hashBlockDead_;
  std::vector<std::vector<u32>> hashNewDead_;
  // spatial hash of defenders (8 m cells)
  int defHashN_ = 0;
  std::vector<u32> defStart_, defList_, defCursor_;
  int nearestDefender(float x, float z, float maxR) const;
  void rebuildHashes();

  // vehicles / props / script state
  std::vector<VehicleInst> veh_;
  int tankIdx_[2] = {-1, -1}, apcIdx_[2] = {-1, -1}, heliIdx_ = -1;
  int lightPropIdx_[2] = {-1, -1};
  TankPlan tankPlan_[2];
  HeliState heli_;
  std::vector<Emitter> emitters_;
  std::vector<PendingExplosion> pendingEx_;
  struct Shake {
    Vec3 p;
    float strength, age;
  };
  std::vector<Shake> shakes_;
  float flash_ = 0.f;
  u32 spawnGate_ = 0;
  float spawnAcc_ = 0.f;
  float scriptTime_ = 0.f;
  u32 nextVolley_ = 0;

  // render list scratch
  struct LampCand {
    float d2;
    u32 i;
  };
  std::vector<u8> vis_;
  std::vector<u32> chunkOff_, pAlphaOff_, pAddOff_;
  std::vector<LampCand> lampCand_;

  // effects
  std::vector<Particle> parts_;
  u32 partCursor_ = 0;
  std::vector<LightFx> lightFx_;
  std::vector<Tracer> tracers_;
  u32 fxBudgetBlood_ = 0, fxBudgetMiss_ = 0;

  // scenario ---------------------------------------------------------------------------------------------------
  void buildScenario();
  void placeBarrierLine(float x0, float z0, float x1, float z1, u16 model, float yaw, float spacing);
  u32 addDefender(u16 model, float x, float z, float yaw, float y, u8 flags, u32 seed);
  void spawnZombie(u32 slot, float x, float z, u32 seed, bool runner);
  u32 allocZombieSlot();
  void freeZombieSlot(u32 i);
  void spawnInitialCrowd();
  void spawnStream(float dt);
  bool spawnPoint(u32 gate, u32 salt, float* x, float* z) const;
  int veh(u16 model, Vec3 pos, float yaw, u32 tint = 0x80808080u, u32 flags = 0);

  // update phases ----------------------------------------------------------------------------------------------
  void updateZombies();
  void updateDefenders();
  void collectShots();
  void updateGunPosts();
  void resolveBites();
  void resolveShots();
  void scriptTick();
  void updateVehicles();
  void updateHero();
  int findTarget(float x, float z, float yaw, float maxR, float arc, u32 salt, float* outDist) const;
  void shotFx(const ShotEvent& e, const Vec3& dir, bool tracer);
  void damageZombie(u32 zi, float dmg, Vec3 dir, bool headshot, Vec3 hitPos);
  void damageDefender(u32 di, float dmg, u32 from);
  void killAgent(u32 i, Vec3 dir, float impulse);
  void explode(Vec3 p, float radius);
  Mat34 agentMatrix(const Agent& a) const;
  Mat34 vehicleMatrix(const VehicleInst& v) const;
  void vehicleBones(const VehicleInst& v, Mat34* out, int count) const;
  void agentAnim(const Agent& a, AnimParams* p) const;

  // effects -----------------------------------------------------------------------------------------------------
  void updateParticles();
  void emit(const Particle& p);
  void fxMuzzle(Vec3 pos, Vec3 dir, u8 weapon, u32 seed);
  void fxBlood(Vec3 pos, Vec3 dir, float amount, u32 seed, bool decal);
  void fxImpact(Vec3 pos, Vec3 normal, u32 seed);
  void fxCasing(Vec3 pos, Vec3 right, u32 seed);
  void fxExplosion(Vec3 pos, float radius, u32 seed);
  void fxSmoke(Vec3 pos, float size, float life, float rise, u32 seed, float alpha);
  void fxFire(Vec3 pos, float size, u32 seed);
  void addLight(Vec3 p, Vec3 c, float radius, float life, float intensity);
  void addShake(Vec3 p, float strength);
};

}  // namespace ob
