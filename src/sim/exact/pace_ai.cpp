// The Pace AI (pace_ai.h).

#include "sim/exact/pace_ai.h"

#include "base/ee_math.h"
#include "sim/exact/build_math.h"
#include "sim/exact/course_query.h"
#include "sim/exact/tick.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <map>
#include <cstdio>
#include <cstdlib>

namespace gt3r::sim::exact {

namespace {

const F kZero{}, kOne = F(1.0f), kHalf = F(0.5f), kTwo = F(2.0f);
const F kStep = F(2.0f); // metres of race distance between path points

F clampf(F v, F lo, F hi) { return v < lo ? lo : hi < v ? hi : v; }
F sqr(F v) { return v * v; }

// (dev) tuning knobs from GT3R_PACE="a,b,c,...", each a multiplier of its default
F knob(int i) {
    static std::array<float, 20> k = [] {
        std::array<float, 20> a;
        a.fill(1.0f);
        if (const char* e = std::getenv("GT3R_PACE")) {
            int j = 0;
            for (const char* p = e; *p && j < 20; ++j) {
                a[size_t(j)] = std::strtof(p, nullptr);
                while (*p && *p != ',') ++p;
                if (*p == ',') ++p;
            }
        }
        return a;
    }();
    return F(k[size_t(i)]);
}

// The model's cornering grip at speed v (m/s^2).
F lat_at(const PaceModel& m, F v) { return m.lat * (kOne + m.lat_k * v * v); }

// The closed polyline (xs, ys) again with a point every kStep metres along its own length.
void resample(std::vector<F>& xs, std::vector<F>& ys) {
    std::vector<F> ox, oy;
    const size_t q = xs.size();
    F carry = kZero; // the length along the current piece where the next point lies
    for (size_t i = 0; i < q; ++i) {
        const size_t j = (i + 1) % q;
        const F ex = xs[j] - xs[i], ey = ys[j] - ys[i];
        const F len = ee::sqrt(ex * ex + ey * ey);
        F at = carry;
        while (at < len) {
            const F u = at / len;
            ox.push_back(xs[i] + ex * u), oy.push_back(ys[i] + ey * u);
            at = at + kStep;
        }
        carry = at - len;
    }
    xs = std::move(ox), ys = std::move(oy);
}

// Ours: a road triangle's flag for paved run-off outside the track's edges (a mod course's: Spa's converter marks its
// tarmac run-off with it). It stays drivable at tarmac grip; only the racing line keeps off it. Nothing else reads the bit.
constexpr u8 kRunOffFlag = 0x40;

// How far to a side of a course's own line, driven as given (pace_path, no passes), cars race side by side (m).
const F kGivenRoom = F(5.0f);

// Whether a triangle counts as the racing line's road: tarmac, kerb or paved (materials 0, 1, 7, 8, 9), not the pit lane
// and not marked run-off.
bool line_road(u8 mat, u8 flags) {
    return (mat == 0 || mat == 1 || mat == 7 || mat == 8 || mat == 9) && !(flags & (1 | kRunOffFlag));
}

// Whether the road under course point (x, -y) is drivable for the racing line (line_road) within 2.5 m of height `h`
// (a bridge above or a road below is not); `seg` the query's segment hint, updated. Sets h to the height found.
bool drivable(const CourseQuery& road, F x, F y, s32& seg, F& h, u8* material = nullptr) {
    Ground g;
    g.x = x, g.z = -y, g.h = h, g.seg = seg;
    road.ground(g);
    if (g.miss || g.seg < 0) return false;
    const u8 mat = g.material;
    if (!line_road(mat, g.flags)) return false;
    if (F(2.5f) < ee::abs(g.height - h)) return false;
    seg = g.seg, h = g.height;
    if (material) *material = mat;
    return true;
}

// The racing line: the line (xs, ys) moved sideways to the least curving line within the corridor either side of it, the
// road's drivable width less `edge` for the car's centre and the walls less `clear` (wall_gaps(x, y, tx, ty, range, left,
// right)); then resampled along its own length.
// The corridor either side of the line (xs, ys): each point's left normal (nx, ny) and the offsets lo .. hi along it the
// car's centre may take (see racing_line; a point narrower than the car: -reach .. reach, `free` set).
template <class Gaps>
void corridor(const std::vector<F>& xs, const std::vector<F>& ys, const CourseQuery& road, F edge, F clear, Gaps&& wall_gaps,
              std::vector<F>& nx, std::vector<F>& ny, std::vector<F>& lo, std::vector<F>& hi, std::vector<u8>& free,
              std::vector<F>* walls_l = nullptr, std::vector<F>* walls_r = nullptr) {
    const size_t m = xs.size();
    nx.assign(m, kZero), ny.assign(m, kZero), lo.assign(m, kZero), hi.assign(m, kZero), free.assign(m, 0);
    std::vector<F> el(m), er(m), gl(m, F(24.0f)), gr(m, F(24.0f));
    const F step = F(0.25f), reach = F(24.0f);
    s32 seg = -1;
    F h = kZero;
    bool have_h = false;
    for (size_t i = 0; i < m; ++i) {
        const size_t j = (i + 1) % m, b = (i + m - 1) % m;
        F tx = xs[j] - xs[b], ty = ys[j] - ys[b];
        const F tl = ee::sqrt(tx * tx + ty * ty);
        tx = tx / tl, ty = ty / tl;
        nx[i] = -ty, ny[i] = tx; // (left normal)
        // the line's own point (its height the reference for the probes either side)
        bool on = false;
        {
            Ground g;
            g.x = xs[i], g.z = -ys[i], g.h = h, g.seg = seg;
            road.ground(g);
            if (!g.miss && 0 <= g.seg) {
                seg = g.seg, h = g.height, have_h = true;
                on = line_road(g.material, g.flags);
            }
        }
        if (!have_h) { lo[i] = hi[i] = kZero; continue; }
        F ext[2];
        for (int side = 0; side < 2; ++side) {
            const F dir = side == 0 ? kOne : -kOne;
            s32 ps = seg;
            F ph = h;
            F o = kZero, last = kZero;
            bool started = on;
            u8 mat = 0, last_mat = 0;
            while (o < reach) {
                o = o + step;
                const F px = xs[i] + nx[i] * o * dir, py = ys[i] + ny[i] * o * dir;
                if (drivable(road, px, py, ps, ph, &mat)) last = o, last_mat = mat, started = true;
                else if (started || F(3.0f) < o) break; // (off the road: the line's point itself may sit on a kerb's edge)
            }
            // the car's centre: a kerb at the edge may take the wheels to its outer edge; tarmac straight onto grass keeps
            // them a little in
            ext[side] = last - (last_mat == 1 ? edge * F(1.5f) : edge);
        }
        F wl, wr;
        wall_gaps(xs[i], ys[i], tx, ty, reach, wl, wr, &h);
        el[i] = ext[0], er[i] = ext[1], gl[i] = wl, gr[i] = wr;
        hi[i] = ee::min(ext[0], wl - clear);
        lo[i] = -ee::min(ext[1], wr - clear);
        if (hi[i] < lo[i]) lo[i] = -reach, hi[i] = reach, free[i] = 1; // (narrower than the car: a pit lane's split, a gap)
    }
    if (walls_l) *walls_l = gl, *walls_r = gr; // (the walls either side of the line's points)
    // smooth the bounds a little (a probe that slips through a gap between triangles reads as a notch)
    for (int it = 0; it < 2; ++it) {
        std::vector<F> a = lo, c = hi;
        for (size_t i = 0; i < m; ++i) {
            const size_t p = (i + m - 1) % m, q = (i + 1) % m;
            a[i] = ee::max(lo[i], ee::min(lo[p], lo[q]));
            c[i] = ee::min(hi[i], ee::max(hi[p], hi[q]));
        }
        lo = std::move(a), hi = std::move(c);
    }
    if (const char* f = std::getenv("GT3R_PACE_BOUNDS")) // (dev)
        if (FILE* o = std::fopen(f, "w")) {
            std::fprintf(o, "i,x,y,lo,hi,el,er,gl,gr\n");
            for (size_t i = 0; i < m; ++i)
                std::fprintf(o, "%zu,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f\n", i, double(xs[i].host()), double(ys[i].host()),
                             double(lo[i].host()), double(hi[i].host()), double(el[i].host()), double(er[i].host()),
                             double(gl[i].host()), double(gr[i].host()));
            std::fclose(o);
        }
}

template <class Gaps>
void racing_line(std::vector<F>& xs, std::vector<F>& ys, const CourseQuery& road, F edge, F clear, Gaps&& wall_gaps, F tight = F()) {
    const size_t m = xs.size();
    std::vector<F> nx, ny, lo, hi;
    std::vector<u8> free;
    corridor(xs, ys, road, edge, clear, wall_gaps, nx, ny, lo, hi, free);
    if (kZero < tight) {
        // A further pass, over the tight corners only: a point may move as far as its distance to the nearest point whose
        // bend is tighter than `tight` metres allows, nothing past kReach metres of one.
        const F kReach = F(90.0f), kFull = F(30.0f), most = F(24.0f);
        const s32 span = ee::to_int(kReach / kStep);
        std::vector<s32> away(m, span);
        for (size_t i = 0; i < m; ++i) {
            const size_t a = (i + m - 2) % m, b = (i + 2) % m; // (over 8 m: a single point's jitter is no corner)
            const F ux = xs[i] - xs[a], uy = ys[i] - ys[a], vx = xs[b] - xs[i], vy = ys[b] - ys[i];
            const F lu = ee::sqrt(ux * ux + uy * uy), lv = ee::sqrt(vx * vx + vy * vy);
            if (ee::abs(ux * vy - uy * vx) * tight <= lu * lv * (lu + lv) * kHalf) continue; // (sin of the turn <= length / radius)
            for (s32 k = -span + 1; k < span; ++k) {
                s32& w = away[size_t((s32(i) + k + s32(m)) % s32(m))];
                w = std::min(w, k < 0 ? -k : k);
            }
        }
        for (size_t i = 0; i < m; ++i) {
            const F f = clampf((kReach - ee::int_to_f(away[i]) * kStep) / (kReach - kFull), kZero, kOne) * most;
            lo[i] = ee::min(kZero, ee::max(lo[i], -f)), hi[i] = ee::max(kZero, ee::min(hi[i], f));
            if (f == kZero) lo[i] = hi[i] = kZero;
        }
    }
    // Least curvature: the sum of the squared second differences of the points, by gradient steps on the offsets with the
    // bounds enforced, first on every 4th point (the long bends settle), then on all.
    std::vector<F> d(m);
    for (size_t i = 0; i < m; ++i) d[i] = clampf(kZero, lo[i], hi[i]);
    auto solve = [&](size_t stride, int iters) {
        const size_t q = m / stride;
        if (q < 16) return;
        // (accelerated: the gradient taken at a point carried on past the last step, Nesterov's way; bounds enforced each step)
        std::vector<F> px(q), py(q), dd(q), yy(q), D(q * 2);
        for (size_t k = 0; k < q; ++k) dd[k] = yy[k] = d[k * stride];
        const F rate = F(0.06f);
        for (int it = 0; it < iters; ++it) {
            for (size_t k = 0; k < q; ++k) {
                const size_t i = k * stride;
                px[k] = xs[i] + nx[i] * yy[k], py[k] = ys[i] + ny[i] * yy[k];
            }
            for (size_t k = 0; k < q; ++k) {
                const size_t a = (k + q - 1) % q, c = (k + 1) % q;
                D[2 * k] = px[a] + px[c] - px[k] - px[k], D[2 * k + 1] = py[a] + py[c] - py[k] - py[k];
            }
            const F carry = ee::int_to_f(it) / ee::int_to_f(it + 3);
            for (size_t k = 0; k < q; ++k) {
                const size_t a = (k + q - 1) % q, c = (k + 1) % q, i = k * stride;
                const F g = (D[2 * a] + D[2 * c] - D[2 * k] - D[2 * k]) * nx[i] + (D[2 * a + 1] + D[2 * c + 1] - D[2 * k + 1] - D[2 * k + 1]) * ny[i];
                const F next = clampf(yy[k] - g * rate, lo[i], hi[i]);
                yy[k] = clampf(next + (next - dd[k]) * carry, lo[i], hi[i]);
                dd[k] = next;
            }
        }
        // back onto every point: between the solved ones, linearly
        for (size_t k = 0; k < q; ++k) {
            const size_t i = k * stride, n = (k + 1) % q, end = k + 1 < q ? (k + 1) * stride : m;
            for (size_t r = i; r < end; ++r) {
                const F u = ee::int_to_f(s32(r - i)) / ee::int_to_f(s32(end - i));
                d[r] = clampf(dd[k] + (dd[n] - dd[k]) * u, lo[r], hi[r]);
            }
        }
    };
    const s32 iters = ee::to_int(F(400.0f) * knob(11));
    for (size_t stride = 32; stride >= 1; stride /= 2) solve(stride, iters);
    for (size_t i = 0; i < m; ++i) xs[i] = xs[i] + nx[i] * d[i], ys[i] = ys[i] + ny[i] * d[i];
    resample(xs, ys);
}

} // namespace

PacePath pace_path(const AiCourse& k, const std::vector<std::vector<course::Vec3>>& walls, F clear, const CourseQuery* road,
                   F edge, int passes, const std::vector<PaceNudge>& nudges) {
    PacePath out;
    const int line = k.resolve(6);
    if (line < 0 || line == 3 || line == 4) return out;
    const std::vector<AiPoint>& L = k.lines[size_t(line)];
    if (L.size() < 3 || !(kZero < k.lap_length)) return out;
    out.lap = k.lap_length;
    // Densely along the race distance first (every metre), then evenly along the line's own length (every kStep metres),
    // then smoothed (a jump in the line's race distances leaves a kink that would read as a hairpin).
    const s32 n = ee::to_int(k.lap_length);
    if (n < 64) return out;
    std::vector<F> dx_, dy_;
    int hint = 0;
    F lx, ly;
    bool have = false;
    for (s32 i = 0; i < n; ++i) {
        const F s = ee::int_to_f(i);
        while (size_t(hint) < L.size() && L[size_t(hint)].dist <= s) ++hint;
        F x, y, h;
        if (k.evaluate(line, hint, s, x, y, h)) lx = x, ly = y, have = true;
        else if (!have) continue;
        if (!dx_.empty() && sqr(lx - dx_.back()) + sqr(ly - dy_.back()) < F(0.04f)) continue;
        dx_.push_back(lx), dy_.push_back(ly);
    }
    if (dx_.size() < 64) return out;
    std::vector<F> xs, ys;
    {
        const size_t q = dx_.size();
        F carry = kZero; // the length along the current piece where the next point lies
        for (size_t i = 0; i < q; ++i) {
            const size_t j = (i + 1) % q;
            const F ex = dx_[j] - dx_[i], ey = dy_[j] - dy_[i];
            const F len = ee::sqrt(ex * ex + ey * ey);
            F at = carry;
            while (at < len) {
                const F u = at / len;
                xs.push_back(dx_[i] + ex * u), ys.push_back(dy_[i] + ey * u);
                at = at + kStep;
            }
            carry = at - len;
        }
    }
    auto smooth = [&](int passes) {
        const size_t q = xs.size();
        for (int it = 0; it < passes; ++it) {
            std::vector<F> nx(q), ny(q);
            for (size_t i = 0; i < q; ++i) {
                const size_t a = (i + q - 1) % q, b = (i + 1) % q;
                nx[i] = xs[i] + (xs[a] + xs[b] - xs[i] - xs[i]) * F(0.25f);
                ny[i] = ys[i] + (ys[a] + ys[b] - ys[i] - ys[i]) * F(0.25f);
            }
            xs = std::move(nx), ys = std::move(ny);
        }
    };
    smooth(6);
    if (xs.size() < 32) return out;
    // The walls' segments on a 16 m grid, each listed in the cells within 32 m of it.
    struct Seg {
        F ax, ay, bx, by, h; // (h: the course height of its middle)
    };
    std::vector<Seg> segs;
    for (const std::vector<course::Vec3>& line : walls)
        for (size_t k = 0; k + 1 < line.size(); ++k)
            segs.push_back({F(line[k].x), -F(line[k].z), F(line[k + 1].x), -F(line[k + 1].z), (F(line[k].y) + F(line[k + 1].y)) * kHalf});
    const F cell = F(16.0f);
    std::map<std::pair<s32, s32>, std::vector<u32>> grid;
    for (u32 si = 0; si < u32(segs.size()); ++si) {
        const Seg& g = segs[si];
        const F lx = ee::min(g.ax, g.bx), hx = ee::max(g.ax, g.bx), ly = ee::min(g.ay, g.by), hy = ee::max(g.ay, g.by);
        if (F(64.0f) < hx - lx || F(64.0f) < hy - ly) continue; // (a long straight wall: rare; its ends are near anyway)
        for (s32 gx = ee::to_int(lx / cell) - 2; gx <= ee::to_int(hx / cell) + 2; ++gx)
            for (s32 gy = ee::to_int(ly / cell) - 2; gy <= ee::to_int(hy / cell) + 2; ++gy) grid[{gx, gy}].push_back(si);
    }
    // The nearest wall on either side of point (x, y) heading (tx, ty), within `range` (with a height: walls within 4 m of it,
    // not a bridge's above or a road's below; and with `along`, only walls running along the road).
    auto wall_gaps = [&](F x, F y, F tx, F ty, F range, F& left, F& right, const F* height, bool along = true) {
        left = range, right = range;
        const auto it = grid.find({ee::to_int(x / cell), ee::to_int(y / cell)});
        if (it == grid.end()) return;
        for (u32 si : it->second) {
            const Seg& g = segs[si];
            if (height && F(4.0f) < ee::abs(g.h - *height)) continue;
            const F dx = g.bx - g.ax, dy = g.by - g.ay;
            const F l2 = dx * dx + dy * dy;
            // (with a height, the racing line's corridor: only walls along the road, not one's end across it, as a pit
            // lane's divider has)
            if (height && along && kZero < l2 && sqr(dx * tx + dy * ty) < F(0.16f) * l2) continue;
            F u = l2 == kZero ? kZero : ((x - g.ax) * dx + (y - g.ay) * dy) / l2;
            u = clampf(u, kZero, kOne);
            const F qx = g.ax + dx * u - x, qy = g.ay + dy * u - y;
            const F d = ee::sqrt(qx * qx + qy * qy);
            const F side = tx * qy - ty * qx; // > 0: the wall is on the left
            if (kZero < side) left = ee::min(left, d);
            else right = ee::min(right, d);
        }
    };
    // The spacing of the points favours the inside of a tight corner (points moved outwards spread, and the measure grows
    // with their spacing): `passes` > 1 solves again from the line found, the corners tighter than 150 m only.
    const F tight = F(150.0f);
    if (road)
        for (int r = 0; r < passes; ++r) racing_line(xs, ys, *road, edge, clear, wall_gaps, r == 0 ? kZero : tight);
    if (road && passes == 0) smooth(14); // (a given line's jitter: at Spa, 715 steering reversals in three laps down to 402)
    smooth(2);
    const size_t m = xs.size();
    if (m < 32) return out;
    // Off the walls: each point's nearest wall on either side (within 12 m), and the shift that leaves `clear` to it.
    {
        std::vector<F> shift(m);
        // (with the road: the line's height, so a wall of a road below or a bridge above does not count, as for the corridor;
        // Suzuka's 130R passes over two walls 6 m down, and pushing off them bent the line into kinks the cars braked and
        // swerved for. A wall's end across the road still counts here: the line keeps clear of a pit divider's nose.)
        s32 gseg = -1;
        F gh = kZero;
        bool have_h = false;
        for (size_t i = 0; i < m; ++i) {
            const size_t j = (i + 1) % m, h = (i + m - 1) % m;
            F tx = xs[j] - xs[h], ty = ys[j] - ys[h];
            const F tl = ee::sqrt(tx * tx + ty * ty);
            tx = tx / tl, ty = ty / tl;
            bool on = false;
            if (road) {
                Ground g;
                g.x = xs[i], g.z = -ys[i], g.h = gh, g.seg = gseg;
                road->ground(g);
                if (!g.miss && 0 <= g.seg) gseg = g.seg, gh = g.height, have_h = on = true;
            }
            F left, right;
            wall_gaps(xs[i], ys[i], tx, ty, F(12.0f), left, right, on && have_h ? &gh : nullptr, false);
            F s = kZero;
            if (left < clear) s = s - (clear - left);
            if (right < clear) s = s + (clear - right);
            if (left < clear && right < clear) s = (right - left) * kHalf; // (both: the middle)
            shift[i] = s;
        }
        // spread each shift over the 12 points either side, so the line bends off the wall gently (the largest push each way
        // wins, the two ways added), then smoothed
        std::vector<F> sm(m), pos(m), neg(m);
        for (size_t i = 0; i < m; ++i)
            for (s64 d = -12; d <= 12; ++d) {
                const size_t q = size_t((s64(i) + d + s64(m)) % s64(m));
                const F w = kOne - ee::int_to_f(s32(d < 0 ? -d : d)) / F(13.0f);
                const F v = shift[q] * w;
                if (pos[i] < v) pos[i] = v;
                if (v < neg[i]) neg[i] = v;
            }
        for (size_t i = 0; i < m; ++i) sm[i] = pos[i] + neg[i];
        for (int it = 0; it < 4; ++it) {
            std::vector<F> o(m);
            for (size_t i = 0; i < m; ++i) {
                F s = kZero;
                for (s64 d = -2; d <= 2; ++d) s = s + sm[size_t((s64(i) + d + s64(m)) % s64(m))];
                o[i] = s * F(0.2f);
            }
            sm = std::move(o);
        }
        std::vector<F> nx(m), ny(m);
        for (size_t i = 0; i < m; ++i) {
            const size_t j = (i + 1) % m, h = (i + m - 1) % m;
            F tx = xs[j] - xs[h], ty = ys[j] - ys[h];
            const F tl = ee::sqrt(tx * tx + ty * ty);
            nx[i] = xs[i] - (ty / tl) * sm[i], ny[i] = ys[i] + (tx / tl) * sm[i]; // (left normal: (-ty, tx))
        }
        xs = std::move(nx), ys = std::move(ny);
    }
    // The course's own corrections.
    if (!nudges.empty()) {
        std::vector<F> by(m);
        for (const PaceNudge& g : nudges)
            for (size_t k = 0; k < g.off.size(); ++k) {
                const F mid = F(g.at) + ee::int_to_f(s32(k)) * F(g.step);
                for (s32 i = std::max(0, ee::to_int((mid - F(g.step) * F(2.0f)) / kStep)); i < s32(m); ++i) {
                    const F u = ee::abs(ee::int_to_f(i) * kStep - mid) / F(g.step);
                    if (F(2.0f) <= u) {
                        if (mid < ee::int_to_f(i) * kStep) break;
                        continue;
                    }
                    const F v = F(2.0f) - u, w = kOne - u;
                    F b = v * v * v; // (the cubic B-spline, times 6)
                    if (u < kOne) b = b - F(4.0f) * w * w * w;
                    by[size_t(i)] = by[size_t(i)] + F(g.off[k]) * b / F(6.0f);
                }
            }
        std::vector<F> nx = xs, ny = ys;
        for (size_t i = 0; i < m; ++i) {
            if (by[i] == kZero) continue;
            const size_t j = (i + 1) % m, h = (i + m - 1) % m;
            const F tx = xs[j] - xs[h], ty = ys[j] - ys[h], tl = ee::sqrt(tx * tx + ty * ty);
            nx[i] = xs[i] - (ty / tl) * by[i], ny[i] = ys[i] + (tx / tl) * by[i];
        }
        xs = std::move(nx), ys = std::move(ny);
    }
    smooth(3);
    out.p.resize(m);
    for (size_t i = 0; i < m; ++i) {
        const size_t j = (i + 1) % m;
        const F dx = xs[j] - xs[i], dy = ys[j] - ys[i];
        const F len = ee::sqrt(dx * dx + dy * dy);
        PacePoint& p = out.p[i];
        p.x = xs[i], p.y = ys[i], p.len = len;
        p.tx = dx / len, p.ty = dy / len;
    }
    // Curvature: the turn between the tangents either side over the length between them; then smoothed over 5 points.
    std::vector<F> raw(m);
    for (size_t i = 0; i < m; ++i) {
        const PacePoint& a = out.p[(i + m - 1) % m];
        const PacePoint& b = out.p[i];
        const F cr = a.tx * b.ty - a.ty * b.tx, dt = a.tx * b.tx + a.ty * b.ty;
        raw[i] = ee::atan2(cr, dt) / ((a.len + b.len) * kHalf);
    }
    for (size_t i = 0; i < m; ++i) {
        F s = kZero;
        for (s64 d = -2; d <= 2; ++d) s = s + raw[out.wrap(s64(i) + d)];
        out.p[i].kappa = s * F(0.2f);
    }
    // The room beside the line for racing side by side: the road's width as for the line, walls kept 1.6 m off (a point
    // narrower than the car, as at a pit lane's split: none), the least of the 3 points either side.
    if (road) {
        std::vector<F> nx, ny, lo, hi, wl, wr;
        std::vector<u8> free;
        corridor(xs, ys, *road, edge, F(1.6f), wall_gaps, nx, ny, lo, hi, free, &wl, &wr);
        std::vector<F> rl(m), rr(m);
        for (size_t i = 0; i < m; ++i)
            rl[i] = free[i] ? kZero : ee::max(kZero, hi[i]), rr[i] = free[i] ? kZero : ee::max(kZero, -lo[i]);
        for (size_t i = 0; i < m; ++i) {
            F a = rl[i], b = rr[i];
            for (s64 k = -3; k <= 3; ++k) {
                const size_t q = size_t((s64(i) + k + s64(m)) % s64(m));
                a = ee::min(a, rl[q]), b = ee::min(b, rr[q]);
            }
            // (the course's own line: its paved run-off may be tarmac to the road's data, so no further from the line than a
            // track is wide)
            if (passes == 0) a = ee::min(a, kGivenRoom), b = ee::min(b, kGivenRoom);
            out.p[i].room_l = a, out.p[i].room_r = b;
            out.p[i].wall_l = wl[i], out.p[i].wall_r = wr[i];
        }
    }
    return out;
}

void pace_speeds(const PacePath& path, PaceProfile& prof, F top) {
    const size_t n = path.p.size();
    prof.scale.resize(n, kOne);
    prof.v.assign(n, top);
    const PaceModel& m = prof.m;
    const F vmin = F(8.0f);
    for (size_t i = 0; i < n; ++i) {
        const F k = ee::abs(path.p[i].kappa);
        const F den = k - m.lat * m.lat_k; // v^2 k = lat (1 + lat_k v^2)
        F v = top;
        if (kZero < den) {
            v = ee::sqrt(m.lat / den) * prof.scale[i];
            if (top < v) v = top;
        }
        prof.v[i] = v < vmin ? vmin : v;
    }
    // Braking back from each point: the deceleration the grip left over by its cornering allows (a friction ellipse).
    for (int pass = 0; pass < 2; ++pass)
        for (s64 i = s64(n) - 1; i >= 0; --i) {
            const size_t a = size_t(i), b = path.wrap(i + 1);
            const F vb = prof.v[b];
            const F grip = lat_at(m, vb);
            F u = sqr(vb) * ee::abs(path.p[b].kappa) / grip;
            u = u * u;
            F left = kOne - u;
            if (left < F(0.15f)) left = F(0.15f);
            const F dec = m.brake * prof.brake_scale * (kOne + m.lat_k * vb * vb) * ee::sqrt(left);
            const F reach = ee::sqrt(vb * vb + kTwo * path.p[a].len * dec);
            if (reach < prof.v[a]) prof.v[a] = reach;
        }
}

void pace_pack_plan(const PacePath& path, PaceProfile& prof, F top) {
    PaceProfile eased = prof;
    for (size_t i = 0; i < eased.scale.size() && i < prof.ease.size(); ++i) eased.scale[i] = eased.scale[i] * (kOne - prof.ease[i]);
    pace_speeds(path, eased, top);
    prof.pack_v = std::move(eased.v);
}

bool pace_sharp(const Car& c) {
    return (tire_record(c.p, 0, 0).peak_slip + tire_record(c.p, 1, 0).peak_slip) * kHalf < F(0.19f);
}

PaceModel pace_model_guess(const Car& c) {
    const Driver& d = c.ai;
    const TireRecord& rf = tire_record(c.p, 0, 0);
    const TireRecord& rr = tire_record(c.p, 2, 0);
    PaceModel m;
    // ai_corner_speed's grip (its speeds are sqrt(a r (1 + k v^2)) before the driver's scale and offset)
    m.lat = (d.front_weight * rf.mu[0]) * rf.grip + ((kOne - d.front_weight) * rr.mu[0]) * rr.grip;
    m.lat = m.lat * knob(4);
    m.lat_k = d.downforce;
    // ai_braking's: a braking distance of (v^2 - v1^2) C, C at least 1 / (2 grip g)
    const F load = (c.p.weight * kHalf) / c.p.width[0];
    const F grip = rf.mu[0] * lookup_bisect(rf.load_curve, load) * rf.brake_peak * c.p.cam_offset[0];
    F coef = c.p.brake_coef;
    const F floor = kOne / ((grip + grip) * F(9.8f));
    if (coef < floor) coef = floor;
    m.brake = kOne / (kTwo * coef);
    return m;
}

namespace {

// Where car k is along the path from point i0 (ds, m: ahead positive) and its offset from it (lat, m: left positive), from
// its own state when the Pace AI drives it, else found near the point it was last found at. False when it is not racing.
bool locate(const PacePath& path, std::span<const Car> cars, std::span<PaceCar> all, size_t k, size_t i0, F& ds, F& lat) {
    const Car& o = cars[k];
    if (o.ghost || o.finished) return false;
    PaceCar& os = all[k];
    const size_t n = path.p.size();
    s32 j;
    if (os.driving && 0 <= os.idx) {
        j = os.idx, lat = os.lat_err;
    } else {
        auto d2 = [&](size_t i) { return sqr(path.p[i].x - o.pos.x) + sqr(path.p[i].y - o.pos.y); };
        size_t best = 0;
        if (os.near < 0 || size_t(os.near) >= n) {
            for (size_t i = 1; i < n; ++i)
                if (d2(i) < d2(best)) best = i;
        } else {
            best = size_t(os.near);
            for (s64 q = -8; q <= 24; ++q) {
                const size_t i = path.wrap(s64(os.near) + q);
                if (d2(i) < d2(best)) best = i;
            }
        }
        os.near = s32(best), j = s32(best);
        const PacePoint& p = path.p[best];
        lat = p.tx * (o.pos.y - p.y) - p.ty * (o.pos.x - p.x);
        if (F(20.0f) < ee::abs(lat)) return false; // (in the pit lane, or lost)
    }
    s64 dj = s64(j) - s64(i0);
    const s64 half = s64(n) / 2;
    if (half <= dj) dj -= s64(n);
    if (dj < -half) dj += s64(n);
    ds = ee::int_to_f(s32(dj)) * kStep;
    return true;
}

// The least room beside the path over points i .. i + count.
void room_ahead(const PacePath& path, size_t i, s32 count, F& left, F& right) {
    left = path.p[i].room_l, right = path.p[i].room_r;
    for (s32 k = 1; k <= count; ++k) {
        const PacePoint& p = path.p[path.wrap(s64(i) + k)];
        left = ee::min(left, p.room_l), right = ee::min(right, p.room_r);
    }
}

// How much nearer the wall on a side than it runs there alone a car may come at path point q (m): to 2 m from it.
F wall_slack(const PacePath& path, const PaceProfile& prof, F crowd, size_t q, bool left) {
    const F keep = F(2.0f), ran = prof.ran[q] + (prof.room.empty() ? kZero : prof.room[q] * crowd);
    return ee::max(kZero, left ? path.p[q].wall_l - ran - keep : path.p[q].wall_r + ran - keep);
}

// The room either side of the path around point i, as the road runs: the median over 60 m each way (a pit lane's mouth or a
// run-off opens it for 20 to 40 m).
void road_about(const PacePath& path, size_t i, F& left, F& right) {
    std::array<F, 31> l, r;
    for (size_t k = 0; k < l.size(); ++k) {
        const PacePoint& p = path.p[path.wrap(s64(i) + (s64(k) - 15) * 2)];
        l[k] = p.room_l, r[k] = p.room_r;
    }
    const auto less = [](F a, F b) { return a < b; };
    std::nth_element(l.begin(), l.begin() + 15, l.end(), less), std::nth_element(r.begin(), r.begin() + 15, r.end(), less);
    left = l[15], right = r[15];
}

// Whether `a` is a lap or more ahead of `b` in the race, `ds` metres ahead of it on the road (behind: negative): the race
// distance between them less that is whole laps.
bool laps_car(const Car& a, const Car& b, F ds, F lap) {
    const F d = ee::int_to_f(s32(a.laps) - s32(b.laps)) * lap + (a.f3e4 - b.f3e4) - ds;
    return lap * kHalf < d;
}

} // namespace

// Racecraft: the offset from the path the car drives. Held up behind a slower car, it moves out to pass on the side with
// room (the inside of the corner coming, when both have it), back onto the path once by; any car beside it (overlapping)
// keeps it a car's width and a little away, so a car being passed leaves room too.
void racecraft(Car& c, PaceCar& st, const PaceShared& sh, std::span<const Car> cars, std::span<PaceCar> all, size_t i0, F e,
               F av) {
    const PacePath& path = sh.path;
    const size_t me = size_t(c.index);
    static const bool off_dev = std::getenv("GT3R_PACE_RC") && std::getenv("GT3R_PACE_RC")[0] == '0'; // (dev: no racecraft)
    if (off_dev) return;
    const F gapw = F(2.5f); // (the centres' spacing side by side, m)
    const F wide = F(2.6f);   // the offset from the passed car's
    const F plan = sh.cars[me]->v[i0] * sh.skill;
    // the car ahead in this car's lane, and the cars beside it
    s32 ahead = -1;
    F a_ds = kZero, a_lat = kZero;
    // (lapping, GT3R_PACE_LAPPING=0: none of it, to compare) the car a lap or more ahead close behind this one
    static const bool lapping_on = !(std::getenv("GT3R_PACE_LAPPING") && std::getenv("GT3R_PACE_LAPPING")[0] == '0');
    const bool race_laps = lapping_on && st.seen.empty();
    s32 lapper = -1;
    F l_ds = kZero, l_lat = kZero;
    // (off the start: a car in the way between this one's lane and the line)
    const F inward = kZero < st.lane ? F(-1.0f) : F(1.0f);
    bool lane_shut = false;
    F lo = F(-99.0f), hi = F(99.0f); // what the cars beside leave
    for (size_t k = 0; k < cars.size() && k < all.size(); ++k) {
        if (k == me) continue;
        F ds, lat;
        if (!locate(path, cars, all, k, i0, ds, lat)) continue;
        if (st.launch == 1) { // (beside, or no proper gap: 14 m ahead or 10 m behind, more when closing)
            const F side = (lat - st.off) * inward, dv = cars[k].speed - c.speed;
            if (kZero < side && side < F(3.8f) && -(F(10.0f) + ee::max(kZero, dv) * kTwo) < ds &&
                ds < F(14.0f) + ee::max(kZero, -dv) * F(3.0f))
                lane_shut = true;
        }
        if (race_laps && F(-30.0f) < ds && ds < F(3.0f) && (lapper < 0 || l_ds < ds) && c.speed < cars[k].speed + F(3.0f) &&
            laps_car(cars[k], c, ds, path.lap))
            lapper = s32(k), l_ds = ds, l_lat = lat;
        if (ee::abs(ds) < F(5.5f)) { // beside (overlapping)
            if (e < lat) hi = ee::min(hi, lat - gapw);
            else lo = ee::max(lo, lat + gapw);
            continue;
        }
        if (F(5.5f) <= ds && ds < F(40.0f) && ee::abs(lat - st.off) < F(2.4f) && (ahead < 0 || ds < a_ds))
            ahead = s32(k), a_ds = ds, a_lat = lat;
    }
    // (half a second before it counts: a car's laps and its metres turn over a moment apart at the line)
    if (0 <= lapper && lapper == st.lapper) st.lapper_t = ee::min(st.lapper_t + c.dt, F(20.0f));
    else st.lapper_t = kZero;
    st.lapper = lapper;
    const bool lapped = 0 <= lapper && F(0.5f) < st.lapper_t;
    // (this car laps the one ahead: that one gives it room, so it goes for it sooner and from further back)
    // (a car the Pace AI does not drive, the player's, keeps no such note: by the laps alone)
    const bool lapping = race_laps && 0 <= ahead &&
                         (all[size_t(ahead)].driving ? all[size_t(ahead)].lapper == s32(me) && F(0.5f) < all[size_t(ahead)].lapper_t
                                                     : laps_car(c, cars[size_t(ahead)], kZero - a_ds, path.lap));
    // Held up: close behind a car slower than this car's plan here (stuck counts up; below zero, after a pass given up, the
    // wait before another).
    // (really held: this car itself kept well under its plan by it, not a car of its own pace a tow ahead)
    const F under = F(0.97f);
    const bool held = 0 <= ahead && a_ds < F(14.0f) && cars[size_t(ahead)].speed + F(0.3f) < plan && c.speed < plan * under;
    st.fr = held || 0 <= st.pass_car ? ee::min(st.fr + c.dt, F(20.0f)) : ee::max(kZero, st.fr - c.dt * F(0.25f));
    // (a car of its own pace close ahead, no faster than this car's plan: it goes for it too, after a while in its tow)
    const bool close = 0 <= ahead && a_ds < F(13.0f) && cars[size_t(ahead)].speed < plan;
    if (st.stuck < kZero) st.stuck = ee::min(kZero, st.stuck + c.dt);
    else st.stuck = held || close ? st.stuck + c.dt : ee::max(kZero, st.stuck - c.dt * kTwo);
    const F wait = lapping ? kZero : held ? F(0.3f) : F(2.0f);
    // Pulling out: from the tow, close behind (12 m, centre to centre) and at least as fast, before a braking zone (6 s at
    // most ahead), to the inside of its corner when there is room for it there, else round the outside; with no braking
    // zone ahead, to whichever side has room; not while the car ahead is itself pulling out to pass (it follows that one
    // through in its tow). A car of its own pace counts too, after 2 s in its tow.
    // Or catching it fast (a straight's speed): pulled out to whichever side has room, so it goes by on the straight
    // instead of lifting behind.
    // (from pace_rev 7: faster at the same place on the road. Into a corner the gap closes because the car ahead brakes first,
    // and a car that pulled out for that lost 0.2 to 0.4 s a time, every lap at the same corners, and fell away from it.)
    const auto faster_there = [&] {
        const size_t q = path.wrap(s64(i0) + ee::to_int(a_ds / kStep));
        return a_ds < F(20.0f) && kZero <= st.stuck && cars[size_t(ahead)].speed + F(2.0f) < sh.cars[me]->v[q] * sh.skill;
    };
    const F closing = 0 <= ahead ? c.speed - cars[size_t(ahead)].speed : kZero;
    const bool catching = 0 <= ahead && F(2.0f) < closing && (a_ds - F(7.0f)) / closing < (lapping ? F(4.0f) : F(2.5f)) &&
                          (!sh.same_spot || lapping || faster_there());
    // (a car being lapped starts no pass of its own)
    if (!lapped && st.rejoin == 0 && st.pass_car < 0 && 0 <= ahead && (all[size_t(ahead)].pass_car < 0 || lapping) &&
        (catching || ((held || close) && wait < st.stuck && a_ds < (lapping ? F(18.0f) : F(12.0f)) && cars[size_t(ahead)].speed <= c.speed + F(0.5f)))) {
        // the next braking zone: where the plan drops a tenth below this car's speed, within 6 s; its corner's inside
        const PaceProfile& pr = *sh.cars[me];
        F bdist = kZero, bturn = kZero;
        s32 bk = -1;
        for (s32 k = 0; k < 160 && bdist < av * F(6.0f); ++k) {
            const size_t j = path.wrap(s64(i0) + k);
            if (bk < 0 && pr.v[j] * sh.skill < av * F(0.9f)) bk = k;
            if (0 <= bk && k < bk + 40) bturn = bturn + path.p[j].kappa;
            bdist = bdist + path.p[j].len;
        }
        // (room for it up to the braking point and a little into it, when it is out-braking it there: beside it by then, the
        // car it is passing gives it the room through the corner)
        const s32 nroom = ee::to_int(ee::max(av, F(10.0f)) * (catching ? F(1.5f) : F(3.0f)) / kStep);
        F rl, rr;
        room_ahead(path, i0, 0 <= bk && !catching ? ee::min(nroom, bk + 8) : nroom, rl, rr);
        const F gl = a_lat + wide, gr = a_lat - wide;
        const bool okl = gl <= rl, okr = -rr <= gr;
        // (to the inside of the corner at the end of it, so the car arrives beside it there, out-braking it)
        s8 side = 0;
        if (0 <= bk) {
            const s8 in = kZero < bturn ? 1 : -1;
            if (in == 1 ? okl : okr) side = in;
            else if (in == 1 ? okr : okl) side = s8(-in);
        } else {
            side = okl && okr ? (kZero < bturn ? 1 : -1) : okl ? 1 : okr ? -1 : 0;
        }
        if (side != 0) st.pass_car = ahead, st.pass_side = side, st.pass_best = a_ds, st.pass_t = kZero;
    }
    F goal = kZero;
    if (0 <= st.pass_car) {
        F ds, lat;
        const bool on = locate(path, cars, all, size_t(st.pass_car), i0, ds, lat);
        // (gaining: closer than it has yet been; not gaining for 4 s, or 20 m back: given up)
        if (on && ds < st.pass_best - F(0.3f)) st.pass_best = ds, st.pass_t = kZero;
        else st.pass_t = st.pass_t + c.dt;
        // (from pace_rev 7: in a corner, not yet beside it and no nearer for 0.7 s: back to the line, not round it on the outside)
        const bool lost = sh.same_spot && !lapping && F(0.01f) < ee::abs(path.p[i0].kappa) && F(7.0f) < ds && F(0.7f) < st.pass_t;
        const bool give_up = !on || lost || F(20.0f) < ds || (F(4.0f) < st.pass_t && F(3.0f) < ds);
        if (on && ds < F(-7.0f)) st.pass_car = -1, st.pass_side = 0, st.fr = kZero; // (by: back to the line)
        else if (give_up) st.pass_car = -1, st.pass_side = 0, st.stuck = lapping ? F(-0.5f) : F(-2.0f);
        else {
            // (beside where it is, or where it is heading when it is pulling out to pass too: as far as the room lets it, below)
            const PaceCar& t = all[size_t(st.pass_car)];
            F l = lat;
            if (0 <= t.pass_car) l = 0 < st.pass_side ? ee::max(lat, t.off_goal) : ee::min(lat, t.off_goal);
            goal = l + wide * ee::int_to_f(st.pass_side);
        }
    }
    // Letting by a car held up behind it that is pulling out beside it (4 s and more, its nose within 8 m): over a little
    // to the other side, and a little off the pace (below); any car pulling out close behind it gets racing room. Only
    // when this car has no pass of its own.
    st.give = 0;
    if (st.pass_car < 0) {
        for (size_t k = 0; k < cars.size() && k < all.size(); ++k) {
            if (k == me || all[k].pass_car != s32(me)) continue;
            F ds, lat;
            if (!locate(path, cars, all, k, i0, ds, lat)) continue;
            // (held up behind it 4 s and more, its nose within 8 m: over 1 m and off the pace)
            if (F(4.0f) <= all[k].fr && F(-8.0f) <= ds && ds <= F(3.0f)) {
                goal = F(-1.0f) * ee::int_to_f(all[k].pass_side);
                st.give = 1;
                break;
            }
            // (pulling out for a gap close behind it, 3 m nose to tail or closer: racing room, over to the other side)
            if (F(-9.0f) <= ds && ds <= F(3.0f)) {
                goal = F(-1.5f) * ee::int_to_f(all[k].pass_side);
                break;
            }
        }
        // Being lapped (blue flags): on its line at its own pace, but over to one side for the car lapping it: the side away
        // from its pass, or before it has picked one the side away from where it is, 1.5 m, on the straights and gentle bends; off the
        // pace a little (as above) once it is alongside or on its bumper.
        if (lapped) {
            const s8 ps = all[size_t(lapper)].pass_car == s32(me) ? all[size_t(lapper)].pass_side : s8(0);
            if (ps != 0) goal = F(-1.5f) * ee::int_to_f(ps);
            else if (ee::abs(path.p[i0].kappa) < F(0.004f) && F(0.5f) < ee::abs(l_lat - e)) goal = kZero < l_lat - e ? F(-1.5f) : F(1.5f);
            if (F(-10.0f) < l_ds) st.give = 1;
        }
    }
    // Off the start: the lane it started in, its place across the road (the line itself crosses it), straight on for 1.5 s, then over towards the line at 0.8 m/s while nothing is in
    // the way there; from the lane a pass took it to, after one.
    if (st.launch == 1) {
        st.launch_t = st.launch_t + c.dt;
        F left, right;
        road_about(path, i0, left, right);
        const F width = ee::max(left + right, F(3.0f));
        if (0 <= st.pass_car) st.lane = st.off;
        else {
            const F most = kTwo * c.dt, step = F(0.8f) * c.dt;
            if (kZero <= st.lane_at) st.lane = clampf(st.lane_at * width - right, st.lane - most, st.lane + most);
            if (F(1.5f) < st.launch_t && !lane_shut) st.lane = ee::abs(st.lane) <= step ? kZero : st.lane + inward * step;
            // (at most half a metre over from the car itself: it must be able to stop when something comes there)
            const F in_most = st.off * inward + kHalf;
            if (in_most < st.lane * inward && st.lane * inward <= kZero) st.lane = in_most * inward;
            goal = st.lane;
        }
        st.lane_at = clampf((st.lane + right) / width, kZero, kOne);
    }
    // The room it may use now: no more than it can give back, at 1.8 m/s sideways, before the road narrows (the next 3 s).
    F rl = F(99.0f), rr = F(99.0f), dist = kZero;
    const F vv = ee::max(av, F(5.0f));
    for (s32 k = 0; k < 120 && dist < vv * F(3.0f); ++k) {
        const PacePoint& p = path.p[path.wrap(s64(i0) + k)];
        const F give = F(1.8f) * ee::max(kZero, dist / vv - F(0.8f)); // (the car answers ~0.8 s behind)
        // (a little kept back: the car follows its offset only within about that)
        const F keep = F(0.6f);
        rl = ee::min(rl, p.room_l - keep + give), rr = ee::min(rr, p.room_r - keep + give);
        dist = dist + p.len;
    }
    // (out of the pit lane: its side, as far out as the room here leaves, 1 m in)
    if (st.rejoin != 0) goal = 0 < st.rejoin ? path.p[i0].room_l - kOne : kOne - path.p[i0].room_r;
    // (a slip, Easy and Normal: running 1.5 m wide of the line in this stretch's corners, as far as the road lets it)
    if (st.slip == 2 && st.pass_car < 0 && !st.give && F(0.004f) < ee::abs(path.p[i0].kappa))
        goal = goal + (path.p[i0].kappa < kZero ? F(1.5f) : F(-1.5f));
    // (the road's edges before the cars beside: a car squeezed against the edge holds its line, the other gives way)
    if (lo <= hi) goal = clampf(goal, lo, hi);
    else goal = st.off; // (between two: hold the line it has)
    // (from pace_rev 5: beside a wall, no more than is left there from where the car runs alone)
    if (const PaceProfile& prof = *sh.cars[me]; sh.wall_guard && st.seen.empty() && prof.ran.size() == path.p.size()) {
        F at = kZero;
        for (s32 k = 0; k < 120 && at < vv * F(3.0f); ++k) {
            const size_t q = path.wrap(s64(i0) + k);
            const F give = F(1.8f) * ee::max(kZero, at / vv - F(1.4f)); // (time to move back)
            rl = ee::min(rl, wall_slack(path, prof, st.crowd, q, true) + give), rr = ee::min(rr, wall_slack(path, prof, st.crowd, q, false) + give);
            at = at + path.p[q].len;
        }
    }
    rl = ee::max(rl, kZero), rr = ee::max(rr, kZero);
    goal = clampf(goal, -rr, rl);
    const F cap = st.rejoin != 0 || st.launch == 1 ? F(12.0f) : F(6.0f);
    goal = clampf(goal, -cap, cap); // (never far off the line: the car follows it well only near it)
    st.off_goal = goal;
    // Towards it smoothly: a sideways speed that grows with the car's (faster when a car beside crowds it), reached and
    // shed at a limited sideways acceleration, so the steering can follow; never past the room.
    F rate = clampf(av * F(0.06f), F(0.8f), F(2.0f));
    if (st.off < lo || hi < st.off) rate = rate * F(1.5f);
    // (the speed that still stops on the goal at that acceleration)
    const F acc = F(2.5f);
    const F to = goal - st.off;
    F want_v = ee::sqrt(kTwo * acc * ee::abs(to));
    want_v = ee::min(want_v, rate);
    if (to < kZero) want_v = -want_v;
    const F dv = acc * c.dt;
    const F was_v = st.off_v;
    st.off_v = st.off_v + clampf(want_v - st.off_v, -dv, dv);
    const F next = st.off + st.off_v * c.dt;
    // (off the start: in from a grid slot wider than the room smoothly, as its goal has it, not at once)
    if (st.launch == 1) rl = ee::max(rl, st.off), rr = ee::max(rr, -st.off);
    st.off = clampf(next, -rr, rl);
    if (st.off != next) st.off_v = kZero;
    st.off_a = (st.off_v - was_v) / c.dt;
    // the car itself further out than the room here (it follows its offset a little behind): the offset pulled in by that
    if (st.launch != 1) {
        F nl, nr;
        room_ahead(path, i0, 8, nl, nr);
        const F keep = F(0.6f);
        const F over_l = e - (nl - keep), over_r = -e - (nr - keep);
        if (kZero < over_l && kZero < st.off) st.off = ee::max(kZero, st.off - over_l * c.dt * F(4.0f)), st.off_v = ee::min(st.off_v, kZero);
        if (kZero < over_r && st.off < kZero) st.off = ee::min(kZero, st.off + over_r * c.dt * F(4.0f)), st.off_v = ee::max(st.off_v, kZero);
    }
}

bool pace_drive(Car& c, PaceCar& st, const PaceShared& sh, std::span<const Car> cars, std::span<PaceCar> all) {
    st.driving = 0;
    Driver& d = c.ai;
    const PacePath& path = sh.path;
    const size_t ci = size_t(c.index);
    if (!path.ok() || ci >= sh.cars.size() || !sh.cars[ci]) return false;
    const PaceProfile& prof = *sh.cars[ci];
    // On a full grid's place (StartEntry::place) round a bend GT3's driver can take the car standing across its line for a lost
    // one; off the start it is not.
    if (sh.full_grid && st.launch != 0 && st.seen.empty() && c.laps <= 1 && (d.state == 1 || d.state == 2)) d.state = 0;
    // GT3's driver keeps the pit lane, the stop line, the recovery and the stop driver.
    if (d.state != 0 || d.line == 3 || d.line == 4 || c.driver_kind > 1 || d.stop != 0) {
        st.idx = -1, st.off = st.off_goal = kZero, st.pass_car = -1, st.pass_side = 0;
        st.left_pits = c.driver_kind == 4 ? u8(1) : u8(0), st.rejoin = 0;
        return false;
    }
    const size_t n = path.p.size();
    const F px = c.pos.x, py = c.pos.y;
    auto dist2 = [&](size_t i) { return sqr(path.p[i].x - px) + sqr(path.p[i].y - py); };
    if (st.idx < 0 || size_t(st.idx) >= n) {
        size_t best = 0;
        for (size_t i = 1; i < n; ++i)
            if (dist2(i) < dist2(best)) best = i;
        st.idx = s32(best);
    } else {
        size_t best = size_t(st.idx);
        for (s64 o = -4; o <= 16; ++o) {
            const size_t i = path.wrap(s64(st.idx) + o);
            if (dist2(i) < dist2(best)) best = i;
        }
        if (best + n / 2 < size_t(st.idx)) ++st.lap; // (past the path's start)
        st.idx = s32(best);
    }
    const size_t i0 = size_t(st.idx);
    // Mistakes (Easy and Normal, not in practice): each 200 m stretch of each lap, now and then, a slip in it, picked from
    // the car, the lap and the stretch (the same every time the race is run: replays): braking early and slow through the
    // corner, or running wide out of it.
    {
        const u8 lvl = ci < sh.level.size() ? sh.level[ci] : u8(3);
        const u32 rate = !st.seen.empty() ? 0u : lvl == 0 ? 120u : lvl == 1 ? 50u : 0u; // (in a thousand stretches)
        u32 h = u32(ci) * 0x9E3779B1u ^ (u32(st.lap) << 16) ^ (u32(i0 / 100) * 0x85EBCA77u);
        h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12, h *= 0x297A2D39u, h ^= h >> 15;
        st.slip = h % 1000u < rate ? u8(1 + ((h >> 20) & 1u)) : u8(0);
    }
    const PacePoint& p0 = path.p[i0];
    const F rx = px - p0.x, ry = py - p0.y;
    const F e = p0.tx * ry - p0.ty * rx; // left of the path positive
    st.lat_err = e;
    st.near = st.idx;
    // Far off the line: GT3's driver finds its way back. From the grid this one drives from further out: a full field's last
    // slots can be 14 m from the line, where GT3's driver crept at 3 km/h for 8 s.
    if ((st.launch != 0 && st.seen.empty() && c.laps <= 1 ? F(25.0f) : F(12.0f)) < ee::abs(e)) {
        st.idx = -1, st.off = st.off_goal = kZero, st.pass_car = -1, st.pass_side = 0;
        return false;
    }
    const F v = c.speed;
    const F av = ee::abs(v);
    // Just out of the pit lane, to one side of the line: that side held until the first braking zone after the exit (where
    // the plan first falls below 85% of the most it reached since the exit, within 2 km), from where the car is.
    if (st.left_pits) {
        st.left_pits = 0;
        if (F(1.5f) < ee::abs(e)) {
            const PaceProfile& pr = *sh.cars[ci];
            F top = pr.v[i0], dist = kZero;
            s32 end = -1;
            for (s32 k = 1; k < 4000 && dist < F(2000.0f); ++k) {
                const size_t j = path.wrap(s64(i0) + k);
                top = ee::max(top, pr.v[j]);
                if (pr.v[j] < top * F(0.85f)) {
                    end = s32(j);
                    break;
                }
                dist = dist + path.p[j].len;
            }
            if (0 <= end) st.rejoin = kZero < e ? s8(1) : s8(-1), st.rejoin_end = end, st.off = st.off_goal = e, st.off_v = kZero;
        }
    }
    if (st.rejoin != 0) {
        s64 dj = s64(st.rejoin_end) - s64(i0);
        if (dj < 0) dj += s64(n);
        if (s64(n) / 2 < dj) st.rejoin = 0; // (there)
    }
    // Off the start: the lane of its grid slot, until the first braking zone (where the plan first falls below 85 % of the most
    // it reached since here, within 2 km). On the line too it keeps its place when the line crosses the
    // road towards a car beside it. GT3R_PACE_LAUNCH=0: onto the line at once, to compare.
    if (st.launch == 2) {
        static const bool launch_on = !(std::getenv("GT3R_PACE_LAUNCH") && std::getenv("GT3R_PACE_LAUNCH")[0] == '0');
        st.launch = 0;
        if (launch_on && st.seen.empty() && st.rejoin == 0 && c.laps <= 1) {
            F top = prof.v[i0], dist = kZero;
            for (s32 k = 1; k < 4000 && dist < F(2000.0f); ++k) {
                const size_t j = path.wrap(s64(i0) + k);
                top = ee::max(top, prof.v[j]);
                if (prof.v[j] < top * F(0.85f)) {
                    st.launch_end = s32(j);
                    break;
                }
                dist = dist + path.p[j].len;
            }
            // (a slot out past the road's edge, a full grid's last ones: the lane along the edge over the next 80 m, at once)
            F rl, rr;
            room_ahead(path, i0, 40, rl, rr);
            if (0 <= st.launch_end) st.launch = 1, st.lane = st.off = st.off_goal = clampf(e, -rr, rl), st.off_v = kZero, st.launch_t = kZero, st.lane_at = F(-1.0f);
        }
    }
    if (st.launch == 1) {
        s64 dj = s64(st.launch_end) - s64(i0);
        if (dj < 0) dj += s64(n);
        if (s64(n) / 2 < dj) st.launch = 0; // (there)
    }
    if (sh.wall_guard && st.seen.empty()) {
        bool near = false;
        for (const Car& o : cars) {
            if (&o == &c) continue;
            const F dx = o.pos.x - c.pos.x, dy = o.pos.y - c.pos.y;
            if (dx * dx + dy * dy < F(900.0f)) near = true;
        }
        st.crowd = clampf(st.crowd + (near ? c.dt : -c.dt * F(0.5f)), kZero, kOne);
    }
    racecraft(c, st, sh, cars, all, i0, e, av);
    const F room = prof.room.empty() ? kZero : prof.room[i0] * st.crowd;
    const F aim = (prof.aim.empty() ? kZero : prof.aim[i0]) + room;
    // Off a wall coming up: traffic moves a car a metre or two off the way it drives alone, and that passes some walls with
    // little to spare. Where the car would come nearer than 2 m to a wall (or than it came alone) within the next 1.3 s, were
    // it to stay as far off that way as it is now, it steers for the offset that clears it.
    F guard = kZero, near_wall = kZero;
    if (kZero < st.crowd && F(10.0f) < av && prof.ran.size() == n) {
        const F by = e - prof.ran[i0] - room, horizon = av * F(1.3f);
        F need_l = kZero, need_r = kZero, dist = kZero;
        for (s32 k = 0; k < 60 && dist < horizon; ++k) {
            const size_t q = path.wrap(s64(i0) + k);
            const F nl = by - wall_slack(path, prof, st.crowd, q, true), nr = -by - wall_slack(path, prof, st.crowd, q, false);
            need_l = ee::max(need_l, nl), need_r = ee::max(need_r, nr);
            const F t = dist / av; // (what steering moves the car by in the time left)
            near_wall = ee::max(near_wall, ee::max(nl, nr) - F(0.4f) - F(1.5f) * t * t);
            dist = dist + path.p[q].len;
        }
        if (kZero < need_l && need_r <= kZero) guard = -need_l;
        else if (kZero < need_r && need_l <= kZero) guard = need_r;
    }
    F want_off = st.off + aim;
    if (guard < kZero) want_off = ee::min(want_off, e + guard);
    else if (kZero < guard) want_off = ee::max(want_off, e + guard);
    const F e_r = e - want_off; // the offset from the line the car is driving

    // The car's direction: its velocity's when moving, else its heading's.
    F fx = c.fwd.x, fy = c.fwd.y;
    const F vxy = ee::sqrt(c.vel.x * c.vel.x + c.vel.y * c.vel.y);
    if (F(2.0f) < vxy) fx = c.vel.x / vxy, fy = c.vel.y / vxy;
    const F psi = ee::atan2(p0.tx * fy - p0.ty * fx, p0.tx * fx + p0.ty * fy);

    // Steering: the curvature ahead (over the next 0.2 s), less the offset and heading error seen from a look-ahead L.
    const s32 ahead = 1 + ee::to_int(av * F(0.15f) * knob(3) * (prof.sharp == 1 ? F(0.3f) : prof.sharp == 2 ? F(0.6f) : kOne) / kStep);
    F kff = kZero;
    for (s32 k = 0; k <= ahead; ++k) kff = kff + path.p[path.wrap(s64(i0) + k)].kappa;
    kff = kff / ee::int_to_f(ahead + 1);
    kff = kff * clampf(kOne + kff * st.off, F(0.5f), F(2.0f)); // (a line beside the path: tighter on the inside)
    F look = av * F(0.9f) * knob(2);
    if (look < F(6.0f)) look = F(6.0f);
    // (and a slow integral of the offset: a corner taken a little inside or wide all the way round)
    st.e_i = clampf(st.e_i + e_r * c.dt, F(-3.0f), F(3.0f));
    // (far off the path, at the start from a grid slot off it or back from a slide: the offset the steering answers capped,
    // so the car joins the path at most about 12 degrees across it)
    const F e_lim = ee::max(F(1.0f), look * F(0.2f));
    const F e_s = clampf(e_r, -e_lim, e_lim);
    // (the offset changing: the line the car drives runs across the path at its rate over the car's speed)
    const F psi_r = psi - (F(5.0f) < av ? st.off_v / av : kZero);
    const F kdes = kff - (kTwo * e_s) / (look * look) - (kTwo * psi_r) / look;
    const F rdes = av * kdes;
    const F apeak = (tire_record(c.p, 0, c.w[0].surface).peak_slip + tire_record(c.p, 1, c.w[1].surface).peak_slip) * kHalf;
    const F cap = lat_at(prof.m, av);
    F aff = apeak * F(0.85f) * knob(1) * clampf(av * av * kdes / cap, F(-1.2f), F(1.2f));
    const F yerr = rdes - c.yaw_rate;
    const F ilim = apeak * F(0.5f);
    st.alpha_i = clampf(st.alpha_i + yerr * c.dt * F(0.5f) * knob(6), -ilim, ilim);
    F alpha = aff + st.alpha_i + yerr * d.yaw_gain * F(0.1f) * knob(0) * (prof.sharp ? kTwo : kOne);
    static std::atomic<bool> once{false}; // (practices run on several threads)
    if (std::getenv("GT3R_PACE_LOG") && !once.exchange(true)) {
        std::fprintf(stderr, "pace: yaw gain %.3f peak slip %.3f lat %.2f k %.5f brake %.2f\n", d.yaw_gain.host(), apeak.host(),
                     prof.m.lat.host(), prof.m.lat_k.host(), prof.m.brake.host());
    }
    const F want = ee::abs(alpha);
    const F amax = apeak * F(0.95f);
    alpha = clampf(alpha, -amax, amax);
    st.alpha = alpha;
    F target = alpha + (c.w[0].slip_dir + c.w[1].slip_dir) * kHalf;
    const F lock = F(0.785398f);
    target = clampf(target, -lock, lock);
    if (v < kZero) target = -target;
    d.steer = c.steer_cmd;
    ai_steer(c, target);

    // Speed: the plan a little ahead (the car's response), capped behind a slower car in the way.
    const s32 sa = ee::to_int(av * F(0.15f) * knob(5) / kStep);
    const size_t ia = path.wrap(s64(i0) + sa), ib = path.wrap(s64(ia) + 1);
    // Worn tyres: the plan was learned on fresh ones; corner speeds go as the square root of the grip left.
    F wear = (c.w[0].wear_grip + c.w[1].wear_grip + c.w[2].wear_grip + c.w[3].wear_grip) * F(0.25f);
    wear = clampf(wear, F(0.5f), kOne);
    const F wear_v = ee::sqrt(wear);
    // (passing beside the line: a little later on the brakes)
    const F atk = 0 <= st.pass_car && kOne < ee::abs(st.off) ? kOne + F(0.02f) : kOne;
    const F give = st.give ? F(0.97f) : kOne; // (letting a car by)
    // (with others about, the plan that leaves something off where the corners take all the road)
    const auto plan = [&](size_t j) {
        return prof.pack_v.empty() || !st.seen.empty() ? prof.v[j] : prof.v[j] + (prof.pack_v[j] - prof.v[j]) * st.crowd;
    };
    F vref = plan(ia) * sh.skill * atk * give;
    if (!prof.ease.empty() && prof.pack_v.empty() && st.seen.empty()) vref = vref * (kOne - prof.ease[ia] * st.crowd);
    if (vref < F(80.0f)) vref = vref * wear_v; // (not a straight's top speed)
    if (st.slip == 1 && vref < F(80.0f)) vref = vref * F(0.9f); // (a slip: braking early, slow through the corner)
    // (heading too near a wall and steering alone will not clear it in time, as above: off the throttle a little)
    if (kZero < near_wall) vref = ee::min(vref, prof.v[ia] * sh.skill * wear_v * (kOne - F(0.15f) * ee::min(near_wall, kOne)));
    // Onto a long straight (no braking zone in the next 400 m of the plan) with road to spare on the corner's outside (3 m and
    // more over the next 60 m): 10 % over the plan, running wide flat out rather than braking for the line (as a driver
    // would: nothing to set up for). Not while the plan is learned (it is learned on the line).
    if (prof.wide_exit == 1 || (prof.wide_exit == 2 && st.seen.empty())) {
        bool free = true;
        for (s32 k = 1; k < 200 && free; ++k) free = prof.v[ia] * F(0.97f) <= prof.v[path.wrap(s64(ia) + k)];
        if (free) {
            F room = F(99.0f);
            for (s32 k = 0; k < 30; ++k) {
                const PacePoint& q = path.p[path.wrap(s64(i0) + k)];
                if (F(0.002f) < ee::abs(q.kappa)) room = ee::min(room, q.kappa < kZero ? q.room_l : q.room_r);
            }
            if (F(3.0f) <= room) vref = vref * F(1.1f);
        }
    }
    // Beside the line: the corners ahead tighter on the inside; their speeds there, and braking down to them.
    if (F(0.3f) < ee::abs(st.off)) {
        const F dec = prof.m.brake * prof.brake_scale * wear * F(0.8f);
        F dist = kZero;
        for (s32 k = 0; k < 40; ++k) {
            const size_t j = path.wrap(s64(ia) + k);
            const F ko = path.p[j].kappa * st.off;
            if (kZero < ko) {
                const F vj = plan(j) * sh.skill * wear_v * ee::sqrt(clampf(kOne - ko, F(0.5f), kOne));
                const F allow = ee::sqrt(vj * vj + kTwo * dec * dist);
                if (allow < vref) vref = allow;
            }
            dist = dist + path.p[j].len;
        }
    }
    for (const Car& o : cars) {
        if (&o == &c || o.ghost || o.finished) continue;
        const F ox = o.pos.x - px, oy = o.pos.y - py;
        const F along = fx * ox + fy * oy;
        if (!(kZero < along) || F(35.0f) < along) continue;
        const F side = fx * oy - fy * ox;
        // (in the lane now, or coming into it within a second: its sideways speed towards this car's line)
        const F lat_v = o.vel.x * -p0.ty + o.vel.y * p0.tx; // (its own, across the path: left positive)
        const F closing = kZero < side ? -lat_v : lat_v;
        if (F(2.1f) + ee::max(kZero, ee::min(closing, F(2.0f))) < ee::abs(side)) continue;
        // (side by side, overlapping and clear of it sideways: the steering keeps them apart, not the throttle)
        if (along < F(4.6f) && F(1.95f) < ee::abs(side)) continue;
        const F gap = along - F(5.0f);
        const F vo = o.speed;
        // pulling out to pass it: no lift while the car will be clear of it sideways well before it could reach it
        if (s32(&o - cars.data()) == st.pass_car && F(2.1f) <= ee::abs(st.off_goal - (e + side))) {
            const F t_clear = (F(2.1f) - ee::abs(side)) / ee::max(ee::abs(st.off_v), F(0.5f));
            const F t_hit = (along - F(4.8f)) / ee::max(v - vo, F(0.1f));
            if (t_clear < t_hit * F(0.7f)) continue;
        }
        // (the gap it keeps: 4 m nose to tail, 1.2 m once held up for 10 s, less as it pulls out beside the car it is passing, so it can close up under braking)
        const F base = F(4.0f) - F(2.8f) * clampf(st.fr / F(10.0f), kZero, kOne);
        F hold = base;
        if (s32(&o - cars.data()) == st.pass_car) hold = hold - (base - F(0.2f)) * clampf(ee::abs(side) / F(1.6f), kZero, kOne);
        const F capv = vo + (gap - hold) * F(0.5f);
        if (capv < vref) vref = capv < kZero ? kZero : capv;
    }
    const F ev = vref - v;
    const F va = plan(ia) * sh.skill * wear_v, vb = plan(ib) * sh.skill * wear_v;
    F plan_dec = (va * va - vb * vb) / (kTwo * path.p[ia].len);
    if (plan_dec < kZero) plan_dec = kZero;
    const F dec_max = prof.m.brake * prof.brake_scale * wear * (kOne + prof.m.lat_k * v * v);
    F thr, brk = kZero;
    if (kOne < ev) thr = kOne;
    else if (F(-0.4f) < ev) thr = clampf(F(0.45f) + ev * F(0.55f), kZero, kOne);
    else {
        thr = kZero;
        brk = clampf(plan_dec / dec_max + (-ev - F(0.4f)) * F(0.35f), kZero, kOne);
    }
    // Asking the tyres for more than they have: ease off.
    if (amax < want && !(c.gear < 2)) thr = thr * clampf(kOne - (want / amax - kOne) * kTwo, kZero, kOne);
    d.throttle = thr; // (not GT3's event throttle cap: the level sets the pace)
    d.brake = brk;
    d.shift_lock = 0;
    st.driving = 1;

    // Practice: what this point saw. Over the limit: wide of the line on the corner's outside (or far off it either way),
    // the rear tyres past their peak (the car sliding), the fronts well past theirs (ploughing on), still too fast for the
    // plan while braking hard, a wall. The grip used: the most of the axles' slip angles over their peaks.
    if (!st.seen.empty() && i0 < st.seen.size()) {
        const F rpeak = (tire_record(c.p, 2, c.w[2].surface).peak_slip + tire_record(c.p, 3, c.w[3].surface).peak_slip) * kHalf;
        const F fs = (ee::abs(c.t[0].slip_angle) + ee::abs(c.t[1].slip_angle)) * kHalf / apeak;
        const F rs = (ee::abs(c.t[2].slip_angle) + ee::abs(c.t[3].slip_angle)) * kHalf / rpeak;
        const F outside = p0.kappa < kZero ? e : -e; // (left turn: the outside is right, e < 0)
        u8 f = 2;
        const bool w[6] = {F(1.0f) < outside && F(0.004f) < ee::abs(p0.kappa), F(2.0f) < ee::abs(e),
                           F(1.25f) < rs && F(15.0f) < av, F(1.5f) < fs && F(15.0f) < av,
                           c.feedback != 0 && c.hit_kind == 0, F(3.0f) < -ev && F(0.9f) < brk};
        for (size_t k = 0; k < 6; ++k)
            if (w[k]) f |= 1, st.why[k]++;
        st.seen[i0] |= f;
        const F u = fs < rs ? rs : fs;
        if (st.used[i0] < u) st.used[i0] = u;
        if (!st.ran.empty()) st.ran[i0] = e;
        if (!st.hit.empty()) {
            // A kerb struck the car (1 on its left, -1 on its right): far more speed lost in the step than its brakes can
            // take off. Or wheels of one side off the road (2, -2).
            const auto on = [&](int w, bool kerb) {
                const u8 m = u8(c.w[size_t(w)].surface);
                return kerb ? m == 1 : !(m == 0 || m == 1 || m == 7 || m == 8 || m == 9);
            };
            const bool kl = on(0, true) || on(2, true), kr = on(1, true) || on(3, true);
            const bool gl = on(0, false) || on(2, false), gr = on(1, false) || on(3, false);
            if (kl != kr && dec_max * c.dt * F(2.5f) + F(0.3f) < st.last_v - v) st.hit[i0] = kl ? 1 : -1;
            else if (gl != gr && st.hit[i0] == 0) st.hit[i0] = gl ? 2 : -2;
            st.last_v = v;
        }
    }
    return true;
}

void pace_wall_room(const PacePath& path, PaceProfile& prof) {
    const size_t n = path.p.size();
    if (prof.ran.size() != n) return;
    // Alone a car takes a corner's inside wall as near as the lap time likes; in a race it is easily half a metre off that.
    // So it leaves 2.4 m (from its centre) where the other side has the room: from 0.6 s before the place to 8 m past it,
    // eased in and out over 24 m.
    const F keep = F(2.4f);
    std::vector<F> out(n), in(n);
    for (size_t i = 0; i < n; ++i) {
        const F l = path.p[i].wall_l - prof.ran[i], r = path.p[i].wall_r + prof.ran[i];
        const bool left = l < r;
        F by = keep - (left ? l : r);
        const F most = (left ? r : l) - keep; // (between two walls: no nearer the other)
        if (most < by) by = most;
        if (!(kZero < by)) continue;
        if (F(1.0f) < by) by = F(1.0f);
        const s64 before = 2 + ee::to_int(prof.v[i] * F(0.6f) / kStep), after = 4;
        for (s64 k = -before - 12; k <= after + 12; ++k) {
            const s64 past = k < -before ? -before - k : after < k ? k - after : 0;
            const F w = by * (kOne - ee::int_to_f(s32(past)) / F(12.0f));
            F& o = (left ? in : out)[path.wrap(s64(i) + k)];
            if (o < w) o = w;
        }
    }
    prof.room.assign(n, kZero);
    for (size_t i = 0; i < n; ++i) prof.room[i] = out[i] - in[i];
}

void pace_keep_off(const PacePath& path, PaceProfile& prof, PaceCar& st) {
    const size_t n = path.p.size();
    if (prof.aim.empty() || st.hit.size() != n) return;
    // Where a kerb struck the car, or its wheels left the road, the car steers further from it: over the 0.5 s before (its
    // steering's answer) and 12 m after, tapering over 16 m each side.
    std::vector<F> out(n), in(n);
    for (size_t i = 0; i < n; ++i) {
        if (st.hit[i] == 0) continue;
        const bool left = 0 < st.hit[i], blow = st.hit[i] == 1 || st.hit[i] == -1;
        const F by = blow ? F(0.4f) : F(0.2f);
        const s64 before = 2 + ee::to_int(prof.v[i] * F(0.5f) / kStep), after = 6;
        for (s64 k = -before - 8; k <= after + 8; ++k) {
            const s64 past = k < -before ? -before - k : after < k ? k - after : 0;
            const F w = by * (kOne - ee::int_to_f(s32(past)) * F(0.125f));
            F& o = (left ? in : out)[path.wrap(s64(i) + k)];
            if (o < w) o = w;
        }
    }
    for (size_t i = 0; i < n; ++i) prof.aim[i] = clampf(prof.aim[i] + out[i] - in[i], F(-1.6f), F(1.6f));
    std::fill(st.hit.begin(), st.hit.end(), s8(0));
}

int pace_learn(const PacePath& path, PaceProfile& prof, PaceCar& st, F top) {
    const size_t n = path.p.size();
    if (st.seen.size() != n) return 0;
    std::vector<F> mult(n, kOne);
    int over = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!(st.seen[i] & 1)) continue;
        ++over;
        // down 4 % here, tapering over the 40 m before it (where the car came in too fast)
        for (s64 k = 0; k <= 20; ++k) {
            const size_t j = path.wrap(s64(i) - k);
            const F cut = kOne - F(0.04f) * (kOne - ee::int_to_f(s32(k)) * F(0.04f));
            if (cut < mult[j]) mult[j] = cut;
        }
    }
    for (size_t i = 0; i < n; ++i) {
        if (mult[i] < kOne) continue;
        // grip to spare around here (and every point near it driven): up
        F most = kZero;
        bool all = true;
        for (s64 k = -5; k <= 5; ++k) {
            const size_t j = path.wrap(s64(i) + k);
            if (!(st.seen[j] & 2)) all = false;
            if (most < st.used[j]) most = st.used[j];
            if (st.seen[j] & 1) all = false;
        }
        if (!all) continue;
        if (most < F(0.75f)) mult[i] = F(1.025f);
        else if (most < F(0.92f)) mult[i] = F(1.008f);
    }
    for (size_t i = 0; i < n; ++i) prof.scale[i] = clampf(prof.scale[i] * mult[i], F(0.55f), F(1.6f));
    pace_keep_off(path, prof, st);
    std::fill(st.seen.begin(), st.seen.end(), u8(0));
    std::fill(st.used.begin(), st.used.end(), kZero);
    pace_speeds(path, prof, top);
    return over;
}

} // namespace gt3r::sim::exact
