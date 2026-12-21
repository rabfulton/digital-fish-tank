#pragma once
#include "voyage_camera.hpp"
#include "voyage_swim.hpp"

namespace tank::voyage {
// The simulation owns all time-dependent state. Rendering and repeated captures
// can sample it without advancing either the rig springs or the camera.
struct Journey {
    Swimmer swimmer;
    TurtleRigState rig;
    Director director;
    CameraView camera{};
    float distance = 1.f;
    float orbit = 0.f;
    bool dragging = false;

    explicit Journey(uint32_t seed = 42) : director(seed) {
        swimmer.seed = random01(seed) * 32.f;
        // Start above the reef crest, heading towards a channel.
        swimmer.position = {52, 0, -30};
        swimmer.position.y = swimmer.floorAt(swimmer.position.x, swimmer.position.z).height + 2.1f;
        update(0);
    }
    void update(float dt) {
        if (dt > 0)
            step(swimmer, {}, dt);
        if (!dragging)
            orbit *= std::exp(-dt * 1.6f);
        director.tuning.orbitOffset = orbit;
        Subject subject{swimmer.position, swimmer.velocity(), swimmer.yaw, distance, swimmer.yawRate, swimmer.glide};
        camera = director.update(subject, dt > 0 ? swimmer.lastRebase : V3{}, 1.f, dt,
                                 [&](float x, float z) { return swimmer.floorAt(x, z).height; });
        rig.update(swimmer, dt);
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
