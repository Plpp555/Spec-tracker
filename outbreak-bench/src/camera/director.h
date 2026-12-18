// Outbreak Bench - cinematic director: shot list, camera rigs, time of day, weather, slow motion and scripted events.
//
// The whole film is a pure function of the frame number and of the (deterministic) simulation state, so every device
// renders exactly the same sequence of images no matter how fast it runs.
#pragma once

#include "gfx/renderer.h"
#include "sim/sim.h"

namespace ob {

struct ShotInfo {
  const char* nameJa;
  const char* nameEn;
  float start, end;  // seconds on the director clock
};

struct DirectorFrame {
  CameraState cam;
  Environment env;
  PostParams post;
  float night = 0.f;      // RenderParams::night (street lamps, neon, search light beams)
  float wet = 0.f;        // RenderParams::wet
  float timeScale = 1.f;  // simulation speed multiplier for the next step
  bool cut = false;       // first frame of a new shot
  int shot = 0;
  float shotTime = 0.f;
  float focalMm = 35.f;
  const char* caption = nullptr;  // UTF-8 subtitle of the shot (may be null)
  const char* captionSub = nullptr;
  float captionAlpha = 0.f;
  float titleAlpha = 0.f;  // opening title card
  float endAlpha = 0.f;    // closing card (score is drawn by the application)
};

class Director {
 public:
  static constexpr float kDuration = 102.f;  // seconds on the director clock (= 3060 frames at 30 fps)

  void reset();
  // Call once per frame before Sim::step(): advances the clock, fires scripted events, returns the sim time scale.
  float preStep(Sim& sim, float dt);
  // Call after Sim::step(): evaluates camera, environment and post processing for this frame.
  void compose(const Sim& sim);
  // Menu backdrop: slow handheld drift behind the line at dusk. Does not use or advance the film clock.
  void composeMenu(const Sim& sim, float time);

  const DirectorFrame& frame() const { return f_; }
  float time() const { return t_; }
  // half a frame of slack: the clock is a float sum of 3060 steps and must end after exactly 3060 frames
  bool finished() const { return t_ >= kDuration - 0.5f / 30.f; }
  float progress() const { return t_ / kDuration; }

  static int shotCount();
  static const ShotInfo& shotInfo(int i);
  static int shotAt(float t);

 private:
  struct Rig {
    Vec3 pos, target;
    float focal = 35.f;
    float roll = 0.f;
    float focus = -1.f;  // metres; <= 0: distance to the target
    float dof = 0.f;     // depth of field strength (0 = off)
    float shake = 0.f;   // handheld amount
  };
  void finishCamera(Rig& r, const Sim& sim);
  void environment(const Sim& sim);

  float t_ = 0.f;
  int lastShot_ = -1;
  bool firedTank_ = false, startedHero_ = false, breached_ = false;
  float lastTimeScale_ = 1.f;
  DirectorFrame f_;
};

}  // namespace ob
