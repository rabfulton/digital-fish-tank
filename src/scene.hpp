#pragma once
#include "palette.hpp"
#include "simulation.hpp"
namespace tank {
struct Vertex {
    float x, y, u, v, r, g, b, a;
};
static_assert(sizeof(Vertex) == 32);
struct Camera {
    V2 centre{worldW * .5f, worldH * .5f};
    V2 extent{worldW, worldH};
    float zoom = 1;
    int width = 1440, height = 900;
    float scale() const { return std::min(width / extent.x, height / extent.y) * zoom; }
    V2 screen(V2 p) const { return (p - centre) * scale() + V2{width * .5f, height * .5f}; }
    V2 world(V2 p) const { return (p - V2{width * .5f, height * .5f}) / scale() + centre; }
};
struct Mesh {
    std::vector<Vertex> vertices;
    void triangle(V2 a, V2 b, V2 c, Color ca, Color cb, Color cc);
    void triangle(V2 a, V2 b, V2 c, Color col) { triangle(a, b, c, col, col, col); }
    void line(V2 a, V2 b, float width, Color ca, Color cb);
    void line(V2 a, V2 b, float width, Color c) { line(a, b, width, c, c); }
    void disc(V2 p, float rx, float ry, Color centre, Color edge, float angle = 0, int segments = 24);
    void glow(V2 p, float radius, Color c);
    void rect(float x, float y, float w, float h, Color c);
};
struct Scene {
    Mesh mesh;
    void build(const Simulation &sim, const Camera &cam, int mode, bool currents, int selected = -1,
               int palette = 0);

  private:
    const Simulation *sim{};
    const Camera *cam{};
    int mode{};
    int palette{};
    std::vector<Mesh> parts;
    void line(V2 a, V2 b, float width, Color c);
    void glow(V2 p, float r, Color c);
    void disc(V2 p, float rx, float ry, Color c, Color edge, float angle = 0, int n = 24);
    void creature(const Creature &c);
    void shoalFish(const Creature &c, Color col);
    void plant(const Plant &p, bool background = false);
    void backgroundTerrain();
    void terrain();
    void iceCeiling(bool background);
    void chimney(const Chimney &ch);
    void grottoLayer(bool background);
    void reefLayer(bool background);
    void coral(const CoralColony &colony);
    void smokePlume(float opacity);
    void inkCloud(const InkCloud &cloud);
    void nutrients(int begin, int end);
    void snow(int begin, int end);
    void flowVectors();
    void overlay(int selected);
};
} // namespace tank
