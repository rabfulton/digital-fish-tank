#version 450
// The depth test selects the highest exposed point for each patch of bed.
layout(location=0) in vec3 pos;
layout(location=1) in vec3 surface;
layout(location=0) out vec4 relief;
void main() {
    relief = vec4(pos.y, max(surface.x, 0.), 0., 1.);
}
