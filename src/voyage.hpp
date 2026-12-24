#pragma once
#include "voyage_camera.hpp"
#include "voyage_swim.hpp"

namespace tank::voyage {
// The simulation owns all time-dependent state. Rendering and repeated captures
// can sample it without advancing either the rig springs or the camera.
struct Journey {
    struct Snapshot {
        Swimmer swimmer;
        TurtleRigState rig;
        CameraView camera{};
    };
    Swimmer swimmer;
    TurtleRigState rig;
    Director director;
    CameraView camera{};
    Snapshot previous{};
    bool hasPrevious = false;
    float distance = 1.f;
    float orbit = 0.f;
    bool dragging = false;

    explicit Journey(uint32_t seed = 42) : swimmer(spawnSwimmer(seed)), director(seed) {
        update(0);
    }
    void update(float dt) {
        if (dt > 0) {
            previous = {swimmer, rig, camera};
            hasPrevious = true;
            step(swimmer, {}, dt);
        }
        if (!dragging)
            orbit *= std::exp(-dt * 1.6f);
        director.tuning.orbitOffset = orbit;
        Subject subject{swimmer.position, swimmer.velocity(), swimmer.yaw, distance, swimmer.yawRate, swimmer.glide};
        camera = director.update(subject, dt > 0 ? swimmer.lastRebase : V3{}, 1.f, dt,
                                 [&](float x, float z) { return swimmer.floorAt(x, z).height; });
        rig.update(swimmer, dt);
        if (dt <= 0 && camera.cutThisFrame)
            hasPrevious = false;
    }
    Journey interpolated(float fraction) const {
        fraction = clamp(fraction);
        if (!hasPrevious || fraction >= 1.f)
            return *this;
        Journey out = *this;
        V3 rebase = swimmer.lastRebase;
        const auto &ps = previous.swimmer;
        out.swimmer.position = lerp(ps.position + rebase, swimmer.position, fraction);
        out.swimmer.yaw = wrapAngle(ps.yaw + wrapAngle(swimmer.yaw - ps.yaw) * fraction);
        out.swimmer.pitch = mix(ps.pitch, swimmer.pitch, fraction);
        out.swimmer.bank = mix(ps.bank, swimmer.bank, fraction);
        out.swimmer.speed = mix(ps.speed, swimmer.speed, fraction);
        out.swimmer.yawRate = mix(ps.yawRate, swimmer.yawRate, fraction);
        out.swimmer.pitchRate = mix(ps.pitchRate, swimmer.pitchRate, fraction);
        out.swimmer.phase = mix(ps.phase, swimmer.phase, fraction);
        out.swimmer.glide = mix(ps.glide, swimmer.glide, fraction);
        out.swimmer.time = mix(ps.time, swimmer.time, fraction);
        out.rig.headYaw.value = mix(previous.rig.headYaw.value, rig.headYaw.value, fraction);
        out.rig.headPitch.value = mix(previous.rig.headPitch.value, rig.headPitch.value, fraction);
        out.rig.rudderYaw.value = mix(previous.rig.rudderYaw.value, rig.rudderYaw.value, fraction);
        if (!camera.cutThisFrame) {
            const auto &pc = previous.camera;
            out.camera.eye = lerp(pc.eye + rebase, camera.eye, fraction);
            out.camera.aim = lerp(pc.aim + rebase, camera.aim, fraction);
            out.camera.up = norm(lerp(pc.up, camera.up, fraction));
            out.camera.fovY = mix(pc.fovY, camera.fovY, fraction);
            out.camera.view = M4::lookAt(out.camera.eye, out.camera.aim, out.camera.up);
            out.camera.proj = M4::perspective(out.camera.fovY, 1.f, .05f, 400.f);
        }
        return out;
    }
    void select(Shot shot, bool cut) {
        director.tuning.forced = shot;
        director.requestShot(shot, cut);
        update(0);
    }
    void cinematic(bool enabled, bool paused = false) {
        if (enabled)
            director.resume();
        else {
            director.tuning.autoDirect = false;
            select(Shot::HighChase, paused);
        }
    }
};
} // namespace tank::voyage
