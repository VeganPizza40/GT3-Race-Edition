// The Pace AI (pace_ai.h).

#include "sim/exact/pace_ai.h"

#include "base/ee_math.h"
#include "sim/exact/build_math.h"
#include "sim/exact/tick.h"

#include <algorithm>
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
    static std::array<float, 12> k = [] {
        std::array<float, 12> a;
        a.fill(1.0f);
        if (const char* e = std::getenv("GT3R_PACE")) {
            int j = 0;
            for (const char* p = e; *p && j < 12; ++j) {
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

} // namespace

PacePath pace_path(const AiCourse& k, const std::vector<std::vector<course::Vec3>>& walls, F clear) {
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
    const size_t m = xs.size();
    if (m < 32) return out;
    // Off the walls: each point's nearest wall on either side (within 12 m), and the shift that leaves `clear` to it.
    {
        struct Seg {
            F ax, ay, bx, by;
        };
        std::vector<Seg> segs;
        for (const std::vector<course::Vec3>& line : walls)
            for (size_t k = 0; k + 1 < line.size(); ++k)
                segs.push_back({F(line[k].x), -F(line[k].z), F(line[k + 1].x), -F(line[k + 1].z)});
        const F cell = F(16.0f);
        std::map<std::pair<s32, s32>, std::vector<u32>> grid;
        for (u32 si = 0; si < u32(segs.size()); ++si) {
            const Seg& g = segs[si];
            const F lx = ee::min(g.ax, g.bx), hx = ee::max(g.ax, g.bx), ly = ee::min(g.ay, g.by), hy = ee::max(g.ay, g.by);
            if (F(64.0f) < hx - lx || F(64.0f) < hy - ly) continue; // (a long straight wall: rare; its ends are near anyway)
            for (s32 gx = ee::to_int(lx / cell) - 1; gx <= ee::to_int(hx / cell) + 1; ++gx)
                for (s32 gy = ee::to_int(ly / cell) - 1; gy <= ee::to_int(hy / cell) + 1; ++gy) grid[{gx, gy}].push_back(si);
        }
        std::vector<F> shift(m);
        for (size_t i = 0; i < m; ++i) {
            const size_t j = (i + 1) % m, h = (i + m - 1) % m;
            F tx = xs[j] - xs[h], ty = ys[j] - ys[h];
            const F tl = ee::sqrt(tx * tx + ty * ty);
            tx = tx / tl, ty = ty / tl;
            F left = F(12.0f), right = F(12.0f);
            const auto it = grid.find({ee::to_int(xs[i] / cell), ee::to_int(ys[i] / cell)});
            if (it == grid.end()) continue;
            for (u32 si : it->second) {
                const Seg& g = segs[si];
                const F dx = g.bx - g.ax, dy = g.by - g.ay;
                const F l2 = dx * dx + dy * dy;
                F u = l2 == kZero ? kZero : ((xs[i] - g.ax) * dx + (ys[i] - g.ay) * dy) / l2;
                u = clampf(u, kZero, kOne);
                const F qx = g.ax + dx * u - xs[i], qy = g.ay + dy * u - ys[i];
                const F d = ee::sqrt(qx * qx + qy * qy);
                const F side = tx * qy - ty * qx; // > 0: the wall is on the left
                if (kZero < side) left = ee::min(left, d);
                else right = ee::min(right, d);
            }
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

bool pace_drive(Car& c, PaceCar& st, const PaceShared& sh, std::span<const Car> cars) {
    st.driving = 0;
    Driver& d = c.ai;
    const PacePath& path = sh.path;
    const size_t ci = size_t(c.index);
    if (!path.ok() || ci >= sh.cars.size() || !sh.cars[ci]) return false;
    const PaceProfile& prof = *sh.cars[ci];
    // GT3's driver keeps the pit lane, the stop line, the recovery and the stop driver.
    if (d.state != 0 || d.line == 3 || d.line == 4 || c.driver_kind > 1 || d.stop != 0) {
        st.idx = -1;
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
        st.idx = s32(best);
    }
    const size_t i0 = size_t(st.idx);
    const PacePoint& p0 = path.p[i0];
    const F rx = px - p0.x, ry = py - p0.y;
    const F e = p0.tx * ry - p0.ty * rx; // left of the path positive
    st.lat_err = e;
    if (F(12.0f) < ee::abs(e)) { // far off the line: GT3's driver finds its way back
        st.idx = -1;
        return false;
    }

    const F v = c.speed;
    const F av = ee::abs(v);
    // The car's direction: its velocity's when moving, else its heading's.
    F fx = c.fwd.x, fy = c.fwd.y;
    const F vxy = ee::sqrt(c.vel.x * c.vel.x + c.vel.y * c.vel.y);
    if (F(2.0f) < vxy) fx = c.vel.x / vxy, fy = c.vel.y / vxy;
    const F psi = ee::atan2(p0.tx * fy - p0.ty * fx, p0.tx * fx + p0.ty * fy);

    // Steering: the curvature ahead (over the next 0.2 s), less the offset and heading error seen from a look-ahead L.
    const s32 ahead = 1 + ee::to_int(av * F(0.15f) * knob(3) / kStep);
    F kff = kZero;
    for (s32 k = 0; k <= ahead; ++k) kff = kff + path.p[path.wrap(s64(i0) + k)].kappa;
    kff = kff / ee::int_to_f(ahead + 1);
    F look = av * F(0.9f) * knob(2);
    if (look < F(6.0f)) look = F(6.0f);
    // (and a slow integral of the offset: a corner taken a little inside or wide all the way round)
    st.e_i = clampf(st.e_i + e * c.dt, F(-3.0f), F(3.0f));
    const F kdes = kff - (kTwo * e) / (look * look) - (kTwo * psi) / look - st.e_i * F(0.0f) * knob(10);
    const F rdes = av * kdes;
    const F apeak = (tire_record(c.p, 0, c.w[0].surface).peak_slip + tire_record(c.p, 1, c.w[1].surface).peak_slip) * kHalf;
    const F cap = lat_at(prof.m, av);
    F aff = apeak * F(0.85f) * knob(1) * clampf(av * av * kdes / cap, F(-1.2f), F(1.2f));
    const F yerr = rdes - c.yaw_rate;
    const F ilim = apeak * F(0.5f);
    st.alpha_i = clampf(st.alpha_i + yerr * c.dt * F(0.5f) * knob(6), -ilim, ilim);
    F alpha = aff + st.alpha_i + yerr * d.yaw_gain * F(0.1f) * knob(0);
    static bool once = false;
    if (!once && std::getenv("GT3R_PACE_LOG")) {
        once = true;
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
    F vref = prof.v[ia] * sh.skill;
    if (vref < F(80.0f)) vref = vref * wear_v; // (not a straight's top speed)
    for (const Car& o : cars) {
        if (&o == &c || o.ghost || o.finished) continue;
        const F ox = o.pos.x - px, oy = o.pos.y - py;
        const F along = fx * ox + fy * oy;
        if (!(kZero < along) || F(35.0f) < along) continue;
        const F side = fx * oy - fy * ox;
        if (F(2.1f) < ee::abs(side)) continue;
        const F gap = along - F(5.0f);
        const F vo = o.speed;
        const F capv = vo + (gap - F(4.0f)) * F(0.5f);
        if (capv < vref) vref = capv < kZero ? kZero : capv;
    }
    const F ev = vref - v;
    const F va = prof.v[ia] * sh.skill * wear_v, vb = prof.v[ib] * sh.skill * wear_v;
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
    d.throttle = knob(9) < F(0.5f) ? thr * d.throttle_scale : thr; // (GT3's event throttle cap: not the Pace AI's; its skill sets its pace)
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
        const bool w[6] = {F(1.0f) * knob(7) < outside && F(0.004f) < ee::abs(p0.kappa), F(2.0f) < ee::abs(e),
                           F(1.25f) * knob(8) < rs && F(15.0f) < av, F(1.5f) * knob(8) < fs && F(15.0f) < av,
                           c.feedback != 0 && c.hit_kind == 0, F(3.0f) < -ev && F(0.9f) < brk};
        for (size_t k = 0; k < 6; ++k)
            if (w[k]) f |= 1, st.why[k]++;
        st.seen[i0] |= f;
        const F u = fs < rs ? rs : fs;
        if (st.used[i0] < u) st.used[i0] = u;
    }
    return true;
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
    std::fill(st.seen.begin(), st.seen.end(), u8(0));
    std::fill(st.used.begin(), st.used.end(), kZero);
    pace_speeds(path, prof, top);
    return over;
}

} // namespace gt3r::sim::exact
