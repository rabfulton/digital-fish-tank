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

// CT3 shot graph: how to get from one shot to the next.
enum class TransitionKind { Glide, Cut, Soft };
constexpr TransitionKind transitionKind(Shot from, Shot to) {
    using K = TransitionKind;
    constexpr K G = K::Glide, C = K::Cut, S = K::Soft;
    // columns: HighChase TopDown SideTrack LowQuarter Orbit FlyBy
    constexpr K t[6][6] = {{G, G, G, C, G, S}, {G, G, C, S, G, S}, {G, C, G, G, G, C},
                           {C, S, G, G, G, S}, {G, G, G, G, G, S}, {C, S, C, S, S, G}};
    return t[int(from)][int(to)];
}

struct Subject {
    V3 position; // local coords
    V3 velocity;
    float yaw;    // heading about +Y
    float length; // metres nose-to-tail, scales the whole rig
    float strokePhase = 0; // swimmer stroke phase, 0..2pi; the power downstroke starts at 0 (cut-on-action)
};

struct CameraView {
    V3 eye, aim, up;
    float fovY; // radians
    M4 view, proj;
    Shot shot;
    bool cutThisFrame;
    bool softCut = false; // this frame is a cut that gets a dip in post
    float dip = 0;        // 0..1 fade toward water colour (soft cuts: fade out, cut, fade in)
    float whip = 0;       // 0..1 short directional blur right after a hard cut
};

// Nominal cinematic shot length in simulation seconds. The shot graph
// retains its own duration ranges and can wait for the next downstroke.
constexpr int minShotSeconds = 8, defaultShotSeconds = 16, maxShotSeconds = 40;

struct DirectorTuning {
    float orbitOffset = 0;
    float cutChance = .35f;  // probability a transition is a cut (if both shots allow)
    float handheld = 1.f;    // 0 = locked-off, 1 = gentle diver sway
    float headingLag = 2.2f; // s; how lazily the rig swings round after turns
    float clearance = 1.f;   // m above seabed for the eye
    int shotSeconds = defaultShotSeconds;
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
    // CT3/CT4: a cut chosen by the shot graph waits for the next downstroke.
    bool deferred = false, deferredSoft = false, lastWasCut = false, thisSoft = false;
    Shot deferredShot = Shot::HighChase, olderShot = Shot::HighChase;
    float deferredTime = 0, lastPhase = 0, cutAge = 99;
    bool lastCutSoft = false;
    V3 flyAnchor{}, lastUp{};
    float flyDistance = 1.f;
    // CT2 glide: while `blending`, the ideal rig is a smootherstep blend (in
    // spherical coords around the subject) from the previous shot's rig to the new one.
    bool blending = false;
    Shot prevShot = Shot::HighChase;
    float prevSide = 1, prevOrbit = 0, blendTime = 0, blendDuration = 4;
    Spring<V3> shellPush;
    Spring<float> fitFov;
    Spring<float> lift; // smoothed seabed clearance correction
    Spring<float> headingYaw, fov, dutch, framingBoost;
    Bungee<V3> eye;
    Spring<V3> aim, up;

    float random();
    Shot pickNext();
    bool beginShot(Shot next, const Subject &subject, bool cut); // returns whether it cut
    V3 idealEyeFor(Shot sh, float sd, float orbit, const Subject &subject, float yaw) const;
    V3 idealEye(const Subject &subject, float yaw) const { return idealEyeFor(shot, side, orbitAngle, subject, yaw); }
    V3 idealAimFor(Shot sh, const Subject &subject, float yaw) const;
    V3 idealAim(const Subject &subject, float yaw) const { return idealAimFor(shot, subject, yaw); }
    CameraView finish(const Subject &subject, float aspect, float dt, bool cut,
                      float (*floorAt)(void *, float, float), void *ctx);
};

// ---- template glue: keeps Director free of std::function in the hot path.
template <typename FloorFn>
CameraView Director::update(const Subject &subject, V3 rebase, float aspect, float dt, FloorFn &&floorAt) {
    time += dt;
    thisSoft = false;
    // Floating-origin shift: move every world-space quantity with the world.
    eye.value += rebase;
    aim.value += rebase;
    flyAnchor += rebase;
    bool cut = false, firstFrame = false;
    if (!initialised) {
        firstFrame = true;
        initialised = true;
        headingYaw.reset(subject.yaw);
        beginShot(shot, subject, true);
        cut = true;
    }
    shotTime += dt;
    if (pendingShot >= 0) {
        cut = beginShot(Shot(pendingShot), subject, pendingCut);
        pendingShot = -1;
    } else if (deferred && tuning.autoDirect && shotTime > duration()) {
        // Cut on action: fire at the start of the next power downstroke (max 1.5 s wait).
        deferredTime += dt;
        if ((std::fmod(subject.strokePhase, 2 * pi) < lastPhase || deferredTime > 1.5f)) {
            deferred = false;
            cut = beginShot(deferredShot, subject, true);
            lastWasCut = true;
            thisSoft = deferredSoft;
        }
    } else if ((tuning.autoDirect || shot == Shot::FlyBy) && shotTime > duration()) {
        Shot next = tuning.autoDirect ? pickNext() : Shot::FlyBy;
        TransitionKind kind = transitionKind(shot, next);
        if (kind != TransitionKind::Glide && lastWasCut)
            kind = TransitionKind::Glide; // never two cuts in a row
        if (kind == TransitionKind::Glide || !shotSpec(next).cuttable) {
            cut = beginShot(next, subject, false);
            lastWasCut = cut;
        } else {
            deferred = true, deferredShot = next, deferredSoft = kind == TransitionKind::Soft, deferredTime = 0;
        }
        if (!deferred) {
            thisSoft = false;
        }
    } else {
        // Lengthening the interval can withdraw a queued automatic cut.
        deferred = false;
        if (!tuning.autoDirect && shot != tuning.forced)
            cut = beginShot(tuning.forced, subject, false);
    }
    auto thunk = [](void *ctx, float x, float z) {
        return (*static_cast<std::remove_reference_t<FloorFn> *>(ctx))(x, z);
    };
    lastPhase = std::fmod(subject.strokePhase, 2 * pi);
    CameraView view = finish(subject, aspect, dt, cut, thunk, const_cast<void *>(static_cast<const void *>(&floorAt)));
    view.softCut = cut && thisSoft;
    // Post cues (CT5): soft cuts dip to water colour, hard cuts get a brief whip blur.
    if (cut && !firstFrame) {
        cutAge = 0;
        lastCutSoft = thisSoft;
    } else {
        cutAge += dt;
    }
    // No colour fade: it read as jarring. `dip` stays 0 (kept for API/shader compatibility).
    if (cutAge < .18f)
        view.whip = 1.f - cutAge / .18f;
    return view;
}
} // namespace tank::voyage
