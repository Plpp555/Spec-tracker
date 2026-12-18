#include "assets/rig.h"

namespace ob {

static const WeaponDef kDefs[W_COUNT] = {
    {"none", {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}, false, 1.f, 1, 0.f, 0.f, 0.f, 0.f, 0.f},
    // rifle: 5.56 mm style assault rifle
    {"rifle", {0.f, 0.045f, 0.34f}, {0.f, 0.075f, 0.66f}, {0.f, 0.03f, -0.30f}, {0.03f, 0.09f, 0.10f}, true, 0.09f, 3, 160.f, 0.014f, 1.f, 5.0f, 0.2f},
    // light machine gun
    {"lmg", {0.f, 0.03f, 0.38f}, {0.f, 0.08f, 0.78f}, {0.f, 0.03f, -0.32f}, {0.03f, 0.09f, 0.10f}, true, 0.075f, 8, 220.f, 0.020f, 1.0f, 7.0f, 0.25f},
    // pump shotgun
    {"shotgun", {0.f, 0.03f, 0.36f}, {0.f, 0.06f, 0.70f}, {0.f, 0.02f, -0.32f}, {0.03f, 0.08f, 0.10f}, true, 0.90f, 1, 40.f, 0.060f, 2.5f, 8.0f, 0.f},
    // hunting rifle with scope
    {"hunting", {0.f, 0.03f, 0.36f}, {0.f, 0.065f, 0.74f}, {0.f, 0.02f, -0.34f}, {0.03f, 0.08f, 0.10f}, true, 1.30f, 1, 200.f, 0.006f, 2.2f, 6.0f, 0.f},
    {"pistol", {0, 0, 0}, {0.f, 0.06f, 0.18f}, {0, 0, -0.05f}, {0.03f, 0.07f, 0.06f}, false, 0.35f, 1, 35.f, 0.030f, 0.5f, 2.5f, 0.f},
};

const WeaponDef& weaponDef(WeaponType t) { return kDefs[t < W_COUNT ? t : 0]; }

}  // namespace ob
