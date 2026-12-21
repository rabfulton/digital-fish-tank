#pragma once
// Cinematic camera director for the Open Voyage biome.
//
// The camera is never pinned to the subject. Each shot defines an *ideal* eye
// and aim point in a lazily-smoothed heading frame; the real eye hangs off that
// ideal on an under-damped spring (slight overshoot = "camera on a bungee"),
// the aim point follows on a faster critically-damped spring, and a framing
// guard tightens the aim when the subject drifts toward the frame edge.
// Cinematic changes glide between rigs. Explicit cuts are reserved for setup,
// paused previews and callers that request an immediate angle.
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
};
const ShotSpec &shotSpec(Shot s);

struct Subject {
    V3 position; // local coords
    V3 velocity;
    float yaw;    // heading about +Y
    float length; // metres nose-to-tail, scales the whole rig
    float yawRate = 0;
    float glide = 0; // 0..1, flippers held out between strokes
};

struct CameraView {
    V3 eye, aim, up;
    float fovY; // radians
    M4 view, proj;
    Shot shot;
    bool cutThisFrame;
};

// Target average in simulation seconds. Brief passes keep their own timing.
constexpr int minShotSeconds = 8, defaultShotSeconds = 16, maxShotSeconds = 40;

constexpr uint32_t allViews = (1u << int(Shot::Count)) - 1u;

struct DirectorTuning {
    float orbitOffset = 0;
    float handheld = 1.f;    // 0 = locked-off, 1 = gentle diver sway
    float headingLag = 2.2f; // s; how lazily the rig swings round after turns
    float clearance = 1.f;   // m above seabed for the eye
    int shotSeconds = defaultShotSeconds;
    uint32_t viewMask = allViews;
    bool viewEnabled(Shot s) const { return viewMask & (1u << int(s)); }
    void toggleView(Shot s) {
        auto changed = viewMask ^ (1u << int(s));
        if (changed)
            viewMask = changed;
    }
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
    float duration() const;
    void resume();

    DirectorTuning tuning;

  private:
    uint32_t rng;
    Shot shot = Shot::HighChase;
    float shotTime = 0, shotDuration = defaultShotSeconds, side = 1, orbitAngle = 0, time = 0;
    bool initialised = false, pendingCut = false;
    int pendingShot = -1;
    bool manualOverride = false; // explicit selections get a full interval even outside the view list
    // Keep the interpolated target in the swimmer's heading frame. A new
    // request can interrupt a glide without jumping to either endpoint.
    struct Rig {
        V3 offset, aim;
        float fov, dutch, eyeHz, zeta, aimSmooth, overhead;
    };
    Rig rig{}, start{};
    Shot prevShot = Shot::HighChase;
    float blendTime = 0, blendDuration = 0, passReach = 0, rollRate = 0;
    V3 lastUp{};
    Spring<V3> shellPush;
    Spring<float> fitFov;
    Spring<float> lift; // smoothed seabed clearance correction
    Spring<float> headingYaw, fov, dutch, framingBoost;
    Bungee<V3> eye;
    Spring<V3> aim;

    float random();
    Shot pickNext(const Subject &subject);
    void beginShot(Shot next, const Subject &subject, bool cut);
    Rig targetRig() const;
    CameraView finish(const Subject &subject, float aspect, float dt, bool cut,
                      float (*floorAt)(void *, float, float), void *ctx);
};

// ---- template glue: keeps Director free of std::function in the hot path.
template <typename FloorFn>
CameraView Director::update(const Subject &subject, V3 rebase, float aspect, float dt, FloorFn &&floorAt) {
    time += dt;
    eye.value += rebase;
    aim.value += rebase;
    shotTime += dt;
    bool cut = !initialised;
    if (pendingShot >= 0 || !initialised) {
        cut = cut || pendingCut;
        beginShot(pendingShot >= 0 ? Shot(pendingShot) : shot, subject, cut);
        manualOverride = pendingShot >= 0 && !tuning.viewEnabled(shot);
        initialised = true;
        pendingShot = -1;
    } else if (!tuning.autoDirect && shot != tuning.forced) {
        beginShot(tuning.forced, subject, false);
    } else if ((tuning.autoDirect || shot == Shot::FlyBy) &&
               (shotTime >= duration() || (tuning.autoDirect && !tuning.viewEnabled(shot) && !manualOverride))) {
        Shot next = tuning.autoDirect ? pickNext(subject) : Shot::FlyBy;
        // A held fly-by needs a new approach, even if it is the only view.
        if (next == shot && shot != Shot::FlyBy)
            shotTime = 0;
        else
            beginShot(next, subject, false);
    }
    auto thunk = [](void *ctx, float x, float z) {
        return (*static_cast<std::remove_reference_t<FloorFn> *>(ctx))(x, z);
    };
    return finish(subject, aspect, dt, cut, thunk, const_cast<void *>(static_cast<const void *>(&floorAt)));
}
} // namespace tank::voyage
