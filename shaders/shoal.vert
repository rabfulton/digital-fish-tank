#version 450
#include "sardine_shape.glsl"
layout(location=0) in vec4 positionSizeModel;
layout(location=1) in vec4 pose; // yaw, pitch, swim drive, phase
layout(location=2) in vec4 tint;
layout(push_constant) uniform Params {vec4 screen; vec4 camera; vec4 settings; vec4 biome;} p;
layout(location=0) out vec3 skin;
layout(location=1) out vec3 normal;
layout(location=2) flat out vec4 pigment;
layout(location=3) flat out int reef;

void main() {
    reef = int(positionSizeModel.w == 1.); // FishModel::Reef
    float yaw = pose.x, pitch = pose.y, drive = pose.z, beat = pose.w;
    vec3 xyz, n;
    swimmingFish(beat, (.032 + .12*drive) * (reef == 1 ? 1.4 : 1.), xyz, n, skin);
    // Open Voyage's deeper body and wider flanks. Keep the eye round.
    vec3 shape = reef == 1 ? vec3(1., 1.65, 1.6) : vec3(1.);
    xyz *= shape;
    skin.y *= shape.y;
    n /= shape;

    // Turn through the camera-facing pose without flipping the belly.
    vec3 forward = vec3(cos(pitch)*cos(yaw), sin(pitch)*cos(yaw), sin(yaw));
    vec3 down = vec3(-sin(pitch), cos(pitch), 0.);
    vec3 flank = cross(forward, down);
    float bank = .32*sin(yaw) + (.085 + .13*drive)*sin(beat);
    mat3 frame = mat3(forward, down*cos(bank) + flank*sin(bank), flank*cos(bank) - down*sin(bank));
    normal = frame*n;
    pigment = tint;
    vec2 world = positionSizeModel.xy + (frame*xyz).xy * positionSizeModel.z;
    gl_Position = vec4(2.*(world-p.camera.xy)/p.camera.zw, 0., 1.);
}
