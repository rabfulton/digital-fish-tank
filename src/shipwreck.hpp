#pragma once
// 3D Shipwreck biome ("The Shipwreck" — MV Hebat Allah):
//   * Monumental 37m sunken freighter resting on rippled Red Sea sand at ~26m depth.
//   * Layered Blacktip Reef Shark ecosystem (hero patrol pack + high distant wheeling sharks),
//     all 11-bone carangiform-rigged and guided by the wreck's exact 3D distance field.
//   * Hundreds of small reef fish sheltering inside the open cargo holds, beneath the bridge
//     overhangs, bow flare, stern counter and foremast — spilling out into sunbeams when clear
//     and compressing tightly back into dark steel shelter as sharks glide past.
//   * Wreck-aware cinematic camera director sharing Open Voyage's shot controls and spring feel.
#include "shipwreck_mesh.hpp"
#include "voyage_camera.hpp"
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace tank::shipwreck {
using voyage::Bungee;
using voyage::CameraView;
using voyage::M4;
using voyage::Quat;
using voyage::Shot;
using voyage::Spring;

constexpr int kHeroSharks = 8;
constexpr int kDistantSharks = 14;
constexpr int kTotalSharks = kHeroSharks + kDistantSharks;
constexpr int kMaxSharks = 32;
constexpr int kShelterCount = 8;
constexpr int kFishCount = 720;
constexpr int kMaxFishCount = 1200;

enum class FishSpeciesMix { Mixed = 0, Anthias, Sweepers, Chromis };
enum class FishBehavior { Natural = 0, Bold, Sheltered };

struct PopulationConfig {
    int sharkCount = kTotalSharks; // 0..kMaxSharks
    float sharkSize = 1.f;         // 0.65..1.45
    int fishCount = kFishCount;    // 0..kMaxFishCount
    float fishSize = 1.f;          // 0.70..1.50
    FishSpeciesMix fishMix = FishSpeciesMix::Mixed;
    FishBehavior fishBehavior = FishBehavior::Natural;
    bool operator==(const PopulationConfig &) const = default;
};

enum SharkJoint {
    SRoot = 0,
    SChest,
    SHead,
    SPecL,
    SPecR,
    SSpine01,
    SSpine02,
    SSpine03,
    SSpine04,
    SPeduncle,
    STail
};
constexpr std::array<int, SharkJointCount> sharkParent = {-1, 0, 1, 1, 1, 1, 5, 6, 7, 8, 9};

struct Shark {
    V3 position{};
    float yaw{}, pitch{}, bank{};
    float speed{1.3f};
    float yawRate{}, pitchRate{};
    float phase{};
    float baseLength{2.1f}; // unscaled natural length
    float length{2.1f};     // metres snout-to-tail
    float tint{0.5f};       // subtle bronze/silver variation
    float orbitRadius{11.f};
    float orbitAspect{1.5f};
    float orbitAngle{};
    float orbitDir{1.f};
    float orbitSpeed{0.12f};
    float cruiseY{6.f};
    float seed{};
    V3 orbitCenter{};
    bool distant{false};
    float tailTurn{};       // smoothed lateral curvature for spine bend

    Quat orientation() const;
    V3 forward() const { return orientation().forward(); }
    V3 velocity() const { return forward() * speed; }
};

std::array<M4, SharkJointCount> sharkPose(const Shark &s, std::span<const V3, SharkJointCount> pivots);

struct ShelterPocket {
    V3 hidePos;      // shadowed cavity inside hold / under overhang
    V3 feedPos;      // sunlit water outside rail / above hold
    float hideRadius;
    float feedRadius;
    float threat{};  // 0 = calm (spilled out), 1 = shark nearby (tucked tight inside shelter)
    V3 lastThreatPos{};
};

struct ReefFish {
    V3 position{};
    V3 velocity{};
    V3 heading{1.f, 0.f, 0.f}; // persistent smooth unit orientation (pitch-bounded, zero flips!)
    float speed{0.55f};
    float baseSize{0.11f};
    float size{0.11f};
    float phase{};
    float seed{};
    float panic{};   // 0..1 wave-propagated individual alarm / tail-beat boost
    uint8_t pocket{};
    uint8_t naturalSpecies{}; // default Red Sea pocket species
    uint8_t species{};        // 0 = golden-copper anthias, 1 = silver glassy sweeper, 2 = blue-green chromis
};

// GPU instance layout for sheltering reef fish (32 bytes, tightly packed).
struct FishInstance {
    float x, y, z, size;
    float hx, hy, hz, meta; // smooth heading xyz, meta packs species + panic + phase
};
static_assert(sizeof(FishInstance) == 32);

struct Director {
    explicit Director(uint32_t seed = 42);
    CameraView update(std::span<const Shark> sharks,
                      const std::array<ShelterPocket, kShelterCount> &pockets,
                      const WreckSdf &sdf, float aspect, float dt);
    void requestShot(Shot s, bool cut);
    Shot current() const { return shot; }
    V3 eyeGoal() const { return curEyeGoal; }
    float duration() const;
    void resume();

    voyage::DirectorTuning tuning;
    float distance = 1.f;
    float orbit = 0.f;

  private:
    uint32_t rng;
    Shot shot = Shot::HighChase;
    Shot prevShot = Shot::HighChase;
    float shotTime = 0, shotDuration = voyage::defaultShotSeconds;
    float time = 0, blendTime = 0, blendDuration = 0;
    float orbitAngle = 0, side = 1;
    int focusShark = 0, focusPocket = 0;
    bool initialised = false, pendingCut = false, manualOverride = false;
    int pendingShot = -1;

    V3 startEye{}, startAim{}, curEyeGoal{}, curAimGoal{};
    float startFov = 0.8f, targetFov = 0.8f;
    V3 flyByBase{};
    V3 camFwd{1.f, 0.f, 0.f};
    V3 trackFwd{1.f, 0.f, 0.f};
    float broadside = -1.f;

    Bungee<V3> eye;
    Spring<V3> aim;
    Spring<float> fov, dutch;

    float random();
    Shot pickNext();
    void beginShot(Shot next, std::span<const Shark> sharks,
                   const std::array<ShelterPocket, kShelterCount> &pockets, const WreckSdf &sdf, bool cut);
    void computeGoals(Shot s, std::span<const Shark> sharks,
                      const std::array<ShelterPocket, kShelterCount> &pockets, float dt,
                      V3 &outEye, V3 &outAim, float &outFov);
};

struct World {
    struct Snapshot {
        std::vector<Shark> sharks;
        std::vector<ReefFish> fish;
        CameraView camera{};
        float time{};
    };

    uint32_t worldSeed = 42;
    PopulationConfig population{};
    std::vector<Shark> sharks;
    std::array<ShelterPocket, kShelterCount> pockets{};
    std::array<int, kShelterCount + 1> pocketOffsets{};
    std::vector<ReefFish> fish;
    Director director;
    CameraView camera{};
    Snapshot previous{};
    bool hasPrevious = false;
    float time = 0.f;
    float distance = 1.f;
    float orbit = 0.f;
    bool dragging = false;

    explicit World(uint32_t seed = 42);
    void applyPopulation(PopulationConfig next);
    int heroSharkCount() const;
    int distantSharkCount() const;
    void update(float dt);
    World interpolated(float fraction) const;
    void select(Shot shot, bool cut);
    void cinematic(bool enabled, bool paused = false);
    void buildFishInstances(std::vector<FishInstance> &out) const;
};
} // namespace tank::shipwreck
