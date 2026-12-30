#include "formats/model/simplify.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <numeric>
#include <queue>
#include <unordered_map>

namespace gt3r::simplify {

namespace {

struct V3 {
    double x = 0, y = 0, z = 0;
};
V3 operator-(const V3& a, const V3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double length(const V3& a) { return std::sqrt(dot(a, a)); }

// The sum of squared distances to planes, weighted by area (Garland and Heckbert).
struct Quadric {
    double a00 = 0, a11 = 0, a22 = 0, a01 = 0, a02 = 0, a12 = 0, b0 = 0, b1 = 0, b2 = 0, c = 0, w = 0;
    void plane(const V3& n, double d, double weight) {
        a00 += weight * n.x * n.x, a11 += weight * n.y * n.y, a22 += weight * n.z * n.z;
        a01 += weight * n.x * n.y, a02 += weight * n.x * n.z, a12 += weight * n.y * n.z;
        b0 += weight * n.x * d, b1 += weight * n.y * d, b2 += weight * n.z * d;
        c += weight * d * d, w += weight;
    }
    void add(const Quadric& q) {
        a00 += q.a00, a11 += q.a11, a22 += q.a22, a01 += q.a01, a02 += q.a02, a12 += q.a12;
        b0 += q.b0, b1 += q.b1, b2 += q.b2, c += q.c, w += q.w;
    }
    // The mean squared distance of `p` from the planes.
    double at(const V3& p) const {
        const double e = a00 * p.x * p.x + a11 * p.y * p.y + a22 * p.z * p.z +
                         2 * (a01 * p.x * p.y + a02 * p.x * p.z + a12 * p.y * p.z + b0 * p.x + b1 * p.y + b2 * p.z) + c;
        return w > 0 ? std::fabs(e) / w : 0;
    }
};

float normal_dot(const scene::Vertex& a, const scene::Vertex& b) {
    const float d = a.normal[0] * b.normal[0] + a.normal[1] * b.normal[1] + a.normal[2] * b.normal[2];
    const float l = std::sqrt((a.normal[0] * a.normal[0] + a.normal[1] * a.normal[1] + a.normal[2] * a.normal[2]) *
                              (b.normal[0] * b.normal[0] + b.normal[1] * b.normal[1] + b.normal[2] * b.normal[2]));
    return l > 0 ? d / l : 1;
}

struct PosKey {
    float p[3];
    bool operator==(const PosKey& o) const { return p[0] == o.p[0] && p[1] == o.p[1] && p[2] == o.p[2]; }
};
struct PosHash {
    size_t operator()(const PosKey& k) const {
        u64 h = 1469598103934665603ull;
        for (float f : k.p) {
            const float g = f == 0 ? 0.0f : f; // (-0 is 0)
            u32 b;
            std::memcpy(&b, &g, 4);
            h = (h ^ b) * 1099511628211ull;
            h ^= h >> 29;
        }
        return size_t(h);
    }
};

// One range of triangles, collapsed. `tri` indexes `verts` (the mesh's) and is rewritten.
class Collapser {
public:
    Collapser(const std::vector<scene::Vertex>& verts, std::vector<u32>& tri, float error)
        : verts_(verts), tri_(tri), error_(error), limit_(double(error) * double(error)),
          shade_(error < 0.004f ? 0.98 : error < 0.01f ? 0.94 : 0.5), slip_(error < 0.01f ? 1.5 : 3) {}

    void run() {
        build();
        std::priority_queue<Edge> queue;
        for (u32 p = 0; p < pos_.size(); ++p) push_edges(p, queue, true);
        while (!queue.empty()) {
            const Edge e = queue.top();
            queue.pop();
            if (gone_[e.from] || gone_[e.to] || stamp_[e.from] != e.from_stamp || stamp_[e.to] != e.to_stamp) continue;
            if (collapse(e.from, e.to)) push_edges(e.to, queue, false);
        }
        drop_small_parts();
        std::vector<u32> kept;
        for (size_t t = 0; t < alive_.size(); ++t)
            if (alive_[t]) kept.insert(kept.end(), {tri_[3 * t], tri_[3 * t + 1], tri_[3 * t + 2]});
        tri_ = std::move(kept);
    }

private:
    struct Edge {
        double cost;
        u32 from, to, from_stamp, to_stamp;
        // (the cheapest first; equal ones in a fixed order, so a model always gives the same copies)
        bool operator<(const Edge& o) const {
            return cost != o.cost ? cost > o.cost : from != o.from ? from > o.from : to > o.to;
        }
    };

    void build() {
        const size_t n = tri_.size() / 3;
        std::unordered_map<PosKey, u32, PosHash> at;
        at.reserve(n);
        pos_of_.assign(verts_.size(), ~0u);
        for (u32 v : tri_) {
            if (pos_of_[v] != ~0u) continue;
            const scene::Vertex& x = verts_[v];
            const auto [it, fresh] = at.try_emplace(PosKey{{x.pos[0], x.pos[1], x.pos[2]}}, u32(pos_.size()));
            if (fresh) pos_.push_back({x.pos[0], x.pos[1], x.pos[2]});
            pos_of_[v] = it->second;
        }
        around_.resize(pos_.size());
        quadric_.resize(pos_.size());
        stamp_.assign(pos_.size(), 0);
        gone_.assign(pos_.size(), false);
        alive_.assign(n, true);
        for (u32 t = 0; t < n; ++t) {
            const u32 a = p(t, 0), b = p(t, 1), c = p(t, 2);
            if (a == b || b == c || a == c) {
                alive_[t] = false;
                continue;
            }
            const V3 k = cross(pos_[b] - pos_[a], pos_[c] - pos_[a]);
            const double l = length(k);
            for (u32 q : {a, b, c}) around_[q].push_back(t);
            if (!(l > 0)) continue;
            const V3 normal{k.x / l, k.y / l, k.z / l};
            for (u32 q : {a, b, c}) quadric_[q].plane(normal, -dot(normal, pos_[a]), l);
        }
        // Open borders: held in place by a plane standing on each edge.
        border_.assign(pos_.size(), false);
        for (u32 q = 0; q < pos_.size(); ++q)
            for (u32 o : neighbours(q)) {
                if (o < q) continue;
                u32 on = 0, count = 0;
                for (u32 t : around_[q])
                    if (corner(t, o) >= 0) on = t, ++count;
                if (count != 1) continue;
                border_[q] = border_[o] = true;
                const V3 e = pos_[o] - pos_[q];
                const V3 k = cross(e, cross(pos_[p(on, 1)] - pos_[p(on, 0)], pos_[p(on, 2)] - pos_[p(on, 0)]));
                const double l = length(k);
                if (!(l > 0)) continue;
                const V3 normal{k.x / l, k.y / l, k.z / l};
                const double weight = 2 * dot(e, e);
                for (u32 x : {q, o}) quadric_[x].plane(normal, -dot(normal, pos_[q]), weight);
            }
    }

    u32 p(u32 t, int k) const { return pos_of_[tri_[3 * t + u32(k)]]; }
    int corner(u32 t, u32 q) const { return p(t, 0) == q ? 0 : p(t, 1) == q ? 1 : p(t, 2) == q ? 2 : -1; }

    const std::vector<u32>& neighbours(u32 q) {
        near_.clear();
        for (u32 t : around_[q])
            for (int k = 0; k < 3; ++k)
                if (p(t, k) != q) near_.push_back(p(t, k));
        std::sort(near_.begin(), near_.end());
        near_.erase(std::unique(near_.begin(), near_.end()), near_.end());
        return near_;
    }

    void push(u32 from, u32 to, std::priority_queue<Edge>& queue) {
        Quadric q = quadric_[from];
        q.add(quadric_[to]);
        const double cost = q.at(pos_[to]);
        if (cost <= limit_) queue.push({cost, from, to, stamp_[from], stamp_[to]});
    }
    void push_edges(u32 q, std::priority_queue<Edge>& queue, bool first) {
        for (u32 o : neighbours(q)) {
            push(q, o, queue);
            if (!first) push(o, q, queue);
        }
    }

    // Moves every triangle at `from` to `to`, a corner of its own surface: false when that would fold the surface, tear a
    // seam or a border, or pull the picture out of place.
    bool collapse(u32 from, u32 to) {
        int shared = 0;
        moves_.clear();
        for (u32 t : around_[from]) {
            const int f = corner(t, from), g = corner(t, to);
            if (g < 0) continue;
            ++shared;
            const u32 a = tri_[3 * t + u32(f)], b = tri_[3 * t + u32(g)];
            if (std::none_of(moves_.begin(), moves_.end(), [&](const auto& m) { return m.first == a; })) moves_.push_back({a, b});
        }
        if (border_[from] && shared != 1) return false;
        // (all its triangles are the edge's: a part that would vanish is left to drop_small_parts)
        if (shared == int(around_[from].size())) return false;
        for (u32 t : around_[from]) {
            const int f = corner(t, from);
            if (corner(t, to) >= 0) continue;
            const u32 old = tri_[3 * t + u32(f)];
            auto m = std::find_if(moves_.begin(), moves_.end(), [&](const auto& x) { return x.first == old; });
            if (m == moves_.end()) {
                // A corner the edge does not touch (each face with its own normals): the likest of the other end's.
                u32 best = ~0u;
                float likest = 0.7f;
                for (u32 o : around_[to]) {
                    const u32 v = tri_[3 * o + u32(corner(o, to))];
                    if (const float d = normal_dot(verts_[old], verts_[v]); d > likest && picture_fits(t, f, v)) best = v, likest = d;
                }
                if (best == ~0u) return false;
                moves_.push_back({old, best});
                m = moves_.end() - 1;
            }
            const V3 &b = pos_[p(t, (f + 1) % 3)], &c = pos_[p(t, (f + 2) % 3)];
            const V3 was = cross(b - pos_[from], c - pos_[from]), now = cross(b - pos_[to], c - pos_[to]);
            const double lw = length(was), ln = length(now);
            if (!(ln > 1e-14)) return false;
            if (lw > 1e-14 && dot(was, now) < 0.3 * lw * ln) return false;
            if (normal_dot(verts_[old], verts_[m->second]) < 0.5f) return false;
            if (!picture_fits(t, f, m->second)) return false;
        }
        for (u32 t : around_[from]) {
            const int f = corner(t, from);
            if (corner(t, to) >= 0) {
                alive_[t] = false;
                for (int k = 0; k < 3; ++k)
                    if (const u32 q = p(t, k); q != from) std::erase(around_[q], t);
                continue;
            }
            const u32 old = tri_[3 * t + u32(f)];
            tri_[3 * t + u32(f)] = std::find_if(moves_.begin(), moves_.end(), [&](const auto& x) { return x.first == old; })->second;
            around_[to].push_back(t);
        }
        around_[from].clear();
        gone_[from] = true;
        quadric_[to].add(quadric_[from]);
        ++stamp_[to];
        return true;
    }

    // Whether the texture stays about where it was on triangle `t` with its corner `f` taken to vertex `v`: the point the
    // corner leaves, on the moved triangle, shows a texel no further off than the error allows, lit from about the same side.
    bool picture_fits(u32 t, int f, u32 v) const {
        const scene::Vertex &old = verts_[tri_[3 * t + u32(f)]], &to = verts_[v];
        const scene::Vertex &b = verts_[tri_[3 * t + u32((f + 1) % 3)]], &c = verts_[tri_[3 * t + u32((f + 2) % 3)]];
        const V3 P{old.pos[0], old.pos[1], old.pos[2]}, A{to.pos[0], to.pos[1], to.pos[2]}, B{b.pos[0], b.pos[1], b.pos[2]},
            C{c.pos[0], c.pos[1], c.pos[2]};
        const V3 n = cross(B - A, C - A);
        const double nn = dot(n, n);
        if (!(nn > 0)) return false;
        const double wa = dot(cross(B - P, C - P), n) / nn, wb = dot(cross(C - P, A - P), n) / nn, wc = 1 - wa - wb;
        const double du = wa * to.uv[0] + wb * b.uv[0] + wc * c.uv[0] - old.uv[0];
        const double dv = wa * to.uv[1] + wb * b.uv[1] + wc * c.uv[1] - old.uv[1];
        double shade[3], lit = 0, was = 0;
        for (int k = 0; k < 3; ++k) {
            shade[k] = wa * to.normal[k] + wb * b.normal[k] + wc * c.normal[k];
            lit += shade[k] * shade[k], was += double(old.normal[k]) * old.normal[k];
        }
        if (lit > 0 && was > 0 &&
            shade[0] * old.normal[0] + shade[1] * old.normal[1] + shade[2] * old.normal[2] < shade_ * std::sqrt(lit * was))
            return false;
        // The triangle's texture scale: its area in the picture over its area in metres.
        const double uv_area = std::fabs(double(b.uv[0] - to.uv[0]) * (c.uv[1] - to.uv[1]) - double(b.uv[1] - to.uv[1]) * (c.uv[0] - to.uv[0]));
        const double old_area = std::fabs(double(b.uv[0] - old.uv[0]) * (c.uv[1] - old.uv[1]) - double(b.uv[1] - old.uv[1]) * (c.uv[0] - old.uv[0]));
        const double per_metre2 = std::max(uv_area / std::sqrt(nn), old_area / std::max(length(cross(B - P, C - P)), 1e-12));
        const double off = slip_ * error_;
        return du * du + dv * dv <= std::max(per_metre2 * off * off, 1e-8);
    }

    // Separate parts smaller than the error (a bolt, a stitch): under a pixel where the copy is drawn.
    void drop_small_parts() {
        std::vector<u32> parent(pos_.size());
        std::iota(parent.begin(), parent.end(), 0u);
        auto root = [&](u32 x) {
            while (parent[x] != x) x = parent[x] = parent[parent[x]];
            return x;
        };
        for (u32 t = 0; t < alive_.size(); ++t)
            if (alive_[t]) parent[root(p(t, 1))] = root(p(t, 0)), parent[root(p(t, 2))] = root(p(t, 0));
        struct Box {
            V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
        };
        std::vector<Box> box(pos_.size());
        for (u32 t = 0; t < alive_.size(); ++t) {
            if (!alive_[t]) continue;
            Box& b = box[root(p(t, 0))];
            for (int k = 0; k < 3; ++k) {
                const V3& x = pos_[p(t, k)];
                b.lo = {std::min(b.lo.x, x.x), std::min(b.lo.y, x.y), std::min(b.lo.z, x.z)};
                b.hi = {std::max(b.hi.x, x.x), std::max(b.hi.y, x.y), std::max(b.hi.z, x.z)};
            }
        }
        for (u32 t = 0; t < alive_.size(); ++t)
            if (alive_[t]) {
                const Box& b = box[root(p(t, 0))];
                if (length(b.hi - b.lo) < 1.5 * error_) alive_[t] = false;
            }
    }

    const std::vector<scene::Vertex>& verts_;
    std::vector<u32>& tri_;
    double error_, limit_;
    // The cosine the shading may turn by where a corner went, and how many errors the picture may move: closer where the
    // copy is still large enough on screen to show its paint.
    double shade_, slip_;
    std::vector<V3> pos_;       // the vertices' places, each once
    std::vector<u32> pos_of_;   // vertex -> place
    std::vector<std::vector<u32>> around_; // place -> its triangles
    std::vector<Quadric> quadric_;
    std::vector<u32> stamp_;
    std::vector<bool> gone_, border_, alive_;
    std::vector<u32> near_;
    std::vector<std::pair<u32, u32>> moves_; // (vertex at the edge's start -> at its end)
};

} // namespace

size_t triangles(const std::vector<scene::Mesh>& meshes) {
    size_t n = 0;
    for (const scene::Mesh& m : meshes) {
        std::vector<std::pair<u32, u32>> seen;
        for (const scene::Primitive& p : m.primitives) {
            const std::pair<u32, u32> r{p.first_index, p.index_count};
            if (std::find(seen.begin(), seen.end(), r) != seen.end()) continue;
            seen.push_back(r), n += p.index_count / 3;
        }
    }
    return n;
}

scene::Mesh mesh(const scene::Mesh& src, float error) {
    scene::Mesh out;
    out.name = src.name, out.lod = src.lod, out.node = src.node, out.transform = src.transform;
    out.primitives = src.primitives;
    std::map<std::pair<u32, u32>, std::pair<u32, u32>> made; // a range of the source's indices -> the copy's
    std::vector<u32> place(src.vertices.size(), ~0u);
    for (scene::Primitive& p : out.primitives) {
        const auto [it, fresh] = made.try_emplace({p.first_index, p.index_count});
        if (fresh) {
            std::vector<u32> tri(src.indices.begin() + p.first_index, src.indices.begin() + p.first_index + p.index_count / 3 * 3);
            Collapser(src.vertices, tri, error).run();
            it->second = {u32(out.indices.size()), u32(tri.size())};
            for (u32 v : tri) {
                if (place[v] == ~0u) place[v] = u32(out.vertices.size()), out.vertices.push_back(src.vertices[v]);
                out.indices.push_back(place[v]);
            }
        }
        p.first_index = it->second.first, p.index_count = it->second.second;
    }
    return out;
}

std::vector<std::vector<scene::Mesh>> levels(const std::vector<scene::Mesh>& meshes) {
    std::vector<std::vector<scene::Mesh>> out;
    for (float error : kErrors) {
        const std::vector<scene::Mesh>& from = out.empty() ? meshes : out.back();
        std::vector<scene::Mesh> level;
        for (const scene::Mesh& m : from) level.push_back(mesh(m, error));
        out.push_back(std::move(level));
    }
    return out;
}

} // namespace gt3r::simplify
