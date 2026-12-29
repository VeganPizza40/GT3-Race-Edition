#include "formats/course/visibility.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <tuple>

namespace gt3r::course {

namespace {

float rdf(ByteSpan d, size_t o) {
    u32 v = rd32(d, o);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

} // namespace

Visibility Visibility::parse(ByteSpan d) {
    Visibility v;
    if (d.size() < 0x30 || std::memcmp(d.data(), "Vls0", 4) != 0) return v;
    try {
        u32 nx = rd16(d, 0x10), nz = rd16(d, 0x12), grid = rd32(d, 0x14);
        if (!nx || !nz) return v;
        v.nx_ = nx, v.nz_ = nz;
        v.x0_ = rdf(d, 0x18), v.z0_ = rdf(d, 0x1C), v.sx_ = rdf(d, 0x28), v.sz_ = rdf(d, 0x2C);
        std::map<u32, u32> point_at, list_at; // block offset -> index (points are shared by cells)
        v.cells_.resize(size_t(nx) * nz);
        for (size_t c = 0; c < v.cells_.size(); ++c) {
            u32 lp = rd32(d, grid + 4 * c);
            for (u32 k = 0;; ++k) {
                u32 r = rd32(d, lp + 4 * k);
                if (!r) break;
                auto [pit, new_point] = point_at.try_emplace(r, u32(v.points_.size()));
                if (new_point) {
                    Point p{rdf(d, r + 4), rdf(d, r + 8), rdf(d, r + 12), 0};
                    u32 lo = rd32(d, r);
                    auto [lit, new_list] = list_at.try_emplace(lo, u32(v.lists_.size()));
                    if (new_list) {
                        std::vector<u16> nodes(rd16(d, lo));
                        for (size_t i = 0; i < nodes.size(); ++i) nodes[i] = rd16(d, lo + 2 + 2 * i);
                        v.lists_.push_back(std::move(nodes));
                    }
                    p.list = lit->second;
                    v.points_.push_back(p);
                }
                v.cells_[c].push_back(pit->second);
            }
        }
    } catch (const FormatError&) {
        return Visibility{};
    }
    return v;
}

const std::vector<u16>* Visibility::visible(float x, float y, float z) const {
    if (cells_.empty()) return nullptr;
    // The cell under the camera; the float -> int conversion truncates, then clamps.
    int ix = int((x - x0_) * float(nx_) * sx_), iz = int((z - z0_) * float(nz_) * sz_);
    ix = std::clamp(ix, 0, int(nx_) - 1), iz = std::clamp(iz, 0, int(nz_) - 1);
    const std::vector<u32>& cell = cells_[size_t(iz) * nx_ + size_t(ix)];
    if (cell.empty()) return nullptr;
    // The nearest view point; a later point replaces the best only when strictly nearer.
    const Point* best = &points_[cell[0]];
    float best_d = 3.4028235e38f;
    for (u32 i : cell) {
        const Point& p = points_[i];
        float dx = p.x - x, dy = p.y - y, dz = p.z - z;
        float dd = dx * dx + dy * dy + dz * dz;
        if (dd < best_d) best_d = dd, best = &p;
    }
    return &lists_[best->list];
}

Visibility::Extended Visibility::look_further(const std::vector<Box>& boxes) {
    Extended out;
    if (points_.empty()) return out;
    constexpr size_t kNearest = 3;
    constexpr float kSameBox = 0.75f; // the boxes' common part of the two together
    size_t count = boxes.size();
    for (const auto& l : lists_)
        for (u16 n : l) count = std::max(count, size_t(n) + 1);
    std::vector<std::vector<bool>> in(lists_.size(), std::vector<bool>(count, false));
    std::vector<bool> listed(count, false);
    for (size_t l = 0; l < lists_.size(); ++l)
        for (u16 n : lists_[l]) in[l][n] = listed[n] = true;
    auto boxed = [&](size_t n) { return n < boxes.size() && boxes[n].valid(); };
    auto centre = [&](size_t n, int k) { return (boxes[n].lo[k] + boxes[n].hi[k]) * 0.5f; };
    // The nodes named where the camera is nearest to them; the others named are stand-ins.
    std::vector<u16> near_nodes, stand_ins;
    for (size_t n = 0; n < count; ++n) {
        if (!listed[n] || !boxed(n)) continue;
        std::array<std::pair<float, float>, kNearest> best; // distance to the box, then to its centre (squared)
        best.fill({3.4e38f, 3.4e38f});
        std::array<u32, kNearest> at{};
        for (const Point& p : points_) {
            const float q[3] = {p.x, p.y, p.z};
            std::pair<float, float> d{0, 0};
            for (int k : {0, 2}) {
                const float o = std::max({boxes[n].lo[k] - q[k], q[k] - boxes[n].hi[k], 0.0f}), c = q[k] - centre(n, k);
                d.first += o * o, d.second += c * c;
            }
            size_t i = kNearest;
            while (i > 0 && d < best[i - 1]) --i;
            if (i == kNearest) continue;
            for (size_t j = kNearest - 1; j > i; --j) best[j] = best[j - 1], at[j] = at[j - 1];
            best[i] = d, at[i] = p.list;
        }
        bool near = false;
        for (size_t i = 0; i < std::min(kNearest, points_.size()); ++i) near = near || in[at[i]][n];
        (near ? near_nodes : stand_ins).push_back(u16(n));
    }
    // A stand-in's own detailed node: the one whose box is its box, near enough (GT4 Revisited's mods hold the whole course
    // twice, the detailed half named within 85 m only).
    std::map<u16, u16> detailed, simple; // stand-in -> node, and back
    {
        std::vector<std::tuple<float, u16, u16>> pairs;
        for (u16 s : stand_ins)
            for (u16 n : near_nodes) {
                float inter = 1, a = 1, b = 1;
                for (int k = 0; k < 3; ++k) { // (a metre more each way: flat ones)
                    inter *= std::max(0.0f, std::min(boxes[s].hi[k], boxes[n].hi[k]) - std::max(boxes[s].lo[k], boxes[n].lo[k]) + 1);
                    a *= boxes[s].hi[k] - boxes[s].lo[k] + 1, b *= boxes[n].hi[k] - boxes[n].lo[k] + 1;
                }
                if (const float same = inter / (a + b - inter); same >= kSameBox) pairs.emplace_back(-same, s, n);
            }
        std::sort(pairs.begin(), pairs.end());
        for (const auto& [same, s, n] : pairs)
            if (!detailed.count(s) && !simple.count(n)) detailed[s] = n, simple[n] = s;
    }
    std::map<u16, std::vector<u16>> covers; // a stand-in without one: the nodes in its box
    for (u16 s : stand_ins) {
        if (detailed.count(s)) continue;
        for (u16 n : near_nodes) {
            const float x = centre(n, 0), z = centre(n, 2);
            if (x >= boxes[s].lo[0] && x <= boxes[s].hi[0] && z >= boxes[s].lo[2] && z <= boxes[s].hi[2]) covers[s].push_back(n);
        }
    }
    auto distance = [&](size_t n, const Point& p) {
        const float q[3] = {p.x, p.y, p.z};
        float d = 0;
        for (int k : {0, 2}) {
            const float o = std::max({boxes[n].lo[k] - q[k], q[k] - boxes[n].hi[k], 0.0f});
            d += o * o;
        }
        return std::sqrt(d);
    };
    std::vector<std::vector<u16>> lists; // a list a point: farthest first from it
    std::vector<std::pair<float, u16>> more;
    std::vector<bool> kept_out(count);
    for (Point& p : points_) {
        const std::vector<u16>& own = lists_[p.list];
        std::fill(kept_out.begin(), kept_out.end(), false);
        for (u16 s : own)
            if (const auto c = covers.find(s); c != covers.end())
                for (u16 n : c->second) kept_out[n] = true;
        more.clear();
        for (u16 n : near_nodes) {
            if (in[p.list][n] || kept_out[n]) continue;
            // (past kDetailed m the simple one, where the list names it)
            if (const auto t = simple.find(n); t != simple.end() && in[p.list][t->second] && distance(n, p) > kDetailed) continue;
            const float dx = centre(n, 0) - p.x, dz = centre(n, 2) - p.z;
            more.emplace_back(-(dx * dx + dz * dz), n);
        }
        std::sort(more.begin(), more.end());
        std::vector<u16> l;
        l.reserve(more.size() + own.size());
        for (const auto& [d, n] : more) l.push_back(n);
        for (u16 n : own)
            if (const auto t = detailed.find(n); t == detailed.end() || in[p.list][t->second] || distance(t->second, p) > kDetailed)
                l.push_back(n);
        out.before += double(own.size()) / double(points_.size()), out.after += double(l.size()) / double(points_.size());
        lists.push_back(std::move(l));
    }
    for (size_t i = 0; i < points_.size(); ++i) points_[i].list = u32(i);
    lists_ = std::move(lists);
    out.nodes = near_nodes.size() + stand_ins.size(), out.stand_ins = stand_ins.size(), out.paired = detailed.size();
    return out;
}

int scenery_list_slot(const CourseFile& file, SceneryView view) {
    int slot = kSlotSceneryVisMain;
    switch (view) {
    case SceneryView::Main: slot = kSlotSceneryVisMain; break;
    case SceneryView::Split: slot = kSlotSceneryVisSplit; break;
    case SceneryView::Mirror: slot = kSlotSceneryVisMirror; break;
    case SceneryView::SplitMirror:
        slot = file.find(kSlotSceneryVisSplitMirror) ? kSlotSceneryVisSplitMirror : kSlotSceneryVisMirror;
        break;
    }
    return file.find(slot) ? slot : 0;
}

} // namespace gt3r::course
