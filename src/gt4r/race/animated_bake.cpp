#include "gt4r/race/animated_bake.h"

#include "gt4r/race/animated_models.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>

namespace gt4r::race {

namespace {

namespace scene = gt3r::scene;
namespace gtm1 = gt3r::gtm1;

constexpr float kStep = 1.0f / 60.0f; // a frame, as GT4 Revisited steps the scripts
constexpr int kSettle = 120;          // frames played before the poses are compared (the set-ups' first moves)
constexpr int kFrames = 2400;         // frames compared (40 s): a loop is looked for in their first half
constexpr int kPosesPerSecond = 8;   // poses kept per second of a loop (each morphs into the next)...
constexpr int kFewestPoses = 8, kMostPoses = 32; // ...and per loop
constexpr size_t kMostVertices = 250000; // and the vertices of a model's poses, all of them

// How far apart two poses are: the most a weight or a matrix entry differs (a key or layer case apart: far).
float apart(const AnimatedModels::Pose& a, const AnimatedModels::Pose& b) {
    constexpr float kFar = 1e9f;
    if (a.key != b.key || a.layers.size() != b.layers.size()) return kFar;
    float d = std::fabs(a.weight - b.weight);
    for (size_t l = 0; l < a.layers.size(); ++l) {
        if (a.layers[l].first != b.layers[l].first) return kFar;
        d = std::max(d, std::fabs(a.layers[l].second - b.layers[l].second));
    }
    for (size_t k = 0; k < 16; ++k) d = std::max(d, std::fabs(a.move[k] - b.move[k]));
    return d;
}

gtm1::MovingParts::Piece piece(const scene::Mesh& from, const scene::Mesh& to) {
    gtm1::MovingParts::Piece p;
    p.key0 = from.vertices;
    const bool lines_up = to.vertices.size() == from.vertices.size() && to.indices == from.indices;
    p.key1 = lines_up ? to.vertices : from.vertices;
    p.indices = from.indices;
    p.primitives = from.primitives;
    return p;
}

// A sign whose picture scrolls: its weight climbs (or falls) steadily from end to end and starts over, and its shapes
// differ in texture coordinates alone. The direction of its steps; 0: not such a weight.
int runs_one_way(const std::vector<AnimatedModels::Pose>& t) {
    size_t up = 0, down = 0, wraps = 0;
    for (size_t f = 1; f < t.size(); ++f) {
        if (t[f].key != t[0].key || !t[f].layers.empty()) return 0;
        const float d = t[f].weight - t[f - 1].weight;
        if (std::fabs(d) > 0.5f) ++wraps;
        else if (d > 1e-5f) ++up;
        else if (d < -1e-5f) ++down;
    }
    return !wraps || (up && down) ? 0 : up ? 1 : down ? -1 : 0;
}

// Between two kept poses the start-over is a jump back over the whole picture, which the morph would play as a fast
// scroll backwards: there the later pose's coordinates are carried on past the end instead. The picture repeats, so the
// pose after starts from the same place on it (a way of no whole number of pictures jumps there, as the game's does).
void carry_scrolls_on(std::vector<gtm1::MovingParts::Piece>& pieces, const std::vector<float>& weights, int way) {
    const size_t n = pieces.size();
    if (!way || n < 2 || weights.size() != n) return;
    const auto [lo, hi] = std::minmax_element(weights.begin(), weights.end());
    const std::vector<scene::Vertex>&a = pieces[size_t(lo - weights.begin())].key0, &b = pieces[size_t(hi - weights.begin())].key0;
    if (*hi - *lo < 0.25f || a.size() != b.size()) return;
    std::vector<std::array<float, 2>> whole(a.size()); // the coordinates' way from weight 0 to 1
    for (size_t v = 0; v < a.size(); ++v) {
        for (int j = 0; j < 3; ++j)
            if (std::fabs(a[v].pos[j] - b[v].pos[j]) > 1e-3f) return;
        for (size_t j = 0; j < 2; ++j) whole[v][j] = (b[v].uv[j] - a[v].uv[j]) / (*hi - *lo);
    }
    for (size_t p = 0; p < n; ++p) {
        const float d = weights[(p + 1) % n] - weights[p];
        if (float(way) * d >= 0 || pieces[p].key1.size() != whole.size()) continue;
        for (size_t v = 0; v < whole.size(); ++v)
            for (size_t j = 0; j < 2; ++j) pieces[p].key1[v].uv[j] += float(way) * whole[v][j];
    }
}

} // namespace

gtm1::MovingParts bake_animated_models(ByteSpan set, float color_scale, const gtm1::Options& decode,
                                       std::vector<scene::Texture>& textures, std::vector<u32>& baked, BakeStats* stats) {
    AnimatedModels am;
    try {
        am = AnimatedModels(set, color_scale, decode);
    } catch (const std::exception& e) {
        if (stats) stats->report += std::string("the set's scripts: ") + e.what() + "\n";
        return {};
    }
    if (am.empty()) return {};
    const std::vector<u32> models = am.models();
    const size_t n = models.size();

    // The poses, frame by frame.
    std::vector<std::vector<AnimatedModels::Pose>> trace(n);
    for (int f = 0; f < kSettle + kFrames; ++f) {
        am.tick(kStep, {});
        am.pose({});
        if (f < kSettle) continue;
        for (size_t i = 0; i < n; ++i) trace[i].push_back(am.poses()[i]);
    }
    // Each model's loop: the fewest frames after which every pose comes again; 1 for a pose that never changes; 0 when
    // none was found (the second half played is kept, end joined to start).
    std::vector<int> loop(n, 0), poses(n, 1);
    std::vector<std::string> kind(n); // what changes: the key shape, the weight, the place (for the report)
    for (size_t i = 0; i < n; ++i) {
        bool key = false, weight = false, moved = false;
        for (const AnimatedModels::Pose& p : trace[i]) {
            key |= p.key != trace[i][0].key || p.layers != trace[i][0].layers;
            weight |= std::fabs(p.weight - trace[i][0].weight) > 0.002f;
            for (size_t k = 0; k < 16; ++k) moved |= std::fabs(p.move[k] - trace[i][0].move[k]) > 0.002f;
        }
        kind[i] = std::string(key ? "key " : "") + (weight ? "weight " : "") + (moved ? "moves " : "");
    }
    // (A pose that changes a little each frame comes close again after a few frames: the loop is the shift after which
    // the poses come closest, the first of those within a hair of it; and close enough to be the same.)
    for (size_t i = 0; i < n; ++i) {
        const std::vector<AnimatedModels::Pose>& t = trace[i];
        float range = 0;
        for (const AnimatedModels::Pose& p : t) range = std::max(range, apart(p, t[0]));
        if (range < 0.002f) {
            loop[i] = 1;
            continue;
        }
        std::vector<float> err(size_t(kFrames / 2 + 1), 0.0f);
        float best = 1e30f;
        for (int p = 2; p <= kFrames / 2; ++p) {
            float e = 0;
            for (int f = 0; f + p < kFrames && e < 1e8f; f += 3) e = std::max(e, apart(t[size_t(f)], t[size_t(f + p)]));
            err[size_t(p)] = e;
            best = std::min(best, e);
        }
        if (best > 0.02f) continue;
        for (int p = 2; p <= kFrames / 2; ++p)
            if (err[size_t(p)] <= best * 1.5f + 1e-4f) {
                loop[i] = p;
                break;
            }
    }
    std::vector<int> way(n);
    for (size_t i = 0; i < n; ++i) way[i] = runs_one_way(trace[i]);
    trace.clear();

    // The poses kept: a loop's frames, at most kMostPoses of them, evenly over it.
    std::vector<int> span(n);
    int longest = 1;
    for (size_t i = 0; i < n; ++i) {
        span[i] = loop[i] ? loop[i] : kFrames / 2;
        poses[i] = loop[i] == 1 ? 1 : std::min(span[i], std::clamp(span[i] * kPosesPerSecond / 60, kFewestPoses, kMostPoses));
        longest = std::max(longest, span[i]);
    }
    // Played on from here: frame g of the loop is the pose at played frame g (it repeats).
    std::vector<std::vector<scene::Mesh>> kept(n);
    std::vector<std::vector<float>> weights(n); // each kept pose's
    std::vector<int> next(n, 0); // the next pose to keep
    u32 most_model = 0;
    for (u32 m : models) most_model = std::max(most_model, m);
    for (int g = 0; g < longest; ++g) {
        if (g) am.tick(kStep, {});
        am.pose({});
        std::vector<u8> wanted(size_t(most_model) + 1, 0);
        bool any = false;
        for (size_t i = 0; i < n; ++i) {
            if (next[i] >= poses[i]) continue;
            const int at = int(std::lround(double(next[i]) * span[i] / poses[i]));
            if (at != g) continue;
            wanted[models[i]] = 1, any = true;
        }
        if (!any) continue;
        std::vector<scene::Mesh> out;
        am.build(out, wanted);
        std::map<int, scene::Mesh*> by_node;
        for (scene::Mesh& m : out) by_node[m.node] = &m;
        for (size_t i = 0; i < n; ++i) {
            if (!wanted[models[i]]) continue;
            const auto it = by_node.find(int(models[i]));
            kept[i].push_back(it == by_node.end() ? scene::Mesh{} : std::move(*it->second));
            weights[i].push_back(am.poses()[i].weight);
            ++next[i];
        }
    }

    // Too many vertices: fewer poses (every other, ...).
    for (size_t i = 0; i < n; ++i) {
        size_t verts = 0;
        for (const scene::Mesh& m : kept[i]) verts += m.vertices.size();
        size_t stride = 1;
        while (kept[i].size() / stride > 8 && verts / stride > kMostVertices) stride *= 2;
        if (stride > 1) {
            std::vector<scene::Mesh> fewer;
            for (size_t k = 0; k < kept[i].size(); k += stride) fewer.push_back(std::move(kept[i][k]));
            kept[i] = std::move(fewer);
            std::vector<float> w;
            for (size_t k = 0; k < weights[i].size(); k += stride) w.push_back(weights[i][k]);
            weights[i] = std::move(w);
        }
    }

    gtm1::MovingParts parts;
    const int base = int(textures.size());
    bool any = false;
    for (size_t i = 0; i < n; ++i) {
        std::vector<scene::Mesh>& k = kept[i];
        bool drawn = false;
        for (const scene::Mesh& m : k) drawn = drawn || !m.vertices.empty();
        // (A model drawn by none of its poses stays out: the still scenery's shape of it is not the game's.)
        baked.push_back(models[i]);
        if (!drawn) continue;
        any = true;
        for (scene::Mesh& m : k)
            for (scene::Primitive& p : m.primitives)
                if (p.texture >= 0) p.texture += base;
        gtm1::MovingParts::Node node;
        node.node = models[i];
        gtm1::MovingParts::Draw d;
        if (k.size() == 1) {
            d.pieces.push_back(piece(k[0], k[0]));
        } else {
            gtm1::MovingParts::Animator a;
            a.type = 7; // a phase 0..1 over the loop: piece floor(phase x count), morphed into the next pose
            a.speed = 60.0f / float(span[i]);
            d.animator = int(parts.animators.size());
            parts.animators.push_back(a);
            for (size_t p = 0; p < k.size(); ++p) d.pieces.push_back(piece(k[p], k[(p + 1) % k.size()]));
            carry_scrolls_on(d.pieces, weights[i], way[i]);
        }
        if (stats) {
            stats->models++;
            stats->pieces += k.size();
            if (loop[i] == 1) stats->still++;
            else if (loop[i]) stats->looped++;
            else stats->unlooped++;
            float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
            for (const scene::Mesh& m : k)
                for (const scene::Vertex& v : m.vertices)
                    for (int j = 0; j < 3; ++j) lo[j] = std::min(lo[j], v.pos[j]), hi[j] = std::max(hi[j], v.pos[j]);
            char line[256];
            std::snprintf(line, sizeof line, "model %u: %s %.2f s, %zu poses, %zu vertices; %sat (%.0f %.0f %.0f) size %.1f x %.1f x %.1f\n",
                          models[i], loop[i] == 1 ? "still" : loop[i] ? "loop" : "no loop in", loop[i] == 1 ? 0.0 : span[i] / 60.0,
                          k.size(), k[0].vertices.size(), kind[i].c_str(), (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2,
                          hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]);
            stats->report += line;
        }
        node.draws.push_back(std::move(d));
        parts.nodes.push_back(std::move(node));
    }
    if (any) textures.insert(textures.end(), am.textures().textures.begin(), am.textures().textures.end());
    std::sort(baked.begin(), baked.end());
    return parts;
}

} // namespace gt4r::race
