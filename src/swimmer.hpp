#pragma once
#include "paths.hpp"
#include "scene.hpp"
#include <bit>
#include <fstream>

namespace tank::swimmer {
template <size_t Channels> struct SkinPoint {
    int16_t p[3];
    int8_t n[3];
    uint8_t color[Channels], joint[4], weight[4];
};
static_assert(sizeof(SkinPoint<1>) == 18 && sizeof(SkinPoint<3>) == 20 && sizeof(V3) == 12);
template <size_t JointCount, size_t Channels> struct Skin {
    std::array<V3, JointCount> pivot;
    std::vector<SkinPoint<Channels>> points;
    std::vector<uint16_t> indices;

    static Skin load(const char *file, uint32_t magic) {
        for (const auto &dir : dataDirectories()) {
            std::ifstream in(dir / file, std::ios::binary);
            uint32_t header[3];
            if (!in.read(reinterpret_cast<char *>(header), sizeof(header)) ||
                std::endian::native != std::endian::little || header[0] != magic || !header[1] ||
                header[1] > 65535 || !header[2] || header[2] > 200000 || header[2] % 3)
                continue;
            Skin skin;
            skin.points.resize(header[1]);
            skin.indices.resize(header[2]);
            auto read = [&](auto &a) {
                return bool(in.read(reinterpret_cast<char *>(a.data()), a.size() * sizeof(a[0])));
            };
            if (!read(skin.pivot) || !read(skin.points) || !read(skin.indices) ||
                *std::max_element(skin.indices.begin(), skin.indices.end()) >= skin.points.size())
                continue;
            bool valid = true;
            for (auto p : skin.pivot)
                valid &= length(p) < 1.f;
            for (const auto &p : skin.points)
                for (auto j : p.joint)
                    valid &= j < JointCount;
            if (valid)
                return skin;
        }
        return {};
    }
};
struct Frame {
    V3 x, y, z, offset;
    V3 direction(V3 v) const { return x * v.x + y * v.y + z * v.z; }
    V3 point(V3 v) const { return offset + direction(v); }
};
inline void turn(V3 &a, V3 &b, float angle) {
    float c = std::cos(angle), s = std::sin(angle);
    V3 first = a;
    a = first * c + b * s;
    b = b * c - first * s;
}

// Keep each joint on its parent's moving pivot, even when the child
// follows a different part of the stroke.
template <size_t N, size_t C>
void attach(std::array<Frame, N> &bones, const Skin<N, C> &skin, int joint, int parent, Frame frame) {
    V3 pivot = skin.pivot[joint];
    frame.offset = bones[parent].point(pivot) - frame.direction(pivot);
    bones[joint] = frame;
}

template <size_t N, size_t Channels>
void draw(Mesh &mesh, const Camera &cam, const Skin<N, Channels> &skin, const std::array<Frame, N> &bones,
          V3 centre, float size, int doubleSidedJoint = -1) {
    std::vector<Vertex> samples;
    samples.reserve(skin.points.size());
    for (const auto &v : skin.points) {
        V3 p{float(v.p[0]), float(v.p[1]), float(v.p[2])};
        V3 n{float(v.n[0]), float(v.n[1]), float(v.n[2])};
        V3 point{}, normal{};
        for (int k = 0; k < 4; ++k) {
            if (!v.weight[k])
                continue;
            auto &b = bones[v.joint[k]];
            point += b.point(p * (1.f / 32767)) * (v.weight[k] / 255.f);
            normal += b.direction(n) * v.weight[k];
        }
        point = centre + point * size;
        normal = norm(normal);
        V2 q = cam.screen(schoolProjection(point, cam.extent.x));
        auto channel = [&](int i) {
            float c = v.color[Channels == 1 ? 0 : i] / 255.f;
            return c * c;
        };
        float diffuse = .16f + .84f * clamp(.38f - .62f * normal.y + .16f * normal.z);
        float rim = 1.f - clamp(dot(normal, norm(V3{0, 0, 1580} - point)));
        float sheen = rim * rim * clamp(-normal.y + .25f);
        float highlight = clamp(dot(normal, norm(V3{-.15f, -.77f, .62f})));
        sheen += .38f * std::pow(highlight, 18.f);
        // V carries view depth for water and light shafts in world.frag.
        samples.push_back({q.x, q.y, 2.f, 1024.f + point.z, .63f * channel(0) * diffuse + .13f * sheen,
                           .74f * channel(1) * diffuse + .23f * sheen,
                           .8f * channel(2) * diffuse + .28f * sheen, 1.f});
    }
    // The scene uses painter's order. Cull the far side before sorting the
    // visible triangles so nearer flippers overlap the body through a roll.
    struct Face {
        uint16_t a, b, c;
        float z;
    };
    std::vector<Face> faces;
    faces.reserve(skin.indices.size() / 6);
    for (size_t i = 0; i < skin.indices.size(); i += 3) {
        auto a = skin.indices[i], b = skin.indices[i + 1], c = skin.indices[i + 2];
        auto pos = [&](int j) { return V2{samples[j].x, samples[j].y}; };
        V2 u = pos(b) - pos(a), v = pos(c) - pos(a);
        // The seal muzzle has overlapping double-sided patches around the jaw.
        if (u.x * v.y < u.y * v.x || skin.points[a].joint[0] == doubleSidedJoint)
            faces.push_back({a, b, c, samples[a].v + samples[b].v + samples[c].v});
    }
    std::sort(faces.begin(), faces.end(), [](Face a, Face b) { return a.z < b.z; });
    mesh.vertices.reserve(faces.size() * 3);
    for (auto face : faces)
        mesh.vertices.insert(mesh.vertices.end(), {samples[face.a], samples[face.b], samples[face.c]});
}
} // namespace tank::swimmer
