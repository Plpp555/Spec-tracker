#include "bench/cpu_test.h"

#include "bench/score.h"
#include "core/jobs.h"

namespace ob {

namespace {
constexpr float kTickDt = 1.f / 30.f;
}

void CpuTest::start(const CityData* city, const ModelLibrary* lib, const Preset& p) {
  city_ = city;
  lib_ = lib;
  preset_ = p;
  res_ = CpuResult();
  res_.threads = jobs().threadCount();
  aborted_ = false;
  sim_.reset();
  done_ = 0;
  passSeconds_ = 0;
  busyAcc_.assign((size_t)res_.threads, 0.0);
  busyPrev_.assign((size_t)res_.threads, 0.0);
  busyWall_ = 0;
  liveBusy_.assign((size_t)res_.threads, 0.f);
  tickMsFull_.clear();
  phase_ = Phase::InitSingle;

  // Camera of the list build: an elevated view down the crowded north avenue.  It is the same on every device.
  rp_ = RenderParams();
  rp_.cam.pos = Vec3(0.f, 60.f, 14.f);
  rp_.cam.forward = normalize(Vec3(0.f, -0.42f, -1.f));
  rp_.cam.up = Vec3(0.f, 1.f, 0.f);
  rp_.cam.fovY = 1.2f;
  rp_.aspect = 2.39f;
  rp_.night = 0.f;
  rp_.wet = 0.f;
  const u32 maxInst = std::min(60000u, std::max(8000u, p.cpu.zombies * 2u / 5u));
  rp_.maxInstances = maxInst;
  rp_.maxBones = maxInst * 20u;
  rp_.maxParticles = p.render.maxParticles;
  rp_.maxLines = p.render.maxLines;
  rp_.maxCones = 64;
}

void CpuTest::abort() {
  if (phase_ == Phase::Done) return;
  aborted_ = true;
  sim_.reset();
  jobs().setActiveThreads(res_.threads);
  phase_ = Phase::Done;
}

void CpuTest::initPass(bool multi) {
  jobs().setActiveThreads(multi ? res_.threads : 1);
  liveThreads_ = multi ? res_.threads : 1;
  SimConfig sc = preset_.sim;
  sc.zombieMax = preset_.cpu.zombies;
  sc.heliAndEvents = false;  // pure crowd throughput: no scripted vehicles, explosions or helicopter
  sim_.reset(new Sim());
  sim_->init(city_, lib_, sc);
  done_ = 0;
  passSeconds_ = 0;
}

void CpuTest::tick(CpuPass* pass, bool timed) {
  const double t0 = nowSeconds();
  sim_->step(kTickDt);
  sim_->buildRenderLists(rp_, &lists_);
  const double t1 = nowSeconds();
  const SimStats& st = sim_->stats();
  liveAgents_ = st.zombiesAlive + st.defendersAlive;
  liveTickMs_ = (t1 - t0) * 1000.0;
  if (!timed) return;
  pass->ticks++;
  pass->seconds += t1 - t0;
  pass->agentUpdates += (double)(st.zombiesAlive + st.defendersAlive);
  pass->instances += (double)lists_.inst.size();
  pass->msHash += st.msHash;
  pass->msZombies += st.msZombies;
  pass->msDefenders += st.msDefenders;
  pass->msResolve += st.msResolve;
  pass->msParticles += st.msParticles;
  pass->msBuild += st.msBuild;
  passSeconds_ += t1 - t0;
}

bool CpuTest::run(double budgetSeconds) {
  const double sliceStart = nowSeconds();
  const CpuTestSpec& spec = preset_.cpu;
  while (phase_ != Phase::Done) {
    switch (phase_) {
      case Phase::Idle: phase_ = Phase::Done; break;
      case Phase::InitSingle:
        initPass(false);
        phase_ = Phase::WarmSingle;
        break;
      case Phase::InitMulti:
        initPass(true);
        phase_ = Phase::WarmMulti;
        break;
      case Phase::WarmSingle:
      case Phase::WarmMulti:
      case Phase::RunSingle:
      case Phase::RunMulti: {
        const bool multi = phase_ == Phase::WarmMulti || phase_ == Phase::RunMulti;
        const bool warm = phase_ == Phase::WarmSingle || phase_ == Phase::WarmMulti;
        CpuPass* pass = multi ? &res_.multi : &res_.single;
        const u32 target = warm ? spec.warmupTicks : (multi ? spec.ticks : spec.singleTicks);
        const double sliceT0 = nowSeconds();
        std::vector<double> busy0((size_t)res_.threads, 0.0);
        for (int t = 0; t < res_.threads; t++) busy0[(size_t)t] = jobs().busySeconds(t);
        double sliceWork = 0;
        while (done_ < target) {
          const double a = nowSeconds();
          tick(pass, !warm);
          sliceWork += nowSeconds() - a;
          done_++;
          if (multi && !warm) {
            if (done_ % 4 == 0 || done_ == target) tickMsFull_.push_back((float)liveTickMs_);
            if (done_ == spec.singleTicks) {  // the part of the all-core pass that is comparable with the single core pass
              res_.multiFirstSeconds = passSeconds_;
              res_.multiFirstAgentUpdates = pass->agentUpdates;
              res_.multiFirstChecksum = sim_->checksum();
            }
          }
          if (nowSeconds() - sliceStart >= budgetSeconds) break;
        }
        const double sliceEnd = nowSeconds();
        if (sliceWork > 1e-6) {
          for (int t = 0; t < res_.threads; t++) {
            const double d = jobs().busySeconds(t) - busy0[(size_t)t];
            liveBusy_[(size_t)t] = (float)std::min(1.0, std::max(0.0, d / std::max(1e-6, sliceEnd - sliceT0)));
            if (multi && !warm) busyAcc_[(size_t)t] += d;
          }
          if (multi && !warm) busyWall_ += sliceEnd - sliceT0;
        }
        if (done_ >= target) {
          done_ = 0;
          if (phase_ == Phase::WarmSingle) phase_ = Phase::RunSingle;
          else if (phase_ == Phase::WarmMulti) phase_ = Phase::RunMulti;
          else if (phase_ == Phase::RunSingle) {
            pass->checksum = sim_->checksum();
            sim_.reset();
            phase_ = Phase::InitMulti;
          } else {
            pass->checksum = sim_->checksum();
            sim_.reset();
            finish();
          }
        }
        break;
      }
      case Phase::Done: break;
    }
    if (nowSeconds() - sliceStart >= budgetSeconds) break;
  }
  return phase_ == Phase::Done;
}

void CpuTest::finish() {
  jobs().setActiveThreads(res_.threads);
  auto norm = [](CpuPass& p) {
    if (p.ticks == 0) return;
    const double inv = 1.0 / (double)p.ticks;
    p.msTick = p.seconds * 1000.0 * inv;
    p.msHash *= inv;
    p.msZombies *= inv;
    p.msDefenders *= inv;
    p.msResolve *= inv;
    p.msParticles *= inv;
    p.msBuild *= inv;
  };
  norm(res_.single);
  norm(res_.multi);
  CpuResult& r = res_;
  r.throughputSingle = r.single.seconds > 0 ? r.single.agentUpdates / r.single.seconds : 0.0;
  r.throughputMulti = r.multi.seconds > 0 ? r.multi.agentUpdates / r.multi.seconds : 0.0;
  const double multiFirstTp = r.multiFirstSeconds > 0 ? r.multiFirstAgentUpdates / r.multiFirstSeconds : 0.0;
  r.scaling = r.throughputSingle > 0 ? multiFirstTp / r.throughputSingle : 1.0;
  r.efficiency = r.threads > 0 ? r.scaling / (double)r.threads : 1.0;
  r.threadBusy.assign((size_t)r.threads, 0.f);
  double sum = 0;
  for (int t = 0; t < r.threads; t++) {
    const double u = busyWall_ > 0 ? std::min(1.0, busyAcc_[(size_t)t] / busyWall_) : 0.0;
    r.threadBusy[(size_t)t] = (float)u;
    sum += u;
  }
  r.utilisation = r.threads > 0 ? sum / (double)r.threads : 0.0;
  r.deterministic = r.single.checksum == r.multiFirstChecksum;
  r.scoreSingle = cpuScore(r.throughputSingle);
  r.scoreMulti = cpuScore(r.throughputMulti);
  r.tickMs = tickMsFull_;
  r.valid = r.single.ticks > 0 && r.multi.ticks > 0;
  phase_ = Phase::Done;
}

float CpuTest::progress() const {
  const CpuTestSpec& s = preset_.cpu;
  const double sw = std::min(4.0, std::max(1.0, std::sqrt((double)res_.threads)));  // a single core tick takes about this much longer
  const double single = (double)(s.warmupTicks + s.singleTicks) * sw;
  const double multi = (double)(s.warmupTicks + s.ticks);
  const double total = single + multi;
  double doneUnits = 0;
  switch (phase_) {
    case Phase::Idle:
    case Phase::InitSingle: doneUnits = 0; break;
    case Phase::WarmSingle: doneUnits = (double)done_ * sw; break;
    case Phase::RunSingle: doneUnits = ((double)s.warmupTicks + (double)done_) * sw; break;
    case Phase::InitMulti: doneUnits = single; break;
    case Phase::WarmMulti: doneUnits = single + (double)done_; break;
    case Phase::RunMulti: doneUnits = single + (double)s.warmupTicks + (double)done_; break;
    case Phase::Done: return 1.f;
  }
  return (float)std::min(1.0, doneUnits / total);
}

const char* CpuTest::phaseName() const {
  switch (phase_) {
    case Phase::Idle: return "";
    case Phase::InitSingle: return "シングルコア: 群衆を配置しています";
    case Phase::WarmSingle: return "シングルコア: ウォームアップ";
    case Phase::RunSingle: return "シングルコア: 計測中";
    case Phase::InitMulti: return "マルチコア: 群衆を配置しています";
    case Phase::WarmMulti: return "マルチコア: ウォームアップ";
    case Phase::RunMulti: return "マルチコア: 全コアで計測中";
    case Phase::Done: return "完了";
  }
  return "";
}

}  // namespace ob
