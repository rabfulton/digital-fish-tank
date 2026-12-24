#pragma once
// Open Voyage biome: one hero swimmer travelling over an endless seabed.
// Simulation side only (no Vulkan). Renderer consumes VoyageFrame.
#include "voyage_math.hpp"
#include "voyage_terrain.hpp"
#include <array>
#include <cstdint>
#include <span>

namespace tank::voyage {

// ---------------------------------------------------------------- locomotion
struct SwimTuning {
    float cruiseSpeed = .75f;  // m/s mean; the background scroll speed
    float strokePeriod = 3.3f; // s per full flipper cycle (green turtle 2.5..4)
    float minAltitude = 1.4f;  // m above seabed (shell centre)
    float maxAltitude = 4.5f;
    float maxPitch = .38f;      // rad
    float maxBank = .55f;       // rad
    float wanderYawRate = .10f; // rad/s peak meander
    float lookAhead = 5.f;      // m, terrain probe distance
};

struct Swimmer {
    // State in LOCAL coordinates (see voyage_terrain.hpp floating origin).
    V3 position{0, 3, 0};
    float yaw = 0, pitch = 0, bank = 0; // heading about +Y, nose-up, roll-right
    float speed = .7f;
    float yawRate = 0, pitchRate = 0;
    float phase = 0; // stroke phase, radians, monotonic
    float glide = 0; // 0..1, >0 while the animal holds a long glide
    float time = 0;
    float seed = 0;
    int64_t originCellsX = 0, originCellsZ = 0;
    V3 lastRebase{}; // shift applied this step (camera must add it too)

    Quat orientation() const;
    V3 forward() const { return orientation().forward(); }
    V3 velocity() const { return forward() * speed; }
    // Wrapped origin offset for terrain lookups / shader push constants.
    float originX() const;
    float originZ() const;
    SeabedSample floorAt(float x, float z) const { return seabed(x, z, originX(), originZ()); }
};

Swimmer spawnSwimmer(uint32_t seed, const SwimTuning &tune = {});
void step(Swimmer &s, const SwimTuning &tune, float dt);

// ---------------------------------------------------------------- turtle rig
// Joint order matches research/creatures/green_turtle/v001 and src/turtle.cpp.
enum TurtleJoint {
    TRoot,
    TShell,
    TNeck,
    THead,
    TRudderL,
    TRudderR,
    TShoulderL,
    TPaddleL,
    TTipL,
    TShoulderR,
    TPaddleR,
    TTipR,
    TurtleJointCount
};
constexpr std::array<int, TurtleJointCount> turtleParent = {
    -1, TRoot, TShell, TNeck, TShell, TShell, TShell, TShoulderL, TPaddleL, TShell, TShoulderR, TPaddleR};

// Secondary-motion state that must persist between frames (lagging head etc).
struct TurtleRigState {
    void update(const Swimmer &s, float dt);
    Spring<float> headYaw, headPitch, rudderYaw;
};

// Skinning matrices in MODEL space (mesh units, bind pose = identity), ready to
// upload as mat4[TurtleJointCount]. `pivots` are joint pivots in mesh units.
std::array<M4, TurtleJointCount> turtlePose(const Swimmer &s, const TurtleRigState &rig,
                                            std::span<const V3, TurtleJointCount> pivots);
} // namespace tank::voyage
