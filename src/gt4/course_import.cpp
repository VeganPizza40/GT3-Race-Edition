// A GT4 course made into a GT3 course file (course_import.h). The road section's layout and the drivers' file are
// GT3's (docs/formats/course.md "The road" and "The drivers' file"); the steps follow the course converter the first
// imported course (Tsukuba) was raced with.

#include "gt4/course_import.h"

#include "base/log.h"
#include "disc/volume.h"
#include "formats/model/coplanar_overlays.h"
#include "formats/model/gtm1.h"
#include "formats/json.h"
#include "formats/model/gltf_export.h"
#include "gt4r/formats/course/ai_line.h"
#include "gt4r/formats/course/course_file.h"
#include "formats/course/course_file.h"
#include "gt4r/formats/course/runway.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <functional>
#include <array>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>

namespace gt3r::gt4 {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSegLen = 30.0; // road segments' length (metres)
constexpr double kCell = 8.0;    // lookup grids' cell
constexpr int kSlots = 48;       // a GT3 course file's slot table
constexpr int kDonorSlots[] = {21, 23, 24, 26, 32, 37, 38, 39, 40};

// Python's floor modulo.
double pmod(double a, double m) {
    double r = std::fmod(a, m);
    return r < 0 ? r + m : r;
}
s64 floordiv(double a, double b) { return s64(std::floor(a / b)); }
// round half to even, as the reference converter's rounding
s32 rnd(double v) { return s32(std::nearbyint(v)); }

template <class T> void put(Bytes& b, size_t at, T v) { std::memcpy(b.data() + at, &v, sizeof v); }
template <class T> void push(Bytes& b, T v) {
    const u8* p = reinterpret_cast<const u8*>(&v);
    b.insert(b.end(), p, p + sizeof v);
}

struct Seg {
    std::vector<u32> tris;  // global triangle indices, ascending
    std::vector<u32> verts; // global vertex indices used, ascending
    std::vector<std::array<u16, 3>> local;
    double s0 = 0, s1 = 0;
};

// The main waypoints and their lap distances.
struct Main {
    std::vector<V3> pos;
    std::vector<double> dist;
    double lap = 0;

    // Lap distance of point p: its nearest point on the line's steps, height weighted 10x (where the road crosses
    // itself, a bridge's triangles must go to the bridge's part of the lap however far apart the line's points are).
    double lap_s(const V3& p) const {
        size_t n = pos.size(), k = 0;
        double best = 1e300, bu = 0;
        for (size_t i = 0; i < n; ++i) {
            const V3& a = pos[i];
            const V3& b = pos[(i + 1) % n];
            double ex = b.x - a.x, ez = b.z - a.z, L2 = ex * ex + ez * ez;
            double u = L2 > 1e-9 ? std::clamp(((p.x - a.x) * ex + (p.z - a.z) * ez) / L2, 0.0, 1.0) : 0.0;
            double dx = a.x + ex * u - p.x, dz = a.z + ez * u - p.z, dy = 10 * (a.y + (b.y - a.y) * u - p.y);
            double d = dx * dx + dy * dy + dz * dz;
            if (d < best) best = d, k = i, bu = u;
        }
        double db = (k + 1 < n ? dist[k + 1] : lap) - dist[k];
        return pmod(dist[k] + bu * db, lap);
    }
    size_t nearest_xz(double x, double z) const {
        size_t k = 0;
        double best = 1e300;
        for (size_t i = 0; i < pos.size(); ++i) {
            double dx = pos[i].x - x, dz = pos[i].z - z, d = dx * dx + dz * dz;
            if (d < best) best = d, k = i;
        }
        return k;
    }
};

// --- The main line -----------------------------------------------------------------------------------------------

// The world (x, z) points along a line, about `step` metres apart: straights, and arcs of radius r about the centre
// on the left of the point's heading.
std::vector<std::pair<double, double>> trace(const std::vector<LinePoint>& L, double step = 1.0) {
    std::vector<std::pair<double, double>> out;
    size_t n = L.size();
    for (size_t i = 0; i < n; ++i) {
        const LinePoint& p = L[i];
        const LinePoint& q = L[(i + 1) % n];
        double ax = p.x, ay = p.y, bx = q.x, by = q.y;
        if (p.kind && p.r != 0) {
            double cx = ax - std::cos(p.h) * p.r, cy = ay - std::sin(p.h) * p.r;
            double a0 = std::atan2(ay - cy, ax - cx), a1 = std::atan2(by - cy, bx - cx);
            double da = pmod(a1 - a0 + kPi, 2 * kPi) - kPi;
            double R = std::hypot(ax - cx, ay - cy);
            int k = std::max(2, int(std::fabs(da * p.r) / step));
            for (int j = 0; j < k; ++j) {
                double ang = a0 + da * (double(j) / k);
                out.push_back({-(cx + R * std::cos(ang)), cy + R * std::sin(ang)});
            }
        } else {
            int k = std::max(1, int(std::hypot(bx - ax, by - ay) / step));
            for (int j = 0; j < k; ++j) {
                double t = double(j) / k;
                out.push_back({-(ax + (bx - ax) * t), ay + (by - ay) * t});
            }
        }
    }
    return out;
}

// Where p->q crosses a->b: the parameter along p->q in [0, 1), else -1.
double seg_cross(double px, double pz, double qx, double qz, double ax, double az, double bx, double bz) {
    double rx = qx - px, rz = qz - pz, sx = bx - ax, sz = bz - az;
    double den = rx * sz - rz * sx;
    if (std::fabs(den) < 1e-12) return -1;
    double t = ((ax - px) * sz - (az - pz) * sx) / den;
    double u = ((ax - px) * rz - (az - pz) * rx) / den;
    return t >= 0 && t < 1 && u >= 0 && u <= 1 ? t : -1;
}

// The main line traced finely, each point's lap distance from where it crosses the gates (in order, the first
// crossing after the last), heights from the nearest road vertex; starting at the lowest distance.
Main line_lap(const std::vector<LinePoint>& L6, const RoadInput& in, ImportStats* st) {
    auto P = trace(L6);
    size_t n = P.size();
    std::vector<std::pair<double, double>> hits;
    size_t start = 0;
    for (const auto& g : in.gates) {
        for (size_t k = 0; k < n; ++k) {
            size_t i = (start + k) % n, j = (i + 1) % n;
            double t = seg_cross(P[i].first, P[i].second, P[j].first, P[j].second, g.left.x, g.left.z, g.right.x, g.right.z);
            if (t >= 0) {
                hits.push_back({double(i) + t, g.v});
                start = i + 1;
                break;
            }
        }
    }
    if (hits.size() < 2) throw FormatError("GT4 course: the main line crosses too few checkpoint gates");
    std::sort(hits.begin(), hits.end());
    if (st) st->gates_crossed = hits.size();
    for (size_t k = 1; k < hits.size(); ++k)
        while (hits[k].second < hits[k - 1].second - in.lap / 2)
            for (size_t m = k; m < hits.size(); ++m) hits[m].second += in.lap;
    std::vector<double> xs, vs;
    for (int rep = -1; rep <= 1; ++rep)
        for (const auto& h : hits) xs.push_back(h.first + double(rep) * double(n)), vs.push_back(h.second + rep * in.lap);
    Main m;
    m.lap = in.lap;
    std::vector<double> D(n);
    size_t seg = 0;
    for (size_t i = 0; i < n; ++i) {
        double x = double(i);
        while (seg + 2 < xs.size() && xs[seg + 1] <= x) ++seg;
        double t = (x - xs[seg]) / (xs[seg + 1] - xs[seg]);
        D[i] = pmod(vs[seg] + (vs[seg + 1] - vs[seg]) * t, in.lap);
    }
    // Each point's height: the road's under it, followed along the line. Where the road crosses itself (Suzuka's
    // bridge) the nearest road vertex alone takes either level, and the bridge's triangles then went to the wrong part
    // of the lap: the cars stopped there. (GT4's gates are no guide: Infineon's are flat and 20 m above the road.) Of
    // the road's vertices near a point (up to 4 m farther than the nearest), the one nearest the height of the point
    // before it; from a point where those are all of one level, twice round so the start settles.
    std::vector<std::vector<double>> cand(n);
    size_t first = 0;
    double spread_min = 1e300;
    for (size_t i = 0; i < n; ++i) {
        double dmin = 1e300;
        for (const V3& v : in.V) dmin = std::min(dmin, std::hypot(v.x - P[i].first, v.z - P[i].second));
        double lo = 1e300, hi = -1e300;
        for (const V3& v : in.V)
            if (std::hypot(v.x - P[i].first, v.z - P[i].second) <= dmin + 4)
                cand[i].push_back(v.y), lo = std::min(lo, v.y), hi = std::max(hi, v.y);
        if (hi - lo < spread_min) spread_min = hi - lo, first = i;
    }
    std::vector<double> Y(n, 0);
    double yprev = cand[first].empty() ? 0 : cand[first][0];
    for (size_t k = 0; k < 2 * n; ++k) {
        size_t i = (first + k) % n;
        double y = yprev, best = 1e300;
        for (double c : cand[i])
            if (std::fabs(c - yprev) < best) best = std::fabs(c - yprev), y = c;
        Y[i] = yprev = y;
    }
    std::vector<V3> W(n);
    for (size_t i = 0; i < n; ++i) W[i] = {P[i].first, Y[i], P[i].second};
    size_t o = size_t(std::min_element(D.begin(), D.end()) - D.begin());
    for (size_t i = 0; i < n; ++i) m.pos.push_back(W[(i + o) % n]), m.dist.push_back(D[(i + o) % n]);
    return m;
}

// --- The road mesh -----------------------------------------------------------------------------------------------

using Edge = std::pair<u32, u32>;
struct EdgeHash {
    size_t operator()(const Edge& e) const { return (size_t(e.first) << 32) ^ e.second; }
};

// The mesh's boundary as closed vertex loops (edges of one triangle, in the triangles' direction).
std::vector<std::vector<u32>> boundary_loops(const std::vector<RoadInput::Tri>& T) {
    std::unordered_map<Edge, int, EdgeHash> cnt;
    auto tri_edges = [](const RoadInput::Tri& t) { return std::array<Edge, 3>{Edge{t.a, t.b}, Edge{t.b, t.c}, Edge{t.c, t.a}}; };
    for (const auto& t : T)
        for (auto [u, v] : tri_edges(t)) ++cnt[{std::min(u, v), std::max(u, v)}];
    std::vector<u32> order; // starts in first-seen order
    std::unordered_map<u32, std::vector<u32>> nxt;
    for (const auto& t : T)
        for (auto [u, v] : tri_edges(t))
            if (cnt[{std::min(u, v), std::max(u, v)}] == 1) {
                if (!nxt.count(u)) order.push_back(u);
                nxt[u].push_back(v);
            }
    std::vector<std::vector<u32>> loops;
    std::unordered_map<Edge, bool, EdgeHash> seen;
    for (u32 s : order) {
        const std::vector<u32> firsts = nxt[s];
        for (u32 first : firsts) {
            if (seen.count({s, first})) continue;
            std::vector<u32> loop{s};
            u32 u = s, v = first;
            bool ok = true;
            while (true) {
                seen[{u, v}] = true;
                if (v == s) break;
                loop.push_back(v);
                u32 cand = 0;
                bool have = false;
                for (u32 w : nxt[v])
                    if (!seen.count({v, w})) {
                        cand = w, have = true;
                        break;
                    }
                if (!have || loop.size() > 5000) {
                    ok = false;
                    break;
                }
                u = v, v = cand;
            }
            if (ok && loop.size() >= 3) loops.push_back(std::move(loop));
        }
    }
    return loops;
}

template <class K> K most_common(const std::vector<K>& xs) {
    std::vector<std::pair<K, int>> c; // insertion order, as the reference's counter
    for (K x : xs) {
        auto it = std::find_if(c.begin(), c.end(), [&](auto& e) { return e.first == x; });
        if (it == c.end()) c.push_back({x, 1});
        else ++it->second;
    }
    auto best = c.begin();
    for (auto it = c.begin(); it != c.end(); ++it)
        if (it->second > best->second) best = it;
    return best->first;
}

// Close the road's small holes (a wheel over one finds no road): each boundary loop under 80 m round that runs the
// other way from the mesh's outer edges, filled with a fan from its middle.
void fill_holes(std::vector<V3>& V, std::vector<RoadInput::Tri>& T, ImportStats* st) {
    auto loops = boundary_loops(T);
    std::unordered_map<Edge, u32, EdgeHash> edge_tri;
    std::vector<double> areas;
    for (u32 t = 0; t < T.size(); ++t) {
        const auto& r = T[t];
        edge_tri[{r.a, r.b}] = t, edge_tri[{r.b, r.c}] = t, edge_tri[{r.c, r.a}] = t;
        const V3 &A = V[r.a], &B = V[r.b], &C = V[r.c];
        areas.push_back((B.x - A.x) * (C.z - A.z) - (B.z - A.z) * (C.x - A.x));
    }
    std::vector<double> sorted = areas;
    std::sort(sorted.begin(), sorted.end());
    size_t h = sorted.size() / 2;
    double med = sorted.size() % 2 ? sorted[h] : (sorted[h - 1] + sorted[h]) / 2;
    auto sign = [](double v) { return v > 0 ? 1 : v < 0 ? -1 : 0; };
    int tri_sign = sign(med);
    size_t filled = 0;
    const size_t nT = T.size();
    (void)nT;
    for (const auto& L : loops) {
        double per = 0, area = 0;
        V3 c{};
        for (size_t i = 0; i < L.size(); ++i) {
            const V3 &p = V[L[i]], &q = V[L[(i + 1) % L.size()]];
            per += std::hypot(q.x - p.x, q.z - p.z);
            area += p.x * q.z - q.x * p.z;
            c.x += p.x, c.y += p.y, c.z += p.z;
        }
        area *= 0.5;
        if (per > 80.0 || std::fabs(area) < 1e-4 || sign(area) == tri_sign) continue;
        std::vector<u8> ss, ff;
        for (size_t i = 0; i < L.size(); ++i) {
            auto it = edge_tri.find({L[i], L[(i + 1) % L.size()]});
            if (it != edge_tri.end()) ss.push_back(T[it->second].surface), ff.push_back(T[it->second].flags);
        }
        u8 sf = ss.empty() ? 0 : most_common(ss), fl = ff.empty() ? 0 : most_common(ff);
        double k = double(L.size());
        u32 ci = u32(V.size());
        V.push_back({c.x / k, c.y / k, c.z / k});
        for (size_t i = 0; i < L.size(); ++i) T.push_back({L[(i + 1) % L.size()], L[i], ci, sf, fl});
        ++filled;
    }
    if (st) st->holes_filled = filled;
    LOG_INFO("GT4 import: road %zu boundary loops, %zu holes filled", loops.size(), filled);
}

// Segments touching (a shared vertex, or vertices within 0.6 m across and 1.5 m in height): previous and next first,
// then the most touching; at most 20, kept symmetric.
std::vector<std::vector<u16>> neighbours(const std::vector<V3>& V, const std::vector<RoadInput::Tri>& T, const std::vector<u32>& sid,
                                         size_t nseg, size_t ring, const std::vector<char>& apart) {
    // (the lap's segments are the first `ring`; the rest are an underpass's, and those `apart` touch none of the lap's)
    std::map<u32, std::set<u32>> vseg;
    for (u32 t = 0; t < T.size(); ++t)
        for (u32 v : {T[t].a, T[t].b, T[t].c}) vseg[v].insert(sid[t]);
    std::map<std::pair<u32, u32>, int> touch;
    for (auto& [v, ss] : vseg)
        for (u32 a : ss)
            for (u32 b : ss)
                if (a != b) ++touch[{a, b}];
    // close vertices of different segments: a 0.6 m hash
    std::vector<u32> vs;
    for (auto& [v, ss] : vseg) vs.push_back(v);
    std::unordered_map<s64, std::vector<size_t>> cells;
    auto key = [](s64 ix, s64 iz) { return (ix << 32) ^ (iz & 0xFFFFFFFF); };
    for (size_t i = 0; i < vs.size(); ++i) cells[key(floordiv(V[vs[i]].x, 0.6), floordiv(V[vs[i]].z, 0.6))].push_back(i);
    for (size_t i = 0; i < vs.size(); ++i) {
        const V3& p = V[vs[i]];
        s64 cx = floordiv(p.x, 0.6), cz = floordiv(p.z, 0.6);
        for (s64 dx = -1; dx <= 1; ++dx)
            for (s64 dz = -1; dz <= 1; ++dz) {
                auto it = cells.find(key(cx + dx, cz + dz));
                if (it == cells.end()) continue;
                for (size_t j : it->second) {
                    if (j <= i) continue;
                    const V3& q = V[vs[j]];
                    if (std::hypot(p.x - q.x, p.z - q.z) > 0.6 || std::fabs(p.y - q.y) >= 1.5) continue;
                    for (u32 a : vseg[vs[i]])
                        for (u32 b : vseg[vs[j]])
                            if (a != b) ++touch[{a, b}], ++touch[{b, a}];
                }
            }
    }
    std::vector<std::vector<u16>> out(nseg);
    for (size_t i = 0; i < nseg; ++i) {
        const bool lap = i < ring;
        u32 p = lap ? u32((i + ring - 1) % ring) : u32(-1), n = lap ? u32((i + 1) % ring) : u32(-1);
        std::vector<std::pair<int, u32>> others;
        for (auto it = touch.lower_bound({u32(i), 0}); it != touch.end() && it->first.first == i; ++it) {
            u32 b = it->first.second;
            if ((b < ring && apart[i]) || (lap && apart[b])) continue;
            if (b != i && b != p && b != n) others.push_back({-it->second, b});
        }
        std::sort(others.begin(), others.end());
        if (lap) out[i] = {u16(p), u16(n)};
        else
            for (const size_t b : {i - 1, i + 1}) // (the pieces of an underpass in a row, whether their vertices meet or not)
                if (b >= ring && b < nseg && std::none_of(others.begin(), others.end(), [&](const auto& o) { return o.second == b; }) &&
                    (apart[i] || apart[b]))
                    out[i].push_back(u16(b));
        for (auto& o : others) out[i].push_back(u16(o.second));
    }
    auto has = [](const std::vector<u16>& l, size_t x) { return std::find(l.begin(), l.end(), u16(x)) != l.end(); };
    for (int round = 0; round < 3; ++round) {
        for (size_t i = 0; i < nseg; ++i)
            if (out[i].size() > 20) {
                std::vector<u16> drop(out[i].begin() + 20, out[i].end());
                out[i].resize(20);
                for (u16 b : drop) {
                    auto it = std::find(out[b].begin(), out[b].end(), u16(i));
                    if (it != out[b].end() && it - out[b].begin() >= (b < ring ? 2 : 0)) out[b].erase(it);
                }
            }
        for (size_t i = 0; i < nseg; ++i)
            for (size_t k = 0; k < out[i].size(); ++k) {
                u16 b = out[i][k];
                if (!has(out[b], i) && out[b].size() < 20) out[b].push_back(u16(i));
            }
    }
    return out;
}

// --- Checkpoints ---------------------------------------------------------------------------------------------------

// {x0, z0, x1, z1, distance, dir x, dir z, d}: the direction against travel, d the plane's constant.
using Gate = std::array<double, 8>;

bool in_span(const std::vector<Gate>& R, size_t i, double x, double z) {
    const Gate &A = R[i], &B = R[(i + 1) % R.size()];
    double pa = A[5] * x + A[6] * z + A[7], pb = B[5] * x + B[6] * z + B[7];
    double c0 = (B[0] - A[0]) * (z - A[1]) - (B[1] - A[1]) * (x - A[0]);
    double c1 = (B[2] - A[2]) * (z - A[3]) - (B[3] - A[3]) * (x - A[2]);
    return pa <= 0 && pb >= 0 && c0 >= 0 && c1 <= 0;
}

std::vector<Gate> checkpoint_records(const RoadInput& in) {
    size_t n = in.gates.size();
    std::vector<V3> mid(n);
    for (size_t i = 0; i < n; ++i) {
        const auto& g = in.gates[i];
        mid[i] = {(g.left.x + g.right.x) / 2, (g.left.y + g.right.y) / 2, (g.left.z + g.right.z) / 2};
    }
    std::vector<Gate> R(n);
    for (size_t i = 0; i < n; ++i) {
        const V3 &a = in.gates[i].left, &b = in.gates[i].right;
        const V3 &nx = mid[(i + 1) % n], &pv = mid[(i + n - 1) % n];
        double tx = nx.x - pv.x, tz = nx.z - pv.z;
        double gx = b.x - a.x, gz = b.z - a.z, L = std::max(1e-9, std::hypot(gx, gz));
        double nrx = -gz / L, nrz = gx / L;
        if (nrx * tx + nrz * tz > 0) nrx = -nrx, nrz = -nrz;
        R[i] = {a.x, a.z, b.x, b.z, in.gates[i].v, nrx, nrz, -(nrx * a.x + nrz * a.z)};
    }
    // which end is "0": the game's end-line tests must pass in the middle between two gates
    auto ok = [&](const std::vector<Gate>& G) {
        int good = 0;
        for (size_t i = 0; i < n; ++i) {
            double x = (G[i][0] + G[i][2] + G[(i + 1) % n][0] + G[(i + 1) % n][2]) / 4;
            double z = (G[i][1] + G[i][3] + G[(i + 1) % n][1] + G[(i + 1) % n][3]) / 4;
            good += in_span(G, i, x, z);
        }
        return good;
    };
    std::vector<Gate> sw = R;
    for (auto& g : sw) std::swap(g[0], g[2]), std::swap(g[1], g[3]);
    int g1 = ok(R), g2 = ok(sw);
    if (g2 > g1) R = sw, g1 = g2;
    LOG_INFO("GT4 import: %zu checkpoints, the middle of %d spans passes the game's test", n, g1);
    return R;
}

} // namespace

// A mod's gates may reach across each other inside a tight corner: a car there is in no span between two of them, so the
// game has no lap distance for it and its driver no place on the line. Each end that reaches past another gate near it is
// drawn back to just short of where they cross, towards the main line (`line`, world x, z). The number trimmed.
size_t trim_gates(std::vector<RoadInput::Gate>& gates, const std::vector<std::pair<double, double>>& line) {
    const size_t n = gates.size();
    if (n < 4) return 0;
    std::vector<double> at(n, 0.5); // where along each the main line passes
    for (size_t i = 0; i < n; ++i) {
        const V3 &a = gates[i].left, &b = gates[i].right;
        double best = 2;
        for (size_t k = 0; k < line.size(); ++k) {
            const auto &p = line[k], &q = line[(k + 1) % line.size()];
            const double t = seg_cross(a.x, a.z, b.x, b.z, p.first, p.second, q.first, q.second);
            if (t >= 0 && std::fabs(t - 0.5) < std::fabs(best - 0.5)) best = t;
        }
        if (best <= 1) at[i] = best;
    }
    std::vector<double> lo(n, 0), hi(n, 1);
    for (size_t i = 0; i < n; ++i)
        for (size_t k = 1; k <= std::min<size_t>(12, n / 2); ++k) {
            const size_t j = (i + k) % n;
            const V3 &a = gates[i].left, &b = gates[i].right, &c = gates[j].left, &d = gates[j].right;
            const double t = seg_cross(a.x, a.z, b.x, b.z, c.x, c.z, d.x, d.z), u = seg_cross(c.x, c.z, d.x, d.z, a.x, a.z, b.x, b.z);
            if (t < 0 || u < 0) continue;
            for (const auto& [g, w] : {std::pair<size_t, double>{i, t}, {j, u}}) {
                const double in = w + (at[g] - w) * 0.05;
                if (w < at[g]) lo[g] = std::max(lo[g], in);
                else hi[g] = std::min(hi[g], in);
            }
        }
    size_t trimmed = 0;
    for (size_t i = 0; i < n; ++i) {
        if (lo[i] <= 0 && hi[i] >= 1) continue;
        const V3 a = gates[i].left, b = gates[i].right;
        const auto on = [&](double t) { return V3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; };
        gates[i].left = on(lo[i]), gates[i].right = on(hi[i]);
        ++trimmed;
    }
    return trimmed;
}

namespace {

// --- Walls ---------------------------------------------------------------------------------------------------------

// Wall loops GT3's collision cannot use: narrow ones (under 3 m wide on average) and small ones (under 4 m across),
// the biggest loop always kept.
std::vector<RoadInput::Wall> drop_islands(const std::vector<RoadInput::Wall>& W, ImportStats* st) {
    std::vector<std::pair<size_t, size_t>> loops;
    for (size_t i = 0; i < W.size();) {
        size_t n = std::max<size_t>(1, W[i].tag & 0xFFFF);
        n = std::min(n, W.size() - i);
        loops.push_back({i, n});
        i += n;
    }
    if (loops.empty()) return W;
    size_t big = 0;
    for (size_t k = 0; k < loops.size(); ++k)
        if (loops[k].second > loops[big].second) big = k;
    std::vector<RoadInput::Wall> keep;
    size_t dropped = 0;
    for (size_t k = 0; k < loops.size(); ++k) {
        auto [s, n] = loops[k];
        double area = 0, per = 0, x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
        for (size_t i = 0; i < n; ++i) {
            const V3 &p = W[s + i].p, &q = W[s + (i + 1) % n].p;
            area += p.x * q.z - q.x * p.z;
            per += std::hypot(q.x - p.x, q.z - p.z);
            x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), z0 = std::min(z0, p.z), z1 = std::max(z1, p.z);
        }
        area = std::fabs(area) / 2;
        double diag = std::hypot(x1 - x0, z1 - z0);
        if (k != big && (diag < 4.0 || 2 * area / std::max(per, 1e-9) < 3.0)) {
            ++dropped;
            continue;
        }
        keep.insert(keep.end(), W.begin() + long(s), W.begin() + long(s + n));
    }
    if (st) st->wall_loops_dropped = dropped;
    return keep;
}

} // namespace

// A mod's walls may be single lines, each a loop that runs there and back over the same points (a course file made from
// another game's barriers). GT3's wall segments stop a car from one side only and push out the points beyond them, so such
// a loop holds nothing. Each is made a solid one: its line as the face towards the nearest driving line (`road`, world
// x, z) and away from the tarmac (`tarmac`), closed `deep` metres behind it; pieces that meet are joined first. One with
// tarmac or a driving line close on both sides gets less depth, or is left out. Loops with a width of their own stay as they are.
std::vector<RoadInput::Wall> solid_walls(const std::vector<RoadInput::Wall>& W, const std::vector<std::pair<double, double>>& road,
                                         const std::function<bool(double, double)>& tarmac, size_t* made, double deep) {
    std::vector<RoadInput::Wall> out;
    std::vector<std::vector<V3>> faces;
    const auto nearest = [&](double x, double z) {
        double best = 1e300;
        for (const auto& [a, b] : road) best = std::min(best, (a - x) * (a - x) + (b - z) * (b - z));
        return std::sqrt(best);
    };
    for (size_t i = 0; i < W.size();) {
        const size_t n = std::min(std::max<size_t>(1, W[i].tag & 0xFFFF), W.size() - i);
        const auto same = [&](size_t a, size_t b) { return std::hypot(W[i + a].p.x - W[i + b].p.x, W[i + a].p.z - W[i + b].p.z) < 0.01; };
        bool line = n >= 2 && n % 2 == 0;
        for (size_t k = 1; line && k < n / 2; ++k) line = same(k, n - k);
        if (line) {
            std::vector<V3> f;
            for (size_t k = 0; k <= n / 2; ++k) f.push_back(W[i + k].p);
            faces.push_back(std::move(f));
        } else {
            out.insert(out.end(), W.begin() + long(i), W.begin() + long(i + n));
        }
        i += n;
    }
    // Normals to the left of the travel along a face; the face turned so the road is on its right.
    const auto normals = [](const std::vector<V3>& f) {
        std::vector<std::pair<double, double>> N;
        for (size_t k = 0; k < f.size(); ++k) {
            const V3 &a = f[k ? k - 1 : 0], &b = f[std::min(k + 1, f.size() - 1)];
            const double dx = b.x - a.x, dz = b.z - a.z, L = std::max(1e-9, std::hypot(dx, dz));
            N.push_back({-dz / L, dx / L});
        }
        return N;
    };
    for (std::vector<V3>& f : faces) {
        const auto N = normals(f);
        double left = 0, right = 0;
        int paved_left = 0, paved_right = 0;
        for (size_t k = 0; k < f.size(); ++k) {
            for (const double d : {1.0, 2.0, 3.0, 4.0}) {
                paved_left += tarmac(f[k].x + d * N[k].first, f[k].z + d * N[k].second);
                paved_right += tarmac(f[k].x - d * N[k].first, f[k].z - d * N[k].second);
            }
            left += nearest(f[k].x + 2 * N[k].first, f[k].z + 2 * N[k].second);
            right += nearest(f[k].x - 2 * N[k].first, f[k].z - 2 * N[k].second);
        }
        if (paved_left != paved_right ? paved_left > paved_right : left < right) std::reverse(f.begin(), f.end());
    }
    for (bool joined = true; joined;) {
        joined = false;
        for (size_t a = 0; a < faces.size() && !joined; ++a)
            for (size_t b = 0; b < faces.size() && !joined; ++b) {
                if (a == b || faces[a].size() + faces[b].size() > 400) continue;
                const V3 &e = faces[a].back(), &st = faces[b].front();
                if (std::hypot(e.x - st.x, e.z - st.z) > 0.3) continue;
                faces[a].insert(faces[a].end(), faces[b].begin() + 1, faces[b].end());
                faces.erase(faces.begin() + long(b));
                joined = true;
            }
    }
    size_t count = 0;
    for (const std::vector<V3>& f : faces) {
        const auto N = normals(f);
        std::vector<V3> loop = f;
        double reach = 0;
        for (size_t k = 1; k < f.size(); ++k) reach += std::hypot(f[k].x - f[k - 1].x, f[k].z - f[k - 1].z);
        if (reach < 1.0) continue;
        double d = deep;
        for (size_t k = 0; k < f.size(); ++k) { // (kept 3 m off a driving line behind it)
            double room = deep;
            const auto free = [&](double at) {
                const double x = f[k].x + at * N[k].first, z = f[k].z + at * N[k].second;
                return nearest(x, z) >= 3.0 && !tarmac(x, z);
            };
            while (room > 1.0 && !(free(room) && free(room / 2))) room -= 0.5;
            d = std::min(d, room);
        }
        if (d <= 1.0) continue;
        for (size_t k = f.size(); k-- > 0;) loop.push_back({f[k].x + d * N[k].first, f[k].y, f[k].z + d * N[k].second});
        double area = 0;
        for (size_t k = 0; k < loop.size(); ++k) {
            const V3 &p = loop[k], &q = loop[(k + 1) % loop.size()];
            area += p.x * q.z - q.x * p.z;
        }
        if (area < 0) std::reverse(loop.begin(), loop.end()); // (an island's way round)
        const u32 n = u32(loop.size());
        for (u32 k = 0; k < n; ++k) out.push_back({loop[k], k == 0 ? n : k + 1 == n ? (0x10000u - n) & 0xFFFFu : 0u});
        ++count;
    }
    if (made) *made = count;
    return out;
}

namespace {

// --- The lookup grids ----------------------------------------------------------------------------------------------

// cell -> segment -> ids
using CellItems = std::map<size_t, std::map<u32, std::vector<u32>>>;

Bytes lookup_grid(const std::vector<double>& xs, const std::vector<double>& zs, const CellItems& items, size_t base) {
    Bytes head;
    push<u32>(head, 0);
    push<s16>(head, s16(xs.size()));
    push<s16>(head, s16(zs.size()));
    for (double x : xs) push<float>(head, float(x));
    for (double z : zs) push<float>(head, float(z));
    size_t ncell = (xs.size() - 1) * (zs.size() - 1);
    size_t cells_at = base + head.size(), lists_at = cells_at + 4 * ncell;
    Bytes lists(4, 0); // the shared empty list
    std::vector<u32> offs;
    for (size_t c = 0; c < ncell; ++c) {
        auto it = items.find(c);
        if (it == items.end() || it->second.empty()) {
            offs.push_back(u32(lists_at));
            continue;
        }
        offs.push_back(u32(lists_at + lists.size()));
        for (const auto& [sg, idsv] : it->second) {
            std::vector<u32> ids = idsv;
            std::sort(ids.begin(), ids.end());
            for (size_t k = 0; k < ids.size(); k += 4000) {
                size_t m = std::min<size_t>(4000, ids.size() - k);
                push<u16>(lists, u16(m));
                push<u16>(lists, u16(sg));
                for (size_t j = 0; j < m; ++j) push<u16>(lists, u16(ids[k + j]));
            }
        }
        push<u32>(lists, 0);
    }
    put<u32>(head, 0, u32(cells_at));
    for (u32 o : offs) push<u32>(head, o);
    head.insert(head.end(), lists.begin(), lists.end());
    return head;
}

// --- GT4's lines for GT3's drivers ----------------------------------------------------------------------------------

// GT4's drivers keep to their lines; GT3's aim a few metres ahead along them and take a corner's speed from its arc
// (sim/exact/tick_ai_plan.cpp ai_corner_speed). Where that fails on a GT4 line:
// - Arcs under 9 m (only Costa di Amalfi's double hairpin, 5.6 to 8 m): 15 km/h slower. At the speed the radius gives,
//   GT3's drivers reached the apex 2 m wide, their aim swung past the 60 degrees at which they brake (tick_ai.cpp,
//   DecideK::theta), and they stopped and backed up every lap. Widening the arcs moved the stop with them.
// - Single places, by course (each the point within 3 m of x, y in GT4's frame): the point and the next one moved out
//   from the point's arc's centre, and the point's speed adjusted. Citta di Aria: a building's corner juts into the
//   road 1.3 m inside the S after the long straight; the cars came in from 210 km/h and hit it. Moving the line out
//   further, or more of its points, made it worse; a shorter look ahead made the cars weave all round the lap. Hong
//   Kong: the hairpin after the 550 m straight, where the field brakes from 250 km/h in a pack and cars pushed into its
//   paved run-off back out (32 cars, 3 laps: reversing there 115-125 samples, 15 km/h slower about 90; 10 or 20 km/h,
//   or the apex moved 4-10 m out into the run-off: no better or worse). And its last turn, the left onto the start
//   straight: the cars took the 28 m apex at 76 km/h, ran 4 m outside the line on the exit and steered back in to it at
//   full throttle, scrubbing to 66 km/h (and down to first) for 30 m. The apex 10 km/h slower and the exit's two
//   points 3 m out: through the turn 7.8 s from 8.3, 106 km/h 45 m on from 84, the field's laps 0.3 s faster
//   (8 cars, 8 laps). The exit 5 m out, or 15 km/h more on it: slower.
// - Line edits of our own (kLineEdits, as a line editor's file, applied before the player's): see there.
void fit_lines_to_gt3(const std::string& course, std::vector<LinePoint>& L) {
    for (LinePoint& p : L)
        if (p.kind && p.r != 0 && std::fabs(p.r) < 9.0) p.speed = std::max(-127, p.speed - 15);
    struct Fix {
        const char* course;
        double x, y, out;
        int speed;
    };
    static const Fix fixes[] = {
        {"assisi", 599.6, -293.4, 1.5, -10},
        {"hongkong", 309.6, 176.7, 0.0, -15}, // the hairpin after the long straight (13.6 m apex)
        {"hongkong", -192.7, 702.6, 0.0, -10}, // the last turn's apex (28 m) and its exit 3 m out: see below
        {"hongkong", -206.4, 712.3, 3.0, 0},
        {"r_mini", 48.6, 252.9, -3.0, 0},     // onto the straight 3 m in from the pit wall's end (cars hit it, then pitted)
        {"nurburgring", 755.5, 1594.5, -2.0, 0}, // the right passing line 2 m off the pit wall's nose near the lap's end
    };
    const size_t n = L.size();
    for (const Fix& f : fixes) {
        if (course != f.course) continue;
        for (size_t i = 0; i < n; ++i) {
            LinePoint& p = L[i];
            if (std::hypot(p.x - f.x, p.y - f.y) > 3.0 || !p.kind || p.r == 0) continue;
            const double cx = p.x - std::cos(p.h) * p.r, cy = p.y - std::sin(p.h) * p.r;
            for (LinePoint* q : {&L[i], &L[(i + 1) % n]}) {
                const double R = std::hypot(q->x - cx, q->y - cy);
                if (R < 1e-6) continue;
                q->x += (q->x - cx) / R * f.out, q->y += (q->y - cy) / R * f.out;
                if (q->kind && q->r != 0) q->r += q->r > 0 ? f.out : -f.out;
            }
            p.speed = std::clamp(p.speed + f.speed, -127, 127);
            break;
        }
    }
}

// --- The drivers' file -----------------------------------------------------------------------------------------------

Bytes write_ai(const std::map<int, const std::vector<LinePoint>*>& lines, const std::vector<int>& brake,
               const std::function<int(int, double, double)>& seg_of, const std::string& stamp, ImportStats* st) {
    Bytes body(0x48, 0);
    u32 offs[7] = {};
    size_t miss_all = 0;
    for (const auto& [li, pts] : lines) {
        offs[li] = u32(body.size());
        push<u32>(body, u32(pts->size()));
        for (size_t pi = 0; pi < pts->size(); ++pi) {
            const LinePoint& p = (*pts)[pi];
            int seg = seg_of(li, -p.x, p.y);
            if (seg < 0) ++miss_all, seg = 0;
            // (the passing lines take the main line's brake adjustments point by point; the pit lines their own)
            int b = li == 2 || li == 3 ? p.brake : pi < brake.size() ? brake[pi] : 0;
            s32 flags = s32((p.kind ? 1 : 0) | ((b & 0xFF) << 8) | ((p.speed & 0xFF) << 16));
            s32 hk = rnd(p.h * 4096 / (2 * kPi)) & 0xFFFF;
            s32 rec[10] = {flags, rnd(p.x * 4096), rnd(p.y * 4096), 0, seg, 0, p.kind ? rnd(p.r * 4096) : 0, 0, 0, hk};
            for (s32 v : rec) push<s32>(body, v);
        }
    }
    put<u32>(body, 4, 8);
    put<u32>(body, 8, 0);
    for (int i = 0; i < 7; ++i) put<u32>(body, 0x0C + 4 * size_t(i), offs[i]);
    std::memcpy(body.data() + 0x28, stamp.data(), std::min<size_t>(stamp.size(), 0x20));
    while (body.size() % 16) body.push_back(0);
    put<u32>(body, 0, u32(body.size()));
    if (st) st->line_points_off_road = miss_all;
    return body;
}

std::string now_stamp() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char b[40];
    std::strftime(b, sizeof b, "build %m/%d/%y %H:%M:%S\n", &tm);
    return b;
}

} // namespace

// --- The road section --------------------------------------------------------------------------------------------------

std::vector<RoadInput::Wall> thin_walls_to_lines(const std::vector<RoadInput::Wall>& W, const std::function<bool(const V3&)>& chosen) {
    std::vector<RoadInput::Wall> out;
    for (size_t i = 0; i < W.size();) {
        const size_t n = std::min(std::max<size_t>(1, W[i].tag & 0xFFFF), W.size() - i);
        double area = 0, per = 0;
        bool all = n >= 4;
        for (size_t k = 0; k < n; ++k) {
            const V3 &a = W[i + k].p, &b = W[i + (k + 1) % n].p;
            area += a.x * b.z - b.x * a.z, per += std::hypot(b.x - a.x, b.z - a.z);
        }
        for (size_t k = 0; k < n && all; ++k) all = chosen(W[i + k].p);
        if (!all || std::fabs(area) / std::max(per, 1e-9) >= 1.0 || per < 8) {
            out.insert(out.end(), W.begin() + long(i), W.begin() + long(i + n));
            i += n;
            continue;
        }
        // The strip's ends: the two short edges its outline turns back at. Its side runs from one to the other.
        std::vector<size_t> ends;
        for (size_t k = 0; k < n; ++k) {
            const V3 &o = W[i + (k + n - 1) % n].p, &a = W[i + k].p, &b = W[i + (k + 1) % n].p, &c = W[i + (k + 2) % n].p;
            if (std::hypot(b.x - a.x, b.z - a.z) < 1.0 && (a.x - o.x) * (c.x - b.x) + (a.z - o.z) * (c.z - b.z) < 0) ends.push_back(k);
        }
        std::vector<V3> side;
        if (ends.size() == 2)
            for (size_t k = ends[0] + 1; k <= ends[1]; ++k) side.push_back(W[i + k].p);
        if (side.size() < 2) { // (not a plain strip: as it was)
            out.insert(out.end(), W.begin() + long(i), W.begin() + long(i + n));
            i += n;
            continue;
        }
        const size_t m = side.size(), count = 2 * (m - 1);
        for (size_t k = 0; k < count; ++k) out.push_back({side[k < m ? k : count - k], k == 0 ? u32(count) : k + 1 == count ? u32(u16(-s16(count))) : 0u});
        i += n;
    }
    return out;
}

bool ease_pit_exit(const std::vector<LinePoint>& lane, std::vector<LinePoint>& stop, double speed) {
    const size_t n = lane.size(), m = stop.size();
    if (n < 4 || m < 4) return false;
    const auto nearest = [&](const LinePoint& p) {
        size_t k = 0;
        double best = 1e300;
        for (size_t i = 0; i < n; ++i)
            if (const double d = std::hypot(lane[i].x - p.x, lane[i].y - p.y); d < best) best = d, k = i;
        return k;
    };
    const size_t box = nearest(stop[m - 4]), end = nearest(stop[m - 3]);
    double way = 0;
    std::vector<std::pair<double, size_t>> before; // (the way from the last box, and the lane's points on it)
    for (size_t k = 0, i = box; i != end && k < n; ++k, i = (i + 1) % n) {
        before.push_back({way, i});
        if (lane[i].kind && std::fabs(lane[i].r) > 0.1 && speed * speed / std::fabs(lane[i].r) > 8.0) { // (tyres of a road car hold about 9)
            // 60 m to slow down in, but a car's length and the box's end behind it
            const double at = std::max(way - 60, std::min(way, 12.0));
            size_t j = 0;
            while (j + 1 < before.size() && before[j + 1].first <= at) ++j;
            const LinePoint &a = lane[before[j].second], &b = lane[(before[j].second + 1) % n];
            const double len = std::hypot(b.x - a.x, b.y - a.y), u = a.kind || len < 1e-6 ? 0 : std::clamp((at - before[j].first) / len, 0.0, 1.0);
            stop[m - 3].x = a.x + (b.x - a.x) * u, stop[m - 3].y = a.y + (b.y - a.y) * u, stop[m - 3].h = a.h;
            return true;
        }
        way += std::hypot(lane[(i + 1) % n].x - lane[i].x, lane[(i + 1) % n].y - lane[i].y);
    }
    return false;
}

std::vector<RoadInput::Under> find_underpass(const RoadInput& in, const std::vector<std::pair<double, double>>& lane) {
    const size_t n = lane.size();
    if (n < 3) return {};
    const auto cell = [](double v) { return s64(std::floor(v / 8)); };
    std::map<std::pair<s64, s64>, std::vector<size_t>> cells;
    for (size_t t = 0; t < in.T.size(); ++t) {
        const V3 &a = in.V[in.T[t].a], &b = in.V[in.T[t].b], &c = in.V[in.T[t].c];
        for (s64 x = cell(std::min({a.x, b.x, c.x})); x <= cell(std::max({a.x, b.x, c.x})); ++x)
            for (s64 z = cell(std::min({a.z, b.z, c.z})); z <= cell(std::max({a.z, b.z, c.z})); ++z) cells[{x, z}].push_back(t);
    }
    // The road's heights under each point of the lane.
    std::vector<std::vector<double>> h(n);
    for (size_t i = 0; i < n; ++i) {
        const auto [x, z] = lane[i];
        const auto it = cells.find({cell(x), cell(z)});
        if (it == cells.end()) continue;
        for (const size_t t : it->second) {
            const V3 &a = in.V[in.T[t].a], &b = in.V[in.T[t].b], &c = in.V[in.T[t].c];
            const double det = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
            if (std::fabs(det) < 1e-9) continue;
            const double u = ((b.z - c.z) * (x - c.x) + (c.x - b.x) * (z - c.z)) / det, v = ((c.z - a.z) * (x - c.x) + (a.x - c.x) * (z - c.z)) / det;
            if (u < 0 || v < 0 || u + v > 1) continue;
            h[i].push_back(u * a.y + v * b.y + (1 - u - v) * c.y);
        }
    }
    const auto spread = [](const std::vector<double>& v) {
        const auto [lo, hi] = std::minmax_element(v.begin(), v.end());
        return *hi - *lo;
    };
    // The lane's own height: followed from a point with one level, always the nearest to the last.
    size_t first = n;
    for (size_t i = 0; i < n && first == n; ++i)
        if (!h[i].empty() && spread(h[i]) < 0.5) first = i;
    if (first == n) return {};
    std::vector<double> y(n);
    double last = h[first][0];
    for (size_t k = 0; k < n; ++k) {
        const size_t i = (first + k) % n;
        for (double best = 1e300; const double v : h[i])
            if (std::fabs(v - last) < best) best = std::fabs(v - last), y[i] = v;
        if (h[i].empty()) y[i] = last;
        last = y[i];
    }
    std::vector<char> on(n, 0);
    for (size_t i = 0; i < n; ++i)
        for (const double v : h[i]) on[i] |= std::fabs(v - y[i]) > 1.5;
    for (size_t w = 0; w < in.walls.size();) {
        const size_t m = std::min(std::max<size_t>(1, in.walls[w].tag & 0xFFFF), in.walls.size() - w);
        for (size_t j = 0; j < m; ++j) {
            const V3 &a = in.walls[w + j].p, &b = in.walls[w + (j + 1) % m].p;
            for (size_t i = 0; i < n; ++i) {
                const auto &p = lane[i], &q = lane[(i + 1) % n];
                if (std::min(a.x, b.x) > std::max(p.first, q.first) || std::max(a.x, b.x) < std::min(p.first, q.first) ||
                    std::min(a.z, b.z) > std::max(p.second, q.second) || std::max(a.z, b.z) < std::min(p.second, q.second))
                    continue;
                const double rx = q.first - p.first, rz = q.second - p.second, sx = b.x - a.x, sz = b.z - a.z, den = rx * sz - rz * sx;
                if (std::fabs(den) < 1e-12) continue;
                const double t = ((a.x - p.first) * sz - (a.z - p.second) * sx) / den, u = ((a.x - p.first) * rz - (a.z - p.second) * rx) / den;
                if (t < 0 || t > 1 || u < 0 || u > 1) continue;
                if (std::fabs(a.y + (b.y - a.y) * u - y[i]) > 1.5) on[i] = 1;
            }
        }
        w += m;
    }
    // 30 m more at both ends.
    std::vector<char> in_it = on;
    const auto step = [&](size_t i) { return std::hypot(lane[(i + 1) % n].first - lane[i].first, lane[(i + 1) % n].second - lane[i].second); };
    for (size_t i = 0; i < n; ++i) {
        if (!on[i]) continue;
        double d = 0;
        for (size_t k = 0; k < n && d < 30; ++k) d += step((i + k) % n), in_it[(i + k + 1) % n] = 1;
        d = 0;
        for (size_t k = 1; k <= n && d < 30; ++k) d += step((i + n - k) % n), in_it[(i + n - k) % n] = 1;
    }
    size_t out_of = n;
    for (size_t i = 0; i < n && out_of == n; ++i)
        if (!in_it[i]) out_of = i;
    if (out_of == n) return {};
    std::vector<RoadInput::Under> r;
    int piece = -1;
    double run = 0;
    for (size_t k = 1; k < n; ++k) {
        const size_t i = (out_of + k) % n;
        if (!in_it[i]) continue;
        const bool begins = !in_it[(i + n - 1) % n];
        if (begins || run >= 15) ++piece, run = 0;
        run += step(i);
        r.push_back({{lane[i].first, y[i], lane[i].second}, piece});
    }
    return r;
}

RoadOutput build_road(const RoadInput& in0, const std::vector<LinePoint>& L6, const std::vector<LinePoint>& right_line,
                      const std::vector<LinePoint>& left_line, u32 course_id, const std::string& stamp, ImportStats* st) {
    const Main main = line_lap(L6, in0, st);
    LOG_INFO("GT4 import: main line %zu points", main.pos.size());
    std::vector<V3> V = in0.V;
    std::vector<RoadInput::Tri> T = in0.T;
    fill_holes(V, T, st);
    const double lap = in0.lap;

    // segments by the lap distance of each triangle's centre
    size_t nseg = std::max<size_t>(3, size_t(std::nearbyint(lap / kSegLen)));
    double seg_len = lap / double(nseg);
    std::vector<u32> sid(T.size());
    // An underpass's road and walls go into segments of their own after the lap's (RoadInput::underpass).
    const size_t ring = nseg;
    int pieces = 0;
    for (const auto& u : in0.underpass) pieces = std::max(pieces, u.piece + 1);
    nseg += size_t(pieces);
    std::vector<char> apart(nseg, 0);
    {
        // (the first and last piece of each stretch meet the lap's road: a stretch's points follow one another)
        std::vector<char> mouth(size_t(pieces), 0);
        for (size_t i = 0; i < in0.underpass.size(); ++i) {
            const auto& u = in0.underpass[i];
            const auto far = [&](size_t j) { return std::hypot(in0.underpass[j].p.x - u.p.x, in0.underpass[j].p.z - u.p.z) > 10; };
            if (i == 0 || i + 1 == in0.underpass.size() || far(i - 1) || far(i + 1)) mouth[size_t(u.piece)] = 1;
        }
        for (int k = 0; k < pieces; ++k) apart[ring + size_t(k)] = !mouth[size_t(k)];
    }
    const auto under = [&](double x, double y, double z, double reach) { // the piece of underpass a point is in, or -1
        double best = reach;
        int piece = -1;
        for (const auto& u : in0.underpass)
            if (std::fabs(u.p.y - y) < 1.0)
                if (const double d = std::hypot(u.p.x - x, u.p.z - z); d < best) best = d, piece = u.piece;
        return piece;
    };
    std::vector<Seg> segs(nseg);
    for (u32 t = 0; t < T.size(); ++t) {
        const V3 &a = V[T[t].a], &b = V[T[t].b], &c = V[T[t].c];
        double s = main.lap_s({(a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3, (a.z + b.z + c.z) / 3});
        sid[t] = u32(std::min<s64>(s64(ring) - 1, s64(s / seg_len)));
        const u32 on_lap = sid[t];
        if (const int u = pieces ? under((a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3, (a.z + b.z + c.z) / 3, 8.0) : -1; u >= 0) {
            sid[t] = u32(ring + size_t(u));
            if (segs[sid[t]].tris.empty()) segs[sid[t]].s0 = double(on_lap) * seg_len, segs[sid[t]].s1 = double(on_lap + 1) * seg_len;
        }
        segs[sid[t]].tris.push_back(t);
    }
    for (size_t i = 0; i < nseg; ++i) {
        Seg& g = segs[i];
        if (i < ring) g.s0 = double(i) * seg_len, g.s1 = double(i + 1) * seg_len;
        std::vector<u32> used;
        for (u32 t : g.tris) used.insert(used.end(), {T[t].a, T[t].b, T[t].c});
        std::sort(used.begin(), used.end());
        used.erase(std::unique(used.begin(), used.end()), used.end());
        g.verts = used;
        if (used.size() > 0xFFFF) throw FormatError("GT4 course: a road segment has too many vertices");
        auto loc = [&](u32 v) { return u16(std::lower_bound(used.begin(), used.end(), v) - used.begin()); };
        for (u32 t : g.tris) g.local.push_back({loc(T[t].a), loc(T[t].b), loc(T[t].c)});
    }
    if (st) st->segments = nseg, st->triangles = T.size(), st->lap = float(lap);
    auto nb = neighbours(V, T, sid, nseg, ring, apart);
    auto R = checkpoint_records(in0);
    if (st) st->checkpoints = R.size();

    // each segment's checkpoint spans: those holding any of its triangles' points, and those over its lap range
    std::vector<std::vector<u16>> seg_cps(nseg);
    for (size_t gi = 0; gi < nseg; ++gi) {
        const Seg& g = segs[gi];
        std::set<u16> ids;
        if (!g.tris.empty()) {
            std::vector<std::pair<double, double>> pts;
            for (u32 t : g.tris) {
                const V3 &a = V[T[t].a], &b = V[T[t].b], &c = V[T[t].c];
                pts.push_back({(a.x + b.x + c.x) / 3, (a.z + b.z + c.z) / 3});
            }
            for (u32 k = 0; k < 3; ++k)
                for (u32 t : g.tris) {
                    const V3& p = V[k == 0 ? T[t].a : k == 1 ? T[t].b : T[t].c];
                    pts.push_back({p.x, p.z});
                }
            for (size_t i = 0; i < R.size(); ++i) {
                double ds = pmod(R[i][4] - (g.s0 + g.s1) / 2 + lap / 2, lap) - lap / 2;
                if (std::fabs(ds) >= 250 + (g.s1 - g.s0) / 2) continue;
                for (auto& [x, z] : pts)
                    if (in_span(R, i, x, z)) {
                        ids.insert(u16(i));
                        break;
                    }
            }
        }
        for (size_t i = 0; i < R.size(); ++i) {
            double a = R[i][4], b = R[(i + 1) % R.size()][4];
            if (b < a) b += lap;
            for (double off : {0.0, lap})
                if (a < g.s1 + off + 5 && b > g.s0 + off - 5) ids.insert(u16(i));
        }
        seg_cps[gi].assign(ids.begin(), ids.end());
    }

    // walls, and the lookup grids' extent
    const std::vector<RoadInput::Wall> W = in0.walls_solid ? in0.walls : drop_islands(in0.walls, st);
    if (st) st->walls = W.size();
    double lox = 1e300, loz = 1e300, hix = -1e300, hiz = -1e300;
    for (const V3& v : V) lox = std::min(lox, v.x), loz = std::min(loz, v.z), hix = std::max(hix, v.x), hiz = std::max(hiz, v.z);
    for (const auto& w : W) lox = std::min(lox, w.p.x), loz = std::min(loz, w.p.z), hix = std::max(hix, w.p.x), hiz = std::max(hiz, w.p.z);
    double x0 = std::floor(lox / kCell) * kCell - kCell, z0 = std::floor(loz / kCell) * kCell - kCell;
    size_t nx = size_t(std::ceil((hix - x0) / kCell)) + 2, nz = size_t(std::ceil((hiz - z0) / kCell)) + 2;
    if (nx > 32000 || nz > 32000) throw FormatError("GT4 course: too large for GT3's road grid");
    std::vector<double> xs(nx), zs(nz);
    for (size_t i = 0; i < nx; ++i) xs[i] = x0 + kCell * double(i);
    for (size_t i = 0; i < nz; ++i) zs[i] = z0 + kCell * double(i);
    s64 nx1 = s64(nx) - 1, nz1 = s64(nz) - 1;
    CellItems tri_cells, wall_cells;
    for (size_t gi = 0; gi < nseg; ++gi)
        for (size_t li = 0; li < segs[gi].tris.size(); ++li) {
            const auto& t = T[segs[gi].tris[li]];
            double ax = std::min({V[t.a].x, V[t.b].x, V[t.c].x}), bx = std::max({V[t.a].x, V[t.b].x, V[t.c].x});
            double az = std::min({V[t.a].z, V[t.b].z, V[t.c].z}), bz = std::max({V[t.a].z, V[t.b].z, V[t.c].z});
            s64 ix0 = floordiv(ax - xs[0], kCell), ix1 = floordiv(bx - xs[0], kCell);
            s64 iz0 = floordiv(az - zs[0], kCell), iz1 = floordiv(bz - zs[0], kCell);
            for (s64 iz = std::max<s64>(0, iz0); iz <= std::min(nz1 - 1, iz1); ++iz)
                for (s64 ix = std::max<s64>(0, ix0); ix <= std::min(nx1 - 1, ix1); ++ix)
                    tri_cells[size_t(iz * nx1 + ix)][u32(gi)].push_back(u32(li));
        }
    // wall points filed by lap distance like the road's triangles (a wall is in the car's piece or a neighbour)
    for (size_t i = 0; i < W.size(); ++i) {
        double s = main.lap_s(W[i].p);
        u32 wseg = u32(std::min<s64>(s64(ring) - 1, s64(s / seg_len)));
        if (const int u = pieces ? under(W[i].p.x, W[i].p.y, W[i].p.z, W[i].under ? 30.0 : 8.0) : -1; u >= 0) wseg = u32(ring + size_t(u));
        s64 ix = floordiv(W[i].p.x - xs[0], kCell), iz = floordiv(W[i].p.z - zs[0], kCell);
        wall_cells[size_t(iz * nx1 + ix)][wseg].push_back(u32(i));
    }

    // layout
    Bytes out(0x60, 0);
    auto place = [&](const Bytes& b, size_t align = 16) {
        while (out.size() % align) out.push_back(0);
        size_t at = out.size();
        out.insert(out.end(), b.begin(), b.end());
        return at;
    };
    // markers: the start, then two sector marks at a third and two thirds of the lap
    Bytes marks;
    struct Mark {
        u16 a;
        s16 b;
        float v;
    };
    const Mark mk[4] = {{0, -1, 0.0f}, {1, -1, 0.025f}, {2, 0, float(lap / 3)}, {2, 0, float(2 * lap / 3)}};
    for (const Mark& m : mk) push(marks, m.a), push(marks, m.b), push(marks, m.v);
    size_t mark_at = place(marks);
    // the start grid: 8 places facing along the lap
    Bytes grid;
    std::vector<std::array<float, 4>> slots;
    for (size_t i = 0; i < in0.grid.size() && i < 8; ++i) {
        const V3& p = in0.grid[i];
        size_t k = 0;
        double best = 1e300;
        for (size_t j = 0; j < main.pos.size(); ++j) {
            double dx = main.pos[j].x - p.x, dy = main.pos[j].y - p.y, dz = main.pos[j].z - p.z, d = dx * dx + dy * dy + dz * dz;
            if (d < best) best = d, k = j;
        }
        size_t n = main.pos.size();
        const V3 &a = main.pos[(k + n - 1) % n], &b = main.pos[(k + 1) % n];
        slots.push_back({float(p.x), float(p.y), float(p.z), float(std::atan2(b.x - a.x, b.z - a.z))});
    }
    if (slots.empty()) throw FormatError("GT4 course: no start grid");
    // GT4's grids have 6 places, GT3's table 8: the rest carry on the grid's two lanes, each a row behind the place two
    // ahead of it, as far from the main line. (Copies of the last one put three cars on one place, and the game's places
    // past the table, made from the last two, then fell into one file.)
    {
        const size_t n = main.pos.size();
        auto at = [&](double sd, V3& c, double& tx, double& tz) { // the line's point at lap distance sd, and its direction
            sd = pmod(sd, main.lap);
            size_t k = size_t(std::upper_bound(main.dist.begin(), main.dist.end(), sd) - main.dist.begin());
            k = k == 0 ? 0 : k - 1;
            const V3 &a = main.pos[k], &b = main.pos[(k + 1) % n];
            const double db = (k + 1 < n ? main.dist[k + 1] : main.lap) - main.dist[k], u = db > 1e-9 ? (sd - main.dist[k]) / db : 0;
            c = {a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z + (b.z - a.z) * u};
            const double l = std::max(1e-9, std::hypot(b.x - a.x, b.z - a.z));
            tx = (b.x - a.x) / l, tz = (b.z - a.z) / l;
        };
        struct Place {
            double s, lat, dy;
        };
        std::vector<Place> pl;
        for (const auto& g : slots) {
            const V3 p{g[0], g[1], g[2]};
            const double sd = main.lap_s(p);
            V3 c;
            double tx, tz;
            at(sd, c, tx, tz);
            pl.push_back({sd, (p.x - c.x) * tz - (p.z - c.z) * tx, p.y - c.y});
        }
        // 2.5 m clear of the walls (a car's half width and a little): moved in towards the line where the road
        // narrows (Hong Kong's grid ends at a bend).
        auto wall_gap = [&](double x, double z) {
            double best = 1e300;
            for (size_t w = 0; w < W.size();) {
                const size_t m = std::min(std::max<size_t>(1, W[w].tag & 0xFFFF), W.size() - w);
                for (size_t j = 0; j < m; ++j) {
                    const V3 &a = W[w + j].p, &b = W[w + (j + 1) % m].p;
                    const double ex = b.x - a.x, ez = b.z - a.z, L2 = ex * ex + ez * ez;
                    const double u = L2 > 1e-9 ? std::clamp(((x - a.x) * ex + (z - a.z) * ez) / L2, 0.0, 1.0) : 0.0;
                    best = std::min(best, std::hypot(a.x + ex * u - x, a.z + ez * u - z));
                }
                w += m;
            }
            return best;
        };
        auto put = [&](Place q) {
            V3 c;
            double tx, tz;
            at(q.s, c, tx, tz);
            for (int k = 0; k < 20 && std::fabs(q.lat) > 0.3 && wall_gap(c.x + q.lat * tz, c.z - q.lat * tx) < 2.5; ++k)
                q.lat *= 0.85;
            slots.push_back({float(c.x + q.lat * tz), float(c.y + q.dy), float(c.z - q.lat * tx), float(std::atan2(tx, tz))});
            pl.push_back(q);
        };
        if (in0.grid_rows > 0 && !pl.empty()) {
            // How far the walls are from the line's point at c, along (dx, dz).
            auto reach = [&](const V3& c, double dx, double dz) {
                double best = 1e300;
                for (size_t w = 0; w < W.size();) {
                    const size_t m = std::min(std::max<size_t>(1, W[w].tag & 0xFFFF), W.size() - w);
                    for (size_t j = 0; m > 1 && j < m; ++j) {
                        const V3 &a = W[w + j].p, &b = W[w + (j + 1) % m].p;
                        const double ex = b.x - a.x, ez = b.z - a.z, den = dx * ez - dz * ex;
                        if (std::fabs(den) < 1e-9) continue;
                        const double t = ((a.x - c.x) * ez - (a.z - c.z) * ex) / den, u = ((a.x - c.x) * dz - (a.z - c.z) * dx) / den;
                        if (t > 0 && u >= 0 && u <= 1) best = std::min(best, t);
                    }
                    w += m;
                }
                return best;
            };
            const Place first = pl[0];
            slots.clear(), pl.clear();
            double side = 0; // the pole's side of the road's middle (+1: the line's +lat side)
            const int wide = std::clamp(in0.grid_wide, 2, 3);
            for (int k = 0; k < std::clamp(in0.grid_cars, 8, 32); ++k) {
                const int row = k / wide, lane = k % wide;
                const double sd = first.s - in0.grid_rows * row - in0.grid_rows / wide * lane;
                V3 c;
                double tx, tz;
                at(sd, c, tx, tz);
                const double plus = reach(c, tz, -tx), minus = reach(c, -tz, tx);
                const double middle = plus < 1e200 && minus < 1e200 ? (plus - minus) / 2 : 0.0;
                if (k == 0) side = first.lat >= middle ? 1 : -1;
                const double off3[3] = {5.0 * side, 0.0, -5.0 * side}, off2[2] = {3.5 * side, -3.5 * side};
                put({sd, middle + (wide == 3 ? off3[lane] : off2[lane]), first.dy});
            }
        }
        while (slots.size() < 8) {
            const size_t i = slots.size();
            if (i < 4) {
                slots.push_back(slots.back());
                pl.push_back(pl.back());
                continue;
            }
            const double row = pmod(pl[i - 4].s - pl[i - 2].s + main.lap / 2, main.lap) - main.lap / 2;
            put({pl[i - 2].s - (row > 1 ? row : 16.0), pl[i - 2].lat, pl[i - 2].dy});
        }
    }
    for (auto& s : slots)
        for (float f : s) push(grid, f);
    size_t grid_at = place(grid);
    place(Bytes(0x30, 0));
    size_t seg_at = place(Bytes(0x40 * nseg, 0), 64);
    for (size_t gi = 0; gi < nseg; ++gi) {
        const Seg& g = segs[gi];
        Bytes vb, tb, cb;
        for (u32 v : g.verts) {
            push<float>(vb, float(V[v].x)), push<float>(vb, float(V[v].y)), push<float>(vb, float(V[v].z));
            push<u16>(vb, 0xFFFF), push<u16>(vb, 0xFFFF);
        }
        size_t v_at = place(vb);
        for (size_t k = 0; k < g.tris.size(); ++k) {
            const auto& t = T[g.tris[k]];
            const u16 rec[8] = {g.local[k][0], g.local[k][1], g.local[k][2], 0, t.surface, 0, t.flags, 0};
            for (u16 x : rec) push(tb, x);
        }
        size_t t_at = place(tb);
        for (u16 id : seg_cps[gi]) push(cb, id);
        push<u16>(cb, 0);
        size_t c_at = place(cb);
        size_t r = seg_at + 0x40 * gi;
        put<u16>(out, r, u16(g.verts.size()));
        put<u16>(out, r + 2, u16(g.tris.size()));
        put<u32>(out, r + 4, u32(v_at));
        put<u32>(out, r + 8, u32(t_at));
        put<u32>(out, r + 0x10, u32(c_at));
        put<u16>(out, r + 0x14, u16(seg_cps[gi].size()));
        put<u16>(out, r + 0x16, u16(nb[gi].size()));
        for (size_t k = 0; k < nb[gi].size() && k < 20; ++k) put<u16>(out, r + 0x18 + 2 * k, nb[gi][k]);
    }
    Bytes wb, cpb;
    for (const auto& w : W) push<float>(wb, float(w.p.x)), push<float>(wb, float(w.p.y)), push<float>(wb, float(w.p.z)), push<u32>(wb, w.tag);
    size_t wall_at = place(wb);
    for (const Gate& g : R)
        for (double f : g) push<float>(cpb, float(f));
    size_t cp_at = place(cpb);
    size_t ga_at = out.size() + ((16 - out.size() % 16) % 16);
    place(lookup_grid(xs, zs, tri_cells, ga_at));
    size_t gb_at = out.size() + ((16 - out.size() % 16) % 16);
    place(lookup_grid(xs, zs, wall_cells, gb_at));
    size_t end_at = place(Bytes(16, 0));
    std::memcpy(out.data(), "GTRW", 4);
    put<u32>(out, 4, 0), put<u32>(out, 8, 0), put<u32>(out, 0x0C, u32(out.size() - 16));
    put<u32>(out, 0x10, 9), put<u32>(out, 0x14, course_id), put<float>(out, 0x18, float(lap)), put<float>(out, 0x1C, 0.025f);
    put<u16>(out, 0x20, 1), put<u16>(out, 0x22, 4), put<u32>(out, 0x24, u32(mark_at));
    put<u32>(out, 0x28, u32(slots.size())), put<u32>(out, 0x2C, u32(grid_at));
    put<u32>(out, 0x30, u32(nseg)), put<u32>(out, 0x34, u32(seg_at));
    put<u32>(out, 0x38, u32(W.size())), put<u32>(out, 0x3C, u32(wall_at));
    put<u32>(out, 0x40, u32(R.size())), put<u32>(out, 0x44, u32(cp_at));
    put<u32>(out, 0x48, u32(ga_at)), put<u32>(out, 0x4C, u32(gb_at));
    put<u32>(out, 0x50, 0), put<u32>(out, 0x54, u32(end_at));
    put<u32>(out, 0x58, 0), put<u32>(out, 0x5C, u32(end_at));
    while (out.size() % 64) out.push_back(0);
    LOG_INFO("GT4 import: road section %zu bytes, %zu segments, %zu walls, %zu checkpoints", out.size(), nseg, W.size(), R.size());

    // the drivers' lines: each point's segment, the road triangle under it nearest in height to the main line
    auto seg_of = [&](int line, double x, double z) -> int {
        if (line == 2) { // (the pit lane, in its underpass)
            double near_u = 4.0;
            int piece = -1;
            for (const auto& u : in0.underpass)
                if (const double d = std::hypot(u.p.x - x, u.p.z - z); d < near_u) near_u = d, piece = u.piece;
            if (piece >= 0) return int(ring) + piece;
        }
        double y = main.pos[main.nearest_xz(x, z)].y, best = 1e300, near = 25.0; // 5 m, squared
        int seg = -1, near_seg = -1;
        for (u32 t = 0; t < T.size(); ++t) {
            const V3 &a = V[T[t].a], &b = V[T[t].b], &c = V[T[t].c];
            auto cr = [&](const V3& p, const V3& q) { return (q.x - p.x) * (z - p.z) - (q.z - p.z) * (x - p.x); };
            double e0 = cr(a, b), e1 = cr(b, c), e2 = cr(c, a);
            if (!((e0 <= 0 && e1 <= 0 && e2 <= 0) || (e0 >= 0 && e1 >= 0 && e2 >= 0))) {
                // a point on an edge can fall outside both triangles by rounding: the nearest triangle within 5 m
                double dx = (a.x + b.x + c.x) / 3 - x, dz = (a.z + b.z + c.z) / 3 - z;
                if (dx * dx + dz * dz < near) near = dx * dx + dz * dz, near_seg = int(sid[t]);
                continue;
            }
            double d = std::fabs((a.y + b.y + c.y) / 3 - y);
            if (d < best) best = d, seg = int(sid[t]);
        }
        return seg >= 0 ? seg : near_seg;
    };
    std::vector<int> brake;
    for (const auto& p : L6) brake.push_back(p.brake);
    std::map<int, const std::vector<LinePoint>*> lines{{0, &right_line}, {1, &left_line}, {5, &L6}};
    if (in0.pit_lane.size() >= 2 && in0.stop_line.size() >= 4) lines[2] = &in0.pit_lane, lines[3] = &in0.stop_line;
    RoadOutput o;
    o.gtrw = std::move(out);
    o.ai = write_ai(lines, brake, seg_of, stamp.empty() ? now_stamp() : stamp, st);
    if (st) st->line_points = L6.size() + right_line.size() + left_line.size(), st->pit_points = lines.count(3) ? in0.stop_line.size() : 0;
    return o;
}

std::vector<std::pair<int, Bytes>> course_sections(ByteSpan d) {
    if (d.size() < kSlots * 4) throw FormatError("course file too short");
    std::vector<u32> offs(kSlots);
    std::memcpy(offs.data(), d.data(), kSlots * 4);
    std::vector<u32> starts;
    for (u32 o : offs)
        if (o) starts.push_back(o);
    std::sort(starts.begin(), starts.end());
    std::vector<std::pair<int, Bytes>> out;
    for (int s = 0; s < kSlots; ++s) {
        u32 o = offs[size_t(s)];
        if (!o || o > d.size()) continue;
        auto nx = std::upper_bound(starts.begin(), starts.end(), o);
        size_t end = nx == starts.end() ? d.size() : std::min<size_t>(*nx, d.size());
        out.push_back({s, Bytes(d.begin() + o, d.begin() + long(end))});
    }
    return out;
}

// Marks the model's primitives that lie on an earlier one's surface (scene::kCoplanarOverlay: drawn with a small depth
// bias), across its meshes in draw order: GT4 draws a road's markings and kerbs as models of their own on the road's
// surface, and the PS2's Z lets the later one win where a float depth buffer makes them flicker (Motegi's edges).
int mark_overlays(scene::Model& m) {
    scene::Mesh all;
    std::vector<std::pair<size_t, size_t>> where; // (mesh, primitive) of each of all's primitives
    for (size_t mi = 0; mi < m.meshes.size(); ++mi) {
        const scene::Mesh& mesh = m.meshes[mi];
        const u32 v0 = u32(all.vertices.size()), i0 = u32(all.indices.size());
        all.vertices.insert(all.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
        for (u32 i : mesh.indices) all.indices.push_back(i + v0);
        for (size_t pi = 0; pi < mesh.primitives.size(); ++pi) {
            scene::Primitive p = mesh.primitives[pi];
            p.first_index += i0;
            all.primitives.push_back(p);
            where.push_back({mi, pi});
        }
    }
    const int n = gtm1::mark_coplanar_overlays(all);
    for (size_t k = 0; k < where.size(); ++k)
        if (all.primitives[k].flags & scene::kCoplanarOverlay) m.meshes[where[k].first].primitives[where[k].second].flags |= scene::kCoplanarOverlay;
    return n;
}

// GT4's visibility lists (Vls0, the same layout as GT3's: formats/course/visibility.h) for the converted scenery, with
// `always` added to every node list. GT4 keeps a coarse copy of much of its ground (32-pixel grass and tarmac, rough
// edges) on the fine one's surface and lists it only for its far view points; drawn everywhere, it covered the fine
// ground in patches (Suzuka's straight, run-offs and 130R: tarmac where there was grass and sand). Empty when `src` is no
// Vls0 or does not read.
static Bytes vis_lists(ByteSpan src, const std::vector<u16>& always) {
    auto rd = [&](size_t o, size_t n) { return o <= src.size() && src.size() - o >= n; };
    if (!rd(0, 0x30) || std::memcmp(src.data(), "Vls0", 4) != 0) return {};
    u16 nx, nz;
    u32 cells_at;
    std::memcpy(&nx, src.data() + 0x10, 2), std::memcpy(&nz, src.data() + 0x12, 2), std::memcpy(&cells_at, src.data() + 0x14, 4);
    if (!nx || !nz || !rd(cells_at, size_t(nx) * nz * 4)) return {};
    auto u32_at = [&](size_t o) {
        u32 v;
        std::memcpy(&v, src.data() + o, 4);
        return v;
    };
    // the points (by their offset), the lists (by theirs), and each cell's points
    std::map<u32, size_t> point_of, list_of;
    std::vector<std::array<u32, 4>> points; // list index, x, y, z (bits)
    std::vector<std::vector<u16>> lists;
    std::vector<std::vector<u32>> cells(size_t(nx) * nz);
    for (size_t c = 0; c < cells.size(); ++c) {
        for (size_t q = u32_at(cells_at + 4 * c);; q += 4) {
            if (!rd(q, 4)) return {};
            const u32 po = u32_at(q);
            if (!po) break;
            if (!point_of.count(po)) {
                if (!rd(po, 16)) return {};
                const u32 lo = u32_at(po);
                if (!list_of.count(lo)) {
                    if (!rd(lo, 2)) return {};
                    u16 n;
                    std::memcpy(&n, src.data() + lo, 2);
                    if (!rd(lo + 2, size_t(n) * 2)) return {};
                    std::vector<u16> l(n);
                    std::memcpy(l.data(), src.data() + lo + 2, size_t(n) * 2);
                    for (u16 a : always)
                        if (std::find(l.begin(), l.end(), a) == l.end()) l.push_back(a);
                    list_of[lo] = lists.size();
                    lists.push_back(std::move(l));
                }
                point_of[po] = points.size();
                points.push_back({u32(list_of[lo]), u32_at(po + 4), u32_at(po + 8), u32_at(po + 12)});
            }
            cells[c].push_back(u32(point_of[po]));
        }
    }
    // written again: the header, the lists, the points, each cell's points, the cells' table
    Bytes out(src.begin(), src.begin() + 0x30);
    std::vector<u32> list_at, point_at, cell_at;
    for (const std::vector<u16>& l : lists) {
        list_at.push_back(u32(out.size()));
        push<u16>(out, u16(l.size()));
        for (u16 a : l) push<u16>(out, a);
    }
    while (out.size() % 16) out.push_back(0);
    for (const auto& p : points) {
        point_at.push_back(u32(out.size()));
        push<u32>(out, list_at[p[0]]), push<u32>(out, p[1]), push<u32>(out, p[2]), push<u32>(out, p[3]);
    }
    for (const std::vector<u32>& c : cells) {
        cell_at.push_back(u32(out.size()));
        for (u32 p : c) push<u32>(out, point_at[p]);
        push<u32>(out, 0);
    }
    put<u32>(out, 0x14, u32(out.size()));
    for (u32 o : cell_at) push<u32>(out, o);
    while (out.size() % 16) out.push_back(0);
    return out;
}

// --- The drivers' lines, and a line editor's changes ------------------------------------------------------------------

namespace {

// The piece from L[i] (its heading kept) bent to end on L[i + 1]: an arc of the radius that meets it (a straight when it
// lies on the heading); returns the heading it ends on.
double refit_piece(std::vector<LinePoint>& L, size_t i) {
    LinePoint& p = L[i];
    const LinePoint& q = L[(i + 1) % L.size()];
    const double cx = q.x - p.x, cy = q.y - p.y, c2 = cx * cx + cy * cy;
    const double nx = std::cos(p.h), ny = std::sin(p.h); // (the centre lies at p - n r; the travel direction (-ny, nx))
    const double cn = cx * nx + cy * ny;
    if (c2 < 1e-6) return p.h;
    if (std::fabs(cn) < 1e-3 * std::sqrt(c2)) { // on the heading
        p.kind = 0, p.r = 0;
        return p.h;
    }
    const double r = -c2 / (2 * cn);
    p.kind = 1, p.r = r;
    // n at the end: (C + n r) / r; the heading turns the way the radius's sign says (dh/ds = 1 / r)
    const double ex = (cx + nx * r) / r, ey = (cy + ny * r) / r;
    double d = std::atan2(nx * ey - ny * ex, nx * ex + ny * ey);
    if (r > 0 && d < 0) d += 2 * kPi;
    if (r < 0 && d > 0) d -= 2 * kPi;
    return p.h + d;
}

} // namespace

// A mod's lines may be traced as hundreds of points a few metres apart, some with the headings mirrored (GT4's own have
// about 70 pieces of up to 200 m, and GT3's drivers aim along and brake for those). Such lines are made into pieces
// again: headings from the points themselves, then the longest arcs that stay within `off` of every point between. The
// passing lines keep the main line's points when they match them one to one (write_ai reads them side by side).
void piece_dense_lines(CourseLines& cl, std::vector<LinePoint>* alone, double off, double longest) {
    const auto dense = [](const std::vector<LinePoint>& L) {
        if (L.size() < 200) return false;
        std::vector<double> gap;
        for (size_t i = 0; i + 1 < L.size(); ++i) gap.push_back(std::hypot(L[i + 1].x - L[i].x, L[i + 1].y - L[i].y));
        std::nth_element(gap.begin(), gap.begin() + long(gap.size() / 2), gap.end());
        return gap[gap.size() / 2] < 10.0;
    };
    const auto reduce = [&](const std::vector<std::vector<LinePoint>*>& lines) {
        const size_t n = lines[0]->size();
        for (std::vector<LinePoint>* L : lines) {
            std::vector<double> h(n);
            for (size_t i = 0; i < n; ++i) {
                const LinePoint &a = (*L)[(i + n - 1) % n], &b = (*L)[(i + 1) % n];
                h[i] = std::atan2(-(b.x - a.x), b.y - a.y);
            }
            for (size_t i = 0; i < n; ++i) (*L)[i].h = h[i];
        }
        // Whether one piece from i fits every line up to i + k; the piece's first point set to it.
        const auto fits = [&](size_t i, size_t k) {
            for (std::vector<LinePoint>* L : lines) {
                std::vector<LinePoint> two{(*L)[i], (*L)[(i + k) % n]};
                const double end = refit_piece(two, 0), len = std::hypot(two[1].x - two[0].x, two[1].y - two[0].y);
                if (len > longest || std::fabs(std::remainder(end - two[1].h, 2 * kPi)) > 0.02 + 1.0 / std::max(len, 10.0) * 0.2) return false;
                const LinePoint& p = two[0];
                const double cx = p.x - std::cos(p.h) * p.r, cy = p.y - std::sin(p.h) * p.r;
                for (size_t j = 1; j < k; ++j) {
                    const LinePoint& q = (*L)[(i + j) % n];
                    const double d = p.kind ? std::fabs(std::hypot(q.x - cx, q.y - cy) - std::fabs(p.r))
                                            : std::fabs((q.x - p.x) * std::cos(p.h) + (q.y - p.y) * std::sin(p.h));
                    if (d > off) return false;
                }
            }
            return true;
        };
        std::vector<size_t> keep;
        for (size_t i = 0; i < n;) {
            keep.push_back(i);
            size_t k = 1;
            while (i + k < n && fits(i, k + 1)) ++k;
            i += k;
        }
        for (std::vector<LinePoint>* L : lines) {
            std::vector<LinePoint> out;
            for (size_t m = 0; m < keep.size(); ++m) {
                LinePoint q = (*L)[keep[m]];
                const size_t end = m + 1 < keep.size() ? keep[m + 1] : n;
                for (size_t j = keep[m]; j < end; ++j) // (the piece's sharpest marks)
                    q.speed = std::min(q.speed, (*L)[j].speed), q.brake = std::max(q.brake, (*L)[j].brake);
                out.push_back(q);
            }
            for (size_t i = 0; i < out.size(); ++i) refit_piece(out, i);
            *L = std::move(out);
        }
    };
    if (alone) {
        if (dense(*alone)) reduce({alone});
        return;
    }
    if (!dense(cl.main)) return;
    std::vector<std::vector<LinePoint>*> side;
    for (std::vector<LinePoint>* P : {&cl.pass1, &cl.pass2})
        if (P->size() == cl.main.size()) side.push_back(P);
    std::vector<std::vector<LinePoint>*> all{&cl.main};
    all.insert(all.end(), side.begin(), side.end());
    const size_t was = cl.main.size();
    for (std::vector<LinePoint>* P : {&cl.pass1, &cl.pass2})
        if (P->size() != was && dense(*P)) reduce({P});
    reduce(all);
    LOG_INFO("GT4 import: main line of %zu points made into %zu pieces", was, cl.main.size());
}

// The pit road's points (three on the way in, a point a box, four on the way out) begin where a car leaves the racing line
// and end where it is back on it: GT3's drivers take the pit lane's line between the two only. A mod's may stop short at
// the boxes, and the cars let go there cut across to the racing line, over whatever lies between. The first and last are
// moved out along the pit lane's line to where it meets the main one (at most `far` metres).
void reach_pit_ends(const std::vector<LinePoint>& lane, const std::vector<LinePoint>& main, std::vector<LinePoint>& stops, double far) {
    const size_t n = lane.size();
    if (n < 200 || main.size() < 200 || stops.size() < 8) return; // (a finely traced lane only: GT4's own have the ends right)
    const auto off_main = [&](const LinePoint& p) {
        double best = 1e300;
        for (const LinePoint& q : main) best = std::min(best, std::hypot(p.x - q.x, p.y - q.y));
        return best;
    };
    const auto move = [&](LinePoint& end, size_t step) {
        size_t at = 0;
        double best = 1e300;
        for (size_t k = 0; k < n; ++k)
            if (const double d = std::hypot(lane[k].x - end.x, lane[k].y - end.y); d < best) best = d, at = k;
        double gone = 0;
        for (size_t k = at; gone < far; k = (k + step) % n) {
            if (off_main(lane[k]) < 2.5) { // (points of two lines some 5 m apart along: beside each other)
                end.x = lane[k].x, end.y = lane[k].y, end.h = lane[k].h;
                return;
            }
            const LinePoint& q = lane[(k + step) % n];
            gone += std::hypot(q.x - lane[k].x, q.y - lane[k].y);
        }
    };
    move(stops.front(), n - 1);
    move(stops.back(), 1);
}

namespace {

// `h` on the same turn as `near` (headings a whole turn apart are one).
double same_turn(double h, double near) { return near + std::remainder(h - near, 2 * kPi); }

// Moves L[j] to (x, y) and bends the pieces either side to it.
void move_point(std::vector<LinePoint>& L, size_t j, double x, double y) {
    const size_t n = L.size();
    if (std::hypot(L[j].x - x, L[j].y - y) < 0.01) return; // (not moved: GT4's pieces kept as they are)
    L[j].x = x, L[j].y = y;
    L[j].h = same_turn(refit_piece(L, (j + n - 1) % n), L[j].h);
    refit_piece(L, j);
}

size_t nearest_point(const std::vector<LinePoint>& L, double x, double y, double within) {
    size_t best = L.size();
    double bd = within;
    for (size_t i = 0; i < L.size(); ++i)
        if (const double d = std::hypot(L[i].x - x, L[i].y - y); d < bd) bd = d, best = i;
    return best;
}

} // namespace

// Our own line edits, by course, in a line editor's file's form (points by index in GT4's main line, GT4's frame).
// - Grand Canyon: the 10 m hairpin about 3 km in has a rock's corner 2.6 m inside its apex. The cars' noses caught it, and
//   GT3's drivers, who back up only after a spin or a side or rear hit, pushed against it for minutes (2 cars, 3 laps:
//   350 s stuck). Its apex 4 m out and 15 km/h slower, the points either side 1.5 and 2 m out: none caught, laps 163-165 s.
//   (A table fix moving the points without refitting the pieces still caught it; its reverse takes the hairpin cleanly.)
// - Driving Park Motorland: the pit lane leaves round the last hairpin's outside behind a thin wall, one of the loops GT3's
//   collision cannot use (drop_islands). The cars ran wide across it, hit the outer wall on the pit surface, and GT3's
//   rule took them into the pits (tick_pit.cpp: hit on the pit surface), nearly every car every lap. The hairpin 15 and
//   10 km/h slower: 8 cars, 6 laps, 7 box stops to 1, 198 s spent under 15 km/h to 112. Its reverse: the pit lane's
//   entry starts at a wall's nose beside the line out of the last bend; a car hit on it turned round into the pit
//   lane and wandered the run-off. The line there 2 m off the nose: 109 s under 15 km/h to 65, none wandering.
// - Le Mans: the Ford chicanes before the line. With the 40 m look-ahead the cars cut both corners' insides onto the grass
//   and sand, the most times off of the lap. Their apexes 2.5 and 3.5 m out (the second's arc now 13.5 m, so it is taken
//   slower): 16 cars, 3 laps, road cars 175 times off to 106, GT500 cars 241 to 145, none at the chicanes; 12 cars, 4
//   laps 159 to 109 and 199 to 127; laps 1.1-1.3 % slower. The neighbouring points moved with them kept the arcs and
//   the cuts (133-220 times off); the corners only slower, 183 and 220.
const std::pair<const char*, const char*> kLineEdits[] = {
    {"grandcanyon", R"({"points": {"84": {"x": -228.8, "y": -140.8}, "85": {"x": -235.3, "y": -124.6, "speed": -15},
                       "86": {"x": -225.3, "y": -115.5}}})"},
    {"kashiwa", R"({"points": {"22": {"x": 167.4, "y": 81.5, "speed": -15}, "23": {"x": 195.7, "y": 34.3, "speed": -10}}})"},
    {"r_kashiwa", R"({"points": {"25": {"x": -56.97, "y": -49.22}}})"},
    {"sarthe", R"({"points": {"91": {"x": 1265.5, "y": -919.31}, "95": {"x": 1333.42, "y": -1046.7}}})"},
};

void apply_line_edits(const std::string& json_text, CourseLines& cl) {
    if (json_text.empty()) return;
    const json::Value doc = json::Value::parse(json_text);
    std::vector<LinePoint>& L = cl.main;
    for (const auto& [key, e] : doc["points"].members()) {
        const int i = std::atoi(key.c_str());
        if (i < 0 || size_t(i) >= L.size()) continue;
        const double ox = L[size_t(i)].x, oy = L[size_t(i)].y;
        std::vector<std::pair<std::vector<LinePoint>*, size_t>> pass;
        for (std::vector<LinePoint>* P : {&cl.pass1, &cl.pass2})
            if (const size_t k = nearest_point(*P, ox, oy, 6.0); k < P->size()) pass.push_back({P, k});
        if (e.has("x") && e.has("y")) {
            const double x = e["x"].number(ox), y = e["y"].number(oy);
            move_point(L, size_t(i), x, y);
            for (auto& [P, k] : pass) move_point(*P, k, (*P)[k].x + x - ox, (*P)[k].y + y - oy);
        }
        if (e.has("speed")) {
            const int s = std::clamp(e["speed"].integer(), -127, 127);
            L[size_t(i)].speed = s;
            for (auto& [P, k] : pass) (*P)[k].speed = s;
        }
        if (e.has("brake")) L[size_t(i)].brake = std::clamp(e["brake"].integer(), -128, 127);
    }
    // "pass1" / "pass2": the passing lines' own points, by index in that line, moved after the main line's (which carry
    // each passing line's nearest point along), so a passing line can be laid beside an edited main line.
    // A passing line's "follow": {"from": i, "offsets": [o_i, ..., o_last, o_0]}: from its point nearest the main line's
    // point i to the lap's end it becomes the main line's points i.. (and its point 0 the main line's point 0), each moved
    // o metres to the left of travel (right: negative), with the main line's speed and brake adjustments, the pieces
    // refitted on the main line's headings. A passing line with fewer points through an edited corner than the main line can then run beside it.
    for (const auto& [name, P] : {std::pair<const char*, std::vector<LinePoint>*>{"pass1", &cl.pass1}, {"pass2", &cl.pass2}}) {
        if (!doc.has(name) || !doc[name].has("follow")) continue;
        const json::Value& f = doc[name]["follow"];
        const int from = f["from"].integer();
        const auto& offs = f["offsets"].items();
        const size_t n = L.size();
        if (from < 1 || size_t(from) >= n || offs.size() != n - size_t(from) + 1) continue;
        const size_t a = nearest_point(*P, L[size_t(from)].x, L[size_t(from)].y, 10.0);
        if (a == 0 || a >= P->size()) continue;
        P->resize(a);
        auto place = [&](size_t i, double o) { // main point i moved o to the left of travel ((-cos h, -sin h))
            LinePoint p = L[i];
            p.x -= std::cos(p.h) * o, p.y -= std::sin(p.h) * o;
            return p;
        };
        for (size_t i = size_t(from); i < n; ++i) P->push_back(place(i, offs[i - size_t(from)].number(0)));
        (*P)[0] = place(0, offs.back().number(0));
        // each piece refitted from its point on the main line's heading there to the next point (chaining the headings
        // instead bent every piece towards the next offset and made S-bends where the offset changes)
        for (size_t j = a - 1; j < P->size(); ++j) refit_piece(*P, j);
        refit_piece(*P, 0);
    }
    for (const auto& [name, P] : {std::pair<const char*, std::vector<LinePoint>*>{"pass1", &cl.pass1}, {"pass2", &cl.pass2}}) {
        if (!doc.has(name) || !doc[name].has("points")) continue;
        for (const auto& [key, e] : doc[name]["points"].members()) {
            const int i = std::atoi(key.c_str());
            if (i < 0 || size_t(i) >= P->size()) continue;
            const LinePoint& p = (*P)[size_t(i)];
            if (e.has("x") && e.has("y")) move_point(*P, size_t(i), e["x"].number(p.x), e["y"].number(p.y));
            if (e.has("speed")) (*P)[size_t(i)].speed = std::clamp(e["speed"].integer(), -127, 127);
            if (e.has("brake")) (*P)[size_t(i)].brake = std::clamp(e["brake"].integer(), -128, 127);
        }
    }
}

static CourseLines lines_of(const gt4r::course::AiData& ai, const std::string& name, const std::string& line_edits) {
    namespace gc = gt4r::course;
    auto line = [&](int n) {
        std::vector<LinePoint> L;
        for (const gc::AiLinePoint& p : ai.lines[size_t(n)])
            // (A speed adjustment of -128 marks a point GT4's drivers pass over when they plan their speed: no
            // adjustment here. Copied as it is, it read as 128 km/h slower: the cars crawled at 20 km/h into the
            // corner, at Fuji, Motegi, Suzuka and Hong Kong.)
            L.push_back({p.kind, p.x, p.y, p.radius, p.heading, s8(p.speed_adjust == -128 ? 0 : p.speed_adjust), p.brake_adjust});
        return L;
    };
    CourseLines cl{line(6), line(1), line(2)};
    if (cl.main.size() < 3) throw FormatError("GT4 course " + name + ": no main driving line");
    piece_dense_lines(cl);
    fit_lines_to_gt3(name, cl.main);
    if (cl.pass1.empty()) cl.pass1 = cl.main;
    else fit_lines_to_gt3(name, cl.pass1);
    if (cl.pass2.empty()) cl.pass2 = cl.main;
    else fit_lines_to_gt3(name, cl.pass2);
    for (const auto& [course, edits] : kLineEdits)
        if (name == course) apply_line_edits(edits, cl);
    apply_line_edits(line_edits, cl);
    return cl;
}

CourseLines course_lines(Volume& vol, const std::string& name, const std::string& line_edits) {
    const Volume::Entry* ad = vol.find("crs/" + name + ".ad");
    if (!ad) throw FormatError("GT4 disc: no course crs/" + name);
    return lines_of(gt4r::course::AiData::parse(vol.read(*ad)), name, line_edits);
}

// --- The whole course ----------------------------------------------------------------------------------------------

Bytes import_course(Volume& vol, const std::string& name, ByteSpan donor, const ImportOptions& opt, ImportStats* st) {
    const Volume::Entry* crs = vol.find("crs/" + name);
    const Volume::Entry* ad = vol.find("crs/" + name + ".ad");
    if (!crs || !ad) throw FormatError("GT4 disc: no course crs/" + name);
    return import_course_files(vol.read(*crs), vol.read(*ad), name, donor, opt, st);
}

CourseFiles build_recipe(const IniDocument& ini, const std::function<std::optional<CourseFiles>(const std::string&)>& read, bool* missing_base) {
    namespace gc = gt4r::course;
    // GT4 Revisited's parts of a course and the sections of each.
    static const std::vector<std::pair<std::string, std::vector<int>>> kParts = {
        {"scenery", {1, 2, 3, 4, 7, 8, 29, 37, 43}},
        {"reflection_scenery", {5, 6}},
        {"road_reflection", {9, 10, 13, 14, 50}},
        {"after_cars", {17, 18, 19, 20}},
        {"sky", {21, 23, 24}},
        {"backdrop", {22}},
        {"smoke", {26, 42}},
        {"road", {27, 33, 44, 45, 46, 47, 48, 49, 51, 52, 53, 55}},
        {"billboards", {30}},
        {"environment", {32}},
        {"ambience", {35}},
        {"effects", {38, 39, 40}},
    };
    if (missing_base) *missing_base = false;
    std::map<std::string, CourseFiles> sources; // (one file often gives most of the parts)
    const auto source = [&](const std::string& value) -> const CourseFiles* {
        auto it = sources.find(value);
        if (it == sources.end()) {
            std::optional<CourseFiles> f = read(value);
            if (!f) return nullptr;
            if (!gc::CourseFile::looks_like_course(f->crs) || rd32(f->crs, 4) != gc::kSlotCount * 4)
                throw FormatError(value + " is not a Gran Turismo 4 course file");
            it = sources.emplace(value, std::move(*f)).first;
        }
        return &it->second;
    };
    const auto missing = [](const std::string& value) {
        return FormatError(recipe_value_is_file(value) ? "the mod has no file " + value : "it needs the course '" + value + "' of the Gran Turismo 4 disc");
    };
    std::map<int, ByteSpan> secs; // (into `sources`, whose map keeps its entries where they are)
    const auto put = [&](int slot, const CourseFiles& from) {
        const ByteSpan b = gc::CourseFile::parse(from.crs).section(from.crs, slot);
        if (b.empty()) secs.erase(slot);
        else secs[slot] = b;
    };
    const IniDocument::Section* parts = ini.find("parts");
    const std::string base = ini.get("course", "base").value_or("");
    if (base.empty()) throw FormatError("no base course");
    const auto own = [&](const char* part) { const auto v = ini.get("parts", part); return v && recipe_value_is_file(*v); };
    const CourseFiles* drivers = source(base);
    if (drivers) {
        for (int i = 1; i < gc::kSlotCount; ++i) put(i, *drivers);
    } else if (own("road") && own("scenery")) {
        if (missing_base) *missing_base = true;
    } else {
        throw missing(base);
    }
    if (parts)
        for (const auto& [key, value] : parts->entries) {
            const auto role = std::find_if(kParts.begin(), kParts.end(), [&k = key](const auto& r) { return r.first == k; });
            if (role == kParts.end()) throw FormatError("[parts] has no part '" + key + "'");
            const CourseFiles* from = source(value);
            if (!from) {
                if (!recipe_value_is_file(value) && key != "road" && key != "scenery" && !drivers) continue; // (no disc: without it)
                throw missing(value);
            }
            for (const int slot : role->second) put(slot, *from);
            if (key == "road") drivers = from;
        }
    if (!drivers || drivers->ad.empty()) throw FormatError("its road has no drivers' file");
    if (!secs.count(gc::kSlotWorld)) throw FormatError("it has no scenery");
    CourseFiles out;
    out.ad = drivers->ad;
    out.crs.assign(gc::kSlotCount * 4, 0);
    for (const auto& [slot, b] : secs) { // (slot 1, the lowest, straight after the table)
        out.crs.resize((out.crs.size() + 127) & ~size_t(127), 0);
        wr32(out.crs, size_t(slot) * 4, u32(out.crs.size()));
        out.crs.insert(out.crs.end(), b.begin(), b.end());
    }
    return out;
}

Bytes import_course_files(ByteSpan data, ByteSpan ab, const std::string& name, ByteSpan donor, const ImportOptions& opt, ImportStats* st) {
    namespace gc = gt4r::course;
    const gc::CourseFile file = gc::CourseFile::parse(data);
    const gc::Runway rw = gc::Runway::parse(file.section(data, gc::kSlotRunway));
    const gc::AiData ai = gc::AiData::parse(ab);

    RoadInput in;
    in.lap = rw.length;
    auto v3 = [](const gc::Vec3& p) { return V3{p.x, p.y, p.z}; };
    for (const auto& v : rw.vertices) in.V.push_back(v3(v.pos));
    for (const auto& t : rw.triangles) in.T.push_back({t.v[0], t.v[1], t.v[2], t.bits, t.kind});
    for (const auto& w : rw.wall_vertices) in.walls.push_back({v3(w.pos), w.tag});
    for (const auto& c : rw.checkpoints) in.gates.push_back({v3(c.left), v3(c.right), c.v});
    std::stable_sort(in.gates.begin(), in.gates.end(), [](auto& a, auto& b) { return a.v < b.v; });
    for (const auto& g : rw.grid) in.grid.push_back(v3(g.pos));

    auto line = [&](int n) {
        std::vector<LinePoint> L;
        for (const gc::AiLinePoint& p : ai.lines[size_t(n)])
            // (A speed adjustment of -128 marks a point GT4's drivers pass over when they plan their speed: no
            // adjustment here. Copied as it is, it read as 128 km/h slower: the cars crawled at 20 km/h into the
            // corner, at Fuji, Motegi, Suzuka and Hong Kong.)
            L.push_back({p.kind, p.x, p.y, p.radius, p.heading, s8(p.speed_adjust == -128 ? 0 : p.speed_adjust), p.brake_adjust});
        return L;
    };
    in.pit_lane = line(3), in.stop_line = line(4);
    if (name.empty()) {
        reach_pit_ends(in.pit_lane, line(6), in.stop_line);
        CourseLines none;
        piece_dense_lines(none, &in.pit_lane);
    }
    CourseLines cl = lines_of(ai, name, opt.line_edits);
    std::vector<LinePoint> L6 = std::move(cl.main), L1 = std::move(cl.pass1), L2 = std::move(cl.pass2);
    // GT3's file line 0 passes on the right, 1 on the left: which of GT4's is which, by the side most of their points lie
    // on (a mean let a few far points decide: Fuji 2005's line 2, left at 46 of its points, read as right; the two
    // cars side by side each steered for the other's side and crossed into each other)
    auto side = [&](const std::vector<LinePoint>& L) {
        double sum = 0;
        for (const auto& p : L) {
            double px = -p.x, pz = p.y;
            size_t k = 0;
            double best = 1e300;
            for (size_t i = 0; i < L6.size(); ++i) {
                double dx = -L6[i].x - px, dz = L6[i].y - pz, d = dx * dx + dz * dz;
                if (d < best) best = d, k = i;
            }
            size_t n = L6.size();
            double fx = -L6[(k + 1) % n].x + L6[(k + n - 1) % n].x, fz = L6[(k + 1) % n].y - L6[(k + n - 1) % n].y;
            double f = std::max(1e-9, std::hypot(fx, fz));
            const double off = (px + L6[k].x) * (-fz / f) + (pz - L6[k].y) * (fx / f);
            sum += off > 0.5 ? 1 : off < -0.5 ? -1 : 0;
        }
        return sum;
    };
    const bool one_right = side(L1) > side(L2);
    if (name.empty()) { // a mod's course (the disc's own are left as they are)
        std::vector<std::pair<double, double>> road = trace(L6, 2.0);
        if (in.pit_lane.size() >= 2) {
            const auto pit = trace(in.pit_lane, 2.0);
            road.insert(road.end(), pit.begin(), pit.end());
        }
        if (const size_t t = trim_gates(in.gates, trace(L6, 2.0))) LOG_INFO("GT4 import: %zu checkpoints trimmed where they crossed", t);
        // Whether a world (x, z) lies on tarmac: its triangles by 8 m cells.
        const auto cell = [](double v) { return int(std::floor(v / 8)); };
        std::map<std::pair<int, int>, std::vector<size_t>> cells;
        for (size_t t = 0; t < in.T.size(); ++t) {
            if (in.T[t].surface & 31) continue;
            const V3 &a = in.V[in.T[t].a], &b = in.V[in.T[t].b], &c = in.V[in.T[t].c];
            for (int x = cell(std::min({a.x, b.x, c.x})); x <= cell(std::max({a.x, b.x, c.x})); ++x)
                for (int z = cell(std::min({a.z, b.z, c.z})); z <= cell(std::max({a.z, b.z, c.z})); ++z) cells[{x, z}].push_back(t);
        }
        const auto tarmac = [&](double x, double z) {
            const auto it = cells.find({cell(x), cell(z)});
            if (it == cells.end()) return false;
            for (const size_t t : it->second) {
                const V3 &a = in.V[in.T[t].a], &b = in.V[in.T[t].b], &c = in.V[in.T[t].c];
                const double d1 = (b.x - a.x) * (z - a.z) - (b.z - a.z) * (x - a.x), d2 = (c.x - b.x) * (z - b.z) - (c.z - b.z) * (x - b.x),
                             d3 = (a.x - c.x) * (z - c.z) - (a.z - c.z) * (x - c.x);
                if ((d1 >= 0 && d2 >= 0 && d3 >= 0) || (d1 <= 0 && d2 <= 0 && d3 <= 0)) return true;
            }
            return false;
        };
        if (in.pit_lane.size() >= 2) {
            in.underpass = find_underpass(in, trace(in.pit_lane, 2.0));
            if (!in.underpass.empty()) LOG_INFO("GT4 import: the pit lane crosses the track on another level, %d pieces of road of its own", in.underpass.back().piece + 1);
        }
        if (ease_pit_exit(in.pit_lane, in.stop_line)) LOG_INFO("GT4 import: the pit speed ends before a tight bend of the pit exit");
        size_t made = 0;
        std::vector<RoadInput::Wall> W = solid_walls(in.walls, road, tarmac, &made);
        if (!in.underpass.empty()) {
            // The underpass's own walls, by its own level: the track above is neither road nor tarmac to them.
            const auto level = [&](double x, double z, double reach) -> const V3* {
                const V3* at = nullptr;
                for (const auto& u : in.underpass)
                    if (const double d = std::hypot(u.p.x - x, u.p.z - z); d < reach) reach = d, at = &u.p;
                return at;
            };
            std::vector<std::pair<double, double>> lane;
            for (const auto& u : in.underpass) lane.push_back({u.p.x, u.p.z});
            const auto paved = [&](double x, double z) { return level(x, z, 2.4) != nullptr; }; // (its surface goes on behind the walls)
            size_t thin = 0;
            const std::vector<RoadInput::Wall> lines = thin_walls_to_lines(W, [&](const V3& p) { const V3* at = level(p.x, p.z, 15); return at && std::fabs(at->y - p.y) < 1.0; });
            // (what drop_islands leaves out goes here, before the made ones, which are narrow too)
            std::vector<RoadInput::Wall> thin_ones, others;
            for (size_t i = 0; i < lines.size();) {
                const size_t n = std::min(std::max<size_t>(1, lines[i].tag & 0xFFFF), lines.size() - i);
                bool line = n >= 2 && n % 2 == 0;
                for (size_t k = 1; line && k < n / 2; ++k) line = std::hypot(lines[i + k].p.x - lines[i + n - k].p.x, lines[i + k].p.z - lines[i + n - k].p.z) < 0.01;
                std::vector<RoadInput::Wall>& to = line ? thin_ones : others;
                to.insert(to.end(), lines.begin() + long(i), lines.begin() + long(i + n));
                i += n;
            }
            W = made ? others : drop_islands(others, st);
            const std::vector<RoadInput::Wall> solid = solid_walls(thin_ones, lane, paved, &thin, 2.0);
            W.insert(W.end(), solid.begin(), solid.end());
            for (size_t i = 0; i < W.size();) {
                const size_t n = std::min(std::max<size_t>(1, W[i].tag & 0xFFFF), W.size() - i);
                bool own = true;
                for (size_t k = 0; k < n && own; ++k) {
                    const V3* at = level(W[i + k].p.x, W[i + k].p.z, 15);
                    own = at && std::fabs(at->y - W[i + k].p.y) < 1.0;
                }
                for (size_t k = 0; k < n; ++k) W[i + k].under = own;
                i += n;
            }
            LOG_INFO("GT4 import: %zu walls of the pit lane's underpass made solid", thin);
            made += thin;
        }
        if (made) {
            LOG_INFO("GT4 import: %zu walls made solid from single lines", made);
            in.walls = std::move(W), in.walls_solid = true;
        }
    }
    if (name == "hongkong" || name == "r_hongkong") in.grid_rows = 9, in.grid_cars = 24, in.grid_wide = 2; // (RoadInput::grid_rows)
    RoadOutput road = build_road(in, L6, one_right ? L1 : L2, one_right ? L2 : L1, opt.course_id, opt.stamp, st);

    // The scenery, each part in the slot GT3 draws it from: the race view's (and what is drawn after the cars) in
    // slot 1, the backdrop in 22, the sky in 21, the cars' reflection picture's scenery and sky in 5 and 23, the
    // mirror's sky in 24. Each a .glb of one layer (a course's glTF slot loads its "scenery" layer).
    std::map<int, Bytes> models;
    u32 world_models = 0; // slot 1's node count
    std::vector<u16> after_nodes;
    {
        const ByteSpan w = file.section(data, gc::kSlotWorld);
        if (w.size() >= 0x18 && std::memcmp(w.data(), "MDLS", 4) == 0) {
            u16 n;
            std::memcpy(&n, w.data() + 0x16, 2); // (the model set's header: mdls::read_header)
            world_models = n;
        }
    }
    if (opt.scenery) {
        struct Part {
            int slot;
            void (*set)(gc::ModelOptions&);
        };
        static const Part parts[] = {
            {1, [](gc::ModelOptions& o) { o.world = o.after = o.sheen = true; }},
            {22, [](gc::ModelOptions& o) { o.far = true; }},
            {21, [](gc::ModelOptions& o) { o.sky = true; }},
            {5, [](gc::ModelOptions& o) { o.environment = true; }},
            {23, [](gc::ModelOptions& o) { o.env_sky = true; }},
            {24, [](gc::ModelOptions& o) { o.mirror_sky = true; }},
        };
        for (const Part& p : parts) {
            gc::ModelOptions o;
            o.world = o.after = o.far = o.sky = false;
            p.set(o);
            std::vector<gtm1::ClutSet> cluts; // its color animations: flashing lights, signs, the start lights
            // The race view's animated models (flags, banners, turning signs, people): played here, kept as moving parts
            // in a layer of their own, "animated", whose model holds their pictures (course_model.h).
            gtm1::MovingParts animated;
            scene::Model holder;
            holder.name = "animated";
            if (p.slot == 1) o.animated = &animated, o.animated_textures = &holder.textures;
            scene::Model m = gc::build_course_model(data, o, "scenery", &cluts);
            if (p.slot == 1) {
                // What is drawn after the cars (GT4's slot 17, with lists of its own) numbered past the race view's nodes,
                // and listed for every view point below: GT4's lists for slot 1 name slot 1's nodes only.
                for (scene::Mesh& mesh : m.meshes)
                    if (mesh.name.rfind("after/", 0) == 0 && 0 <= mesh.node) {
                        mesh.node += int(world_models);
                        if (std::find(after_nodes.begin(), after_nodes.end(), u16(mesh.node)) == after_nodes.end())
                            after_nodes.push_back(u16(mesh.node));
                    }
            }
            if (p.slot == 1) LOG_INFO("GT4 course %s: %d primitives drawn over others' surfaces", name.c_str(), mark_overlays(m));
            if (m.meshes.empty() && p.slot != 1) continue;
            GlbExportOptions eo;
            eo.passes = true;
            GlbLayer layer{&m, "scenery"};
            if (!cluts.empty()) layer.clut_sets = &cluts;
            if (st) st->color_sets += cluts.size();
            std::vector<GlbLayer> layers{layer};
            if (!animated.empty()) {
                GlbLayer a{&holder, "animated"};
                a.moving = &animated;
                layers.push_back(a);
                if (st) st->animated_models += animated.nodes.size();
            }
            models[p.slot] = export_glb_layers(layers, eo);
            if (st) st->scenery_meshes += m.meshes.size(), st->glb_bytes += models[p.slot].size();
        }
    }

    // The race view's lists (2), the mirror's (3), a two-player half's (4) and its mirror's (7): GT4's, in the same slots.
    if (opt.scenery && models.count(1))
        for (int s : {2, 3, 4, 7}) {
            Bytes v = vis_lists(file.section(data, s), after_nodes);
            if (!v.empty()) models[s] = std::move(v);
        }

    // the file: slot 1 straight after the table, then the others each on 64 bytes
    std::map<int, Bytes> donor_secs;
    for (auto& [s, b] : course_sections(donor)) donor_secs[s] = std::move(b);
    // The driver sets: the donor's, with GT4's own values where they mean what GT3's do (docs/formats/course.md
    // "Driver parameter sets"): bytes 0-8 (braking distance, corner speed, steering gain, the look-ahead). The donor's
    // shortest look-ahead (Trial Mountain: 18 m) is too long for tight hairpins. GT4's other bytes are not GT3's (its
    // stability and traction controls).
    for (int k = 0; k < gc::AiData::kClasses; ++k) {
        auto it = donor_secs.find(37 + k);
        if (it == donor_secs.end() || it->second.size() < 18 || !ai.sets[size_t(k)] || ai.sets[size_t(k)]->size() < 18) continue;
        for (size_t b : {0, 1, 2, 3, 4, 5, 6, 7, 8}) it->second[b] = (*ai.sets[size_t(k)])[b];
        // GT3's own steering gain, corner bonus and long look-ahead at speed (every GT3 course: gain 24, a 20 km/h
        // bonus, a 30-60 m look-ahead at full speed; GT4's: gain 20-40, none, 20-25 m). GT3's drivers take a corner's
        // speed from its arc and count on the bonus to get to the grip there, and with GT4's short look-ahead and
        // higher gain they weaved and spun at speed: 3-6 % slower a lap than on the same course's GT3 line, and
        // spins at Suzuka, Fuji 2005 and Infineon every lap. The bonus comes after 30 ticks in an arc (Trial
        // Mountain's), which kept Infineon's and Autumn Ring's cars off the kerbs; GT4's shortest look-ahead stays, for
        // the hairpins. Between walls a long look-ahead cuts the corners (Aria's cars hit the building in its S every
        // lap), as GT3's Cote d'Azur's 32 m says: the walled street courses look 25 m ahead at most (laps 1-4 % faster
        // there than at 40 m; at 25 m the circuits' cars spun at Suzuka, Fuji, Infineon and Motegi).
        // Hong Kong's wide streets 32 m (8 cars, 8 laps: the field's laps 1.2 s faster than at 25 m, its reverse's 1.9;
        // at 40 m about as fast, with more scrapes reversed). At 40 m the other streets' laps were 0.5-5 s slower and
        // Citta di Aria's cars crashed three times as long. Grand Canyon (forward) between its canyon walls 25 m too:
        // at 40 m its cars cut its 10 m hairpin from 20 m out, nose into the rock inside it (4 cars, 3 laps: 49 s
        // under 15 km/h, laps 162-166 s; at 25 m 9 s, 160 s). Its reverse and the other dirt and snow courses did worse
        // at 25 m (more spins and stops), so they keep 40.
        static const std::set<std::string> walled = {"hongkong", "montecarlo", "newyork", "seoul", "assisi"};
        Bytes& s = it->second;
        s[3] = 24, s[15] = 20, s[17] = 3;
        const std::string base = name.rfind("r_", 0) == 0 ? name.substr(2) : name; // (and reversed)
        s[8] = std::max<u8>(s[8], base == "hongkong" ? 32 : walled.count(base) ? 25 : 40);
        if (name == "grandcanyon") s[8] = 25; // (GT4's own is 30)
        // The open circuits' corners (and their reverses') at 90 % of GT4's corner speed, 90 at most. GT3's drivers
        // took GT4's corners too fast and ran wide onto the grass and sand at all of them (16 road cars, 3 laps: 4-13
        // times a car a lap at Infineon, Suzuka, Tsukuba, Motorland and Le Mans; GT500 cars 5-8 at Infineon, Suzuka
        // and Tsukuba). So, road cars: Suzuka 367 times off to 74, laps 166 s to 146; Le Mans 411 to 175, 302 s to
        // 287; Infineon 326 to 221, 117 s to 112; Suzuka East 206 to 90, 77 s to 61; Suzuka West 233 to 36; Grand
        // Valley East 147 to 77; the Fujis 43-156 to 9-112; the Nordschleife 968 to 781, 494 s to 484; GT500 cars:
        // Suzuka 160 to 67, Infineon 271 to 191, Tsukuba 210 to 190, laps 0.4-2 % slower. Without the corner bonus too
        // they were off half as often again but the GT500 cars 3-6 % slower; with half of it, as with all of it; at
        // 85 % the road cars slower as well; at Infineon's 93 (90 % of 103) off 263 times. Motorland's and Infineon's
        // NASCAR course's cars ran off as often at 90 %, Autumn Ring's GT500 cars too (and slower), High Speed Ring's
        // hardly at all (2 times in 32 car-laps): they, the streets, ovals, dirt and snow keep GT4's.
        static const std::set<std::string> circuits = {
            "20r60r", "fisco", "fisco_old", "new_fisco", "new_fisco_gt", "grandvalley_east", "infineon", "mini",
            "motegi", "motegi_east", "motegi_west", "nurburgring", "sarthe", "sarthe_old", "suzuka", "suzuka_east",
            "suzuka_west", "tsukuba", "tsukuba_wet"};
        if (circuits.count(base)) s[1] = u8(std::min(90, (s[1] * 9 + 5) / 10));
    }
    // The environment: GT4's own block over the donor's. Every field GT3 reads is at the same offset in GT4's (GT4
    // Revisited's docs/formats/course.md "Env0"); GT4's colours are kept at half strength for its picture's
    // multiply by +0x38, which the scenery's colours (gc::scenery_color_scale), its fog and its lights already
    // undo. The sun's disc is drawn at RGB x gain / 2 before that multiply in GT4, after it here: twice the gain.
    {
        auto it = donor_secs.find(32);
        const ByteSpan env = file.section(data, gc::kSlotEnv);
        if (it != donor_secs.end() && env.size() >= 0xF40 && std::memcmp(env.data(), "Env0", 4) == 0) {
            Bytes& e = it->second;
            const size_t n = std::min<size_t>(0xF40, e.size());
            std::memcpy(e.data() + 0x10, env.data() + 0x10, n - 0x10);
            // A mod's car lamp glows: halo and gain no more than the strongest of the disc's (Hong Kong's 0.5 and 0.05). GT4 Revisited's
            // converted courses carry 1.6 and 0.5, which fill the picture with white behind a car.
            if (name.empty() && e.size() >= 0xA0C)
                for (const auto& [at, most] : {std::pair<size_t, float>{0xA04, 0.5f}, {0xA08, 0.05f}}) {
                    float v;
                    std::memcpy(&v, e.data() + at, 4);
                    if (!(v <= most)) std::memcpy(e.data() + at, &most, 4);
                }
            if (e.size() >= 0x9DC) {
                float g;
                std::memcpy(&g, e.data() + 0x9D8, 4);
                g *= 2;
                std::memcpy(e.data() + 0x9D8, &g, 4);
            }
        }
    }
    Bytes f(kSlots * 4, 0);
    std::vector<u32> table(kSlots, 0);
    if (models.count(1)) {
        table[1] = u32(f.size());
        f.insert(f.end(), models[1].begin(), models[1].end());
    }
    std::set<int> slots(std::begin(kDonorSlots), std::end(kDonorSlots));
    slots.insert({28, 31});
    // A mod's course: the Pace AI drives its own racing line (race.cpp RaceCourse::load). Such files often have paved run-off
    // that reads as the track's tarmac, and a line of our own cut across it (Yas Marina: 22 m from the mod's).
    if (name.empty()) {
        static const std::string own = "GT3Rpace_line=given\n";
        models[int(gt3r::course::kSlotTuning)] = Bytes(own.begin(), own.end());
    }
    // The race display's course map: GT4's as it is (GT4 Revisited's docs/formats/race_display.md: GT3's layout and
    // world-to-map transform, with a table of the road's edges after it that GT3 does not read).
    Bytes course_map;
    {
        const ByteSpan m = file.section(data, gc::kSlotMiniMap);
        if (m.size() >= 0x30 && std::memcmp(m.data(), "GTCM", 4) == 0) {
            course_map.assign(m.begin(), m.end());
            slots.insert(33);
        }
    }
    for (const auto& [s, b] : models)
        if (s != 1) slots.insert(s);
    for (int s : slots) {
        const Bytes* b = s == 28 ? &road.gtrw : s == 31 ? &road.ai : s == 33 ? &course_map : nullptr;
        if (!b && s != 1 && models.count(s)) b = &models[s];
        if (!b) {
            auto it = donor_secs.find(s);
            if (it == donor_secs.end()) continue;
            b = &it->second;
        }
        while (f.size() % 64) f.push_back(0);
        table[size_t(s)] = u32(f.size());
        f.insert(f.end(), b->begin(), b->end());
    }
    while (f.size() % 64) f.push_back(0);
    std::memcpy(f.data(), table.data(), kSlots * 4);
    return f;
}

} // namespace gt3r::gt4
