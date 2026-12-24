#include "swimmer.hpp"

namespace tank {
namespace {
using swimmer::Frame;
using swimmer::turn;
enum Joint {
    Root,
    Shell,
    Neck,
    Head,
    RudderL,
    RudderR,
    ShoulderL,
    PaddleL,
    TipL,
    ShoulderR,
    PaddleR,
    TipR,
    JointCount
};
using Skin = swimmer::Skin<JointCount, 3>;

// X is a fraction of tank width. Y and Z are offsets from the centre of the water column.
// Stay in the distant water except for one arc under the canopy opening.
// The central spline knot pulls the shell up to Z = -122 at the apex.
V3 path(float progress, float width, float direction) {
    static const V3 route[] = {
        {-.97f, 155, -525}, {-.79f, 74, -516}, {-.61f, -22, -507}, {-.43f, -120, -494}, {-.26f, -85, -462},
        {-.11f, 46, -284}, {0, 81, -41},      {.11f, -24, -284},  {.26f, -138, -462},  {.43f, -94, -494},
        {.61f, 48, -507},   {.79f, 74, -516},  {.97f, 24, -525}};
    float s = clamp(progress) * (std::size(route) - 3);
    int i = std::min(int(s), int(std::size(route)) - 4);
    float u = s - i, v = 1 - u;
    V3 p = (route[i] * (v * v * v) + route[i + 1] * (4 - 6 * u * u + 3 * u * u * u) +
            route[i + 2] * (4 - 6 * v * v + 3 * v * v * v) + route[i + 3] * (u * u * u)) *
           (1.f / 6);
    p.x *= width * direction;
    return p;
}
} // namespace

TurtlePass Simulation::turtlePass(float ageOffset) const {
    TurtlePass pass;
    float direction = turtle.key & 1 ? 1.f : -1.f;
    float progress = (turtle.age + ageOffset) / turtle.duration;
    // Speed peaks just after each downstroke and eases off
    // while the flippers feather forward and hold out for the glide.
    pass.phase = 2 * pi * (10 * progress + .14f * std::sin(4 * pi * progress));
    progress += .003f * (1.f - std::cos(pass.phase));
    pass.centre = path(progress, width, direction);
    pass.forward = norm(path(progress + .002f, width, direction) - path(progress - .002f, width, direction));
    pass.bank =
        direction * (.21f + .34f * std::sin(5 * pi * progress - .55f) + .13f * std::sin(8 * pi * progress));
    pass.size = 150.f * std::min(1.f, width / 1400.f);
    pass.p = schoolProjection(pass.centre, width);
    return pass;
}

void Scene::turtle() {
    auto pass = sim->turtlePass(subTickOffset());
    if (pass.p.x < -pass.reach() || pass.p.x > sim->width + pass.reach())
        return;
    static const Skin skin = Skin::load("turtle.mesh", 0x31525554);
    if (skin.points.empty())
        return;

    V3 f = pass.forward;
    V3 side = norm(V3{-f.z, 0, f.x});
    V3 up{f.y * side.z, f.z * side.x - f.x * side.z, -f.y * side.x};
    turn(up, side, pass.bank);
    Frame shell{f, up, side, {}};
    turn(shell.x, shell.y, .025f * std::cos(pass.phase - .8f));
    std::array<Frame, JointCount> bones;
    bones[Root] = bones[Shell] = shell;
    Frame neck = shell;
    turn(neck.x, neck.y, -.11f + .06f * std::sin(pass.phase + .6f));
    turn(neck.x, neck.z, .23f * pass.bank);
    swimmer::attach(bones, skin, Neck, Shell, neck);
    turn(neck.x, neck.y, .055f);
    swimmer::attach(bones, skin, Head, Neck, neck);
    for (int s : {-1, 1}) {
        Frame rear = shell;
        turn(rear.x, rear.z, .26f * pass.bank + .08f * s);
        turn(rear.x, rear.y, .14f * s * pass.bank + .06f * std::sin(pass.phase - .9f));
        swimmer::attach(bones, skin, s < 0 ? RudderL : RudderR, Shell, rear);

        // Shoulder, paddle and flexible tip trace a shallow figure eight.
        // Let the tip trail on each reversal, and feather the blade on recovery.
        int first = s < 0 ? ShoulderL : ShoulderR;
        for (int j = 0; j < 3; ++j) {
            float phase = pass.phase - j * .31f + .09f * s * pass.bank;
            // Quick power stroke, then coast with the paddles extended.
            phase += .55f * std::sin(phase - .5f * pi);
            float flap = (.57f + .075f * j) * std::cos(phase) - .09f;
            float sweep = .2f - .3f * std::cos(phase - .44f);
            Frame fin = shell;
            turn(fin.x, fin.z, s * sweep);
            turn(fin.y, fin.z, -s * flap * (1.f + .21f * s * pass.bank));
            turn(fin.x, fin.y, -.39f * std::sin(phase));
            swimmer::attach(bones, skin, first + j, j ? first + j - 1 : Shell, fin);
        }
    }
    swimmer::draw(mesh, *cam, skin, bones, pass.centre, pass.size);
}
} // namespace tank
