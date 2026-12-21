#pragma once
// Cinematic camera director for the Open Voyage biome.
//
// The camera is never pinned to the subject. Each shot defines an *ideal* eye
// and aim point in a lazily-smoothed heading frame; the real eye hangs off that
// ideal on an under-damped spring (slight overshoot = "camera on a bungee"),
// the aim point follows on a faster critically-damped spring, and a framing
// guard tightens the aim when the subject drifts toward the frame edge.
// Shots change every ~10-25 s by either a slow drift (springs carry the camera
// to the new rig) or a hard cut (documentary style), chosen per transition.
#include "voyage_math.hpp"
#include "voyage_terrain.hpp"
#include <cstdint>
#include <optional>
#include <string_view>
#include <type_traits>

namespace tank::voyage {

enum class Shot { HighChase, TopDown, SideTrack, LowQuarter, Orbit, FlyBy, Count };
constexpr std::string_view shotName(Shot s) {
    constexpr std::string_view names[] = {"high-chase",  "top-down", "side-track",
                                          "low-quarter", "orbit",    "fly-by"};
    return names[int(s)];
}

constexpr std::optional<Shot> parseShot(std::string_view name) {
    for (int i = 0; i < int(Shot::Count); ++i)
        if (name == shotName(Shot(i)))
            return Shot(i);
    return {};
}

struct ShotSpec {
    V3 offset; // ideal eye, heading frame (x fwd, y up, z right), in subject lengths
    V3 aim;    // look target offset, heading frame, in subject lengths
    float fovDeg;
    float dutch;     // roll, radians
    float eyeHz;     // bungee natural frequency
    float eyeZeta;   // bungee damping ratio (<1 overshoots)
    float aimSmooth; // seconds
    float minDuration, maxDuration;
    float orbitRate; // rad/s around the subject (Orbit), 0 otherwise
    float weight;    // selection weight
    bool cuttable;   // may be entered with a hard cut
};
const ShotSpec &shotSpec(Shot s);

struct Subject {
    V3 position; // local coords
    V3 velocity;
    float yaw;    // heading about +Y
    float length; // metres nose-to-tail, scales the whole rig
};

struct CameraView {
    V3 eye, aim, up;
    float fovY; // radians
    M4 view, proj;
    Shot shot;
    bool cutThisFrame;
};

struct DirectorTuning {
    float orbitOffset = 0;
    float cutChance = .35f;  // probability a transition is a cut (if both shots allow)
    float handheld = 1.f;    // 0 = locked-off, 1 = gentle diver sway
    float headingLag = 2.2f; // s; how lazily the rig swings round after turns
    float clearance = 1.f;   // m above seabed for the eye
    bool autoDirect = true;  // false = stay on `forced` shot
    Shot forced = Shot::HighChase;
};

class Director {
  public:
    explicit Director(uint32_t seed = 1);
    // `rebase` is Swimmer::lastRebase; `floorAt` samples voyage::seabed in local coords.
    template <typename FloorFn>
    CameraView update(const Subject &subject, V3 rebase, float aspect, float dt, FloorFn &&floorAt);
    void requestShot(Shot s, bool cut); // remote control / UI hook
    Shot current() const { return shot; }

    DirectorTuning tuning;

  private:
    uint32_t rng;
    Shot shot = Shot::HighChase;
    float shotTime = 0, shotDuration = 16, side = 1, orbitAngle = 0, time = 0;
    bool initialised = false, pendingCut = false;
    int pendingShot = -1;
    V3 flyAnchor{}, lastUp{};
    float flyDistance = 1.f;
    Spring<float> headingYaw, fov, dutch, framingBoost;
    Bungee<V3> eye;
    Spring<V3> aim, up;

    float random();
    Shot pickNext();
    bool beginShot(Shot next, const Subject &subject, bool cut); // returns whether it cut
    V3 idealEye(const Subject &subject, float yaw) const;
    V3 idealAim(const Subject &subject, float yaw) const;
    CameraView finish(const Subject &subject, float aspect, float dt, bool cut,
                      float (*floorAt)(void *, float, float), void *ctx);
};

// ---- template glue: keeps Director free of std::function in the hot path.
template <typename FloorFn>
CameraView Director::update(const Subject &subject, V3 rebase, float aspect, float dt, FloorFn &&floorAt) {
    time += dt;
    // Floating-origin shift: move every world-space quantity with the world.
    eye.value += rebase;
    aim.value += rebase;
    flyAnchor += rebase;
    bool cut = false;
    if (!initialised) {
        initialised = true;
        headingYaw.reset(subject.yaw);
        beginShot(shot, subject, true);
        cut = true;
    }
    shotTime += dt;
    if (pendingShot >= 0) {
        cut = beginShot(Shot(pendingShot), subject, pendingCut);
        pendingShot = -1;
    } else if ((tuning.autoDirect || shot == Shot::FlyBy) && shotTime > shotDuration) {
        Shot next = tuning.autoDirect ? pickNext() : Shot::FlyBy;
        bool doCut = shotSpec(shot).cuttable && shotSpec(next).cuttable && random() < tuning.cutChance;
        cut = beginShot(next, subject, doCut);
    } else if (!tuning.autoDirect && shot != tuning.forced) {
        cut = beginShot(tuning.forced, subject, false);
    }
    auto thunk = [](void *ctx, float x, float z) {
        return (*static_cast<std::remove_reference_t<FloorFn> *>(ctx))(x, z);
    };
    return finish(subject, aspect, dt, cut, thunk, const_cast<void *>(static_cast<const void *>(&floorAt)));
}
} // namespace tank::voyage
