// Lighter copies of heavy mod cars (formats/model/simplify.h) and when a race draws them.
#include "formats/model/build_cache.h"
#include "formats/model/gltf.h"
#include "formats/model/simplify.h"
#include "race/race_scene.h"
#include "test_framework.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>

using namespace gt3r;

namespace {

// A sheet of n x n quads, 2 m a side, gently domed; its picture over the whole of it.
scene::Mesh sheet(u32 n, float dome) {
    scene::Mesh m;
    m.name = "body";
    for (u32 y = 0; y <= n; ++y)
        for (u32 x = 0; x <= n; ++x) {
            scene::Vertex v;
            const float u = float(x) / float(n), w = float(y) / float(n);
            v.pos[0] = 2 * u - 1, v.pos[2] = 2 * w - 1;
            v.pos[1] = dome * (1 - v.pos[0] * v.pos[0]) * (1 - v.pos[2] * v.pos[2]);
            const float dx = -2 * dome * v.pos[0] * (1 - v.pos[2] * v.pos[2]), dz = -2 * dome * v.pos[2] * (1 - v.pos[0] * v.pos[0]);
            const float l = std::sqrt(dx * dx + dz * dz + 1);
            v.normal[0] = -dx / l, v.normal[1] = 1 / l, v.normal[2] = -dz / l;
            v.uv[0] = u, v.uv[1] = w;
            m.vertices.push_back(v);
        }
    for (u32 y = 0; y < n; ++y)
        for (u32 x = 0; x < n; ++x) {
            const u32 a = y * (n + 1) + x, b = a + 1, c = a + n + 1, d = c + 1;
            for (u32 i : {a, c, b, b, c, d}) m.indices.push_back(i);
        }
    scene::Primitive p;
    p.index_count = u32(m.indices.size());
    m.primitives.push_back(p);
    return m;
}

double area(const scene::Mesh& m) {
    double sum = 0;
    for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        const float *a = m.vertices[m.indices[i]].pos, *b = m.vertices[m.indices[i + 1]].pos, *c = m.vertices[m.indices[i + 2]].pos;
        const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const double x = u[1] * v[2] - u[2] * v[1], y = u[2] * v[0] - u[0] * v[2], z = u[0] * v[1] - u[1] * v[0];
        sum += 0.5 * std::sqrt(x * x + y * y + z * z);
    }
    return sum;
}

} // namespace

TEST(simplify_flat_and_curved) {
    // A flat sheet comes down to a handful of triangles, whole; a domed one keeps its shape and picture.
    const scene::Mesh flat = simplify::mesh(sheet(40, 0), 0.006f);
    CHECK(flat.indices.size() / 3 < 200);
    CHECK(std::fabs(area(flat) - 4) < 1e-3);
    const scene::Mesh dome = sheet(60, 0.3f);
    const scene::Mesh light = simplify::mesh(dome, 0.006f);
    CHECK(light.indices.size() * 4 < dome.indices.size());
    CHECK(std::fabs(area(light) - area(dome)) < 0.02);
    for (const scene::Vertex& v : light.vertices) CHECK(std::fabs(v.uv[0] - (v.pos[0] + 1) / 2) < 1e-5); // (its own vertices)
}

TEST(simplify_passes_and_small_parts) {
    // A second pass over the same triangles still draws the same ones; a part smaller than the error goes, its
    // primitive left in its place with nothing to draw.
    scene::Mesh m = sheet(20, 0.1f);
    scene::Primitive pass = m.primitives[0];
    pass.flags = scene::kEnvironmentMap;
    m.primitives.push_back(pass);
    scene::Mesh bolt = sheet(4, 0);
    const u32 base = u32(m.vertices.size());
    scene::Primitive small;
    small.first_index = u32(m.indices.size()), small.index_count = u32(bolt.indices.size());
    for (scene::Vertex& v : bolt.vertices) v.pos[0] *= 0.002f, v.pos[2] *= 0.002f;
    m.vertices.insert(m.vertices.end(), bolt.vertices.begin(), bolt.vertices.end());
    for (u32 i : bolt.indices) m.indices.push_back(base + i);
    m.primitives.push_back(small);
    CHECK(simplify::triangles({m}) == size_t(20 * 20 * 2 + 4 * 4 * 2));
    const scene::Mesh light = simplify::mesh(m, 0.02f);
    CHECK(light.primitives.size() == size_t(3));
    CHECK(light.primitives[0].first_index == light.primitives[1].first_index);
    CHECK(light.primitives[0].index_count == light.primitives[1].index_count);
    CHECK(light.primitives[1].flags == scene::kEnvironmentMap);
    CHECK(light.primitives[2].index_count == 0u);
    // From the cache: each car's own state on the shared geometry, the empty one gone.
    gtm1::BuildCache cache;
    CHECK(cache.lighter({m}).size() == size_t(simplify::kLevels));
    m.primitives[0].texture = 7;
    const auto levels = cache.lighter({m});
    CHECK(levels.back()[0].primitives.size() == size_t(2));
    CHECK(levels.back()[0].primitives[0].texture == 7);
}

TEST(simplify_level_by_size) {
    CHECK(race::body_level(4, 2000) == 0); // close by: the car as it is
    int last = 0;
    for (float d = 1; d < 300; d += 1) {
        const int l = race::body_level(d, 2000);
        CHECK(l >= last);
        last = l;
    }
    CHECK(last == simplify::kLevels);
    CHECK(race::body_level(30, 20000) < race::body_level(30, 2000)); // zoomed in: finer
    // [video] opponent_detail: RaceScreen scales the pixels by 0.4 (performance) or a million (full)
    for (float d = 1; d < 300; d += 1) {
        CHECK(race::body_level(d, 0.4f * 2000) >= race::body_level(d, 2000));
        CHECK(race::body_level(d, 1e6f * 2000) == 0);
    }
    CHECK(race::body_level(40, 0.4f * 2000) > race::body_level(40, 2000));
}

// GT3R_SIMPLIFY_GLB=<file>[:<file>...]: what a mod's models come down to, and how long it takes.
TEST(simplify_mod_files) {
    const char* files = std::getenv("GT3R_SIMPLIFY_GLB");
    if (!files) return;
    std::stringstream list(files);
    for (std::string f; std::getline(list, f, ':');) {
        std::ifstream in(f, std::ios::binary);
        const Bytes b{std::istreambuf_iterator<char>(in), {}};
        const scene::Model m = load_glb(b);
        const auto t0 = std::chrono::steady_clock::now();
        const auto levels = simplify::levels(m.meshes);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%-34s %7zu", f.substr(f.rfind('/') + 1).c_str(), simplify::triangles(m.meshes));
        for (const auto& l : levels) std::printf(" %7zu", simplify::triangles(l));
        std::printf("  %.2f s\n", s);
    }
}
