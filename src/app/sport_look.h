#pragma once

// Gran Turismo 3: Sport's look, shared by its home menu (screen_sport_home.cpp) and the pages drawn in its style (Quick
// race's custom race): the colours, the 1920x1080 design space, GT3's slanted type, anti-aliased shapes and the torn red
// shard that marks what is selected. Built from the home menu mockup approved 2026-12-09.

#include "app/ui.h"
#include "app/ui_font.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace gt3r {
class App;

namespace sport {

// --- look --------------------------------------------------------------------------------------
constexpr Color kBlue{31, 111, 208}; // (player 2 of two on one screen)
constexpr Color kRed{220, 58, 18}, kRedHi{255, 86, 38}, kRedDeep{138, 32, 6};
constexpr Color kAmber{244, 168, 28}, kCream{243, 233, 204}, kInk{244, 241, 238};
constexpr Color kDim{190, 186, 182}, kFaint{130, 126, 122}, kDisc{154, 154, 150};
constexpr Color kGlass{18, 14, 15, 148}, kLine{255, 255, 255, 23};
constexpr float kDesignW = 1920, kDesignH = 1080;
constexpr float kOblique = -0.21f; // GT3's slanted type

// `c` faded by `a` (0..1): its own alpha times a.
inline Color with_alpha(Color c, float a) { return {c.r, c.g, c.b, u8(std::lround(float(c.a) * std::clamp(a, 0.0f, 1.0f)))}; }
inline Color mix(Color a, Color b, float t) {
    auto m = [t](u8 x, u8 y) { return u8(std::lround(float(x) + (float(y) - float(x)) * t)); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}
inline SDL_FColor fcol(Color c) { return {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f}; }

// The design space in the window.
struct View {
    float k = 1, ox = 0, oy = 0, w = kDesignW, h = kDesignH; // w, h: the window in design units
    float x(float v) const { return ox + v * k; }
    float y(float v) const { return oy + v * k; }
    float s(float v) const { return v * k; }
};

// --- motion ------------------------------------------------------------------------------------
// A damped spring: low damping overshoots, like the mockup's cubic-bezier(.3, 1.75, .45, 1).
struct Spring {
    float x = 0, v = 0, to = 0;
    void step(float dt, float k, float c) {
        const float a = k * (to - x) - c * v;
        v += a * dt;
        x += v * dt;
    }
    void snap() { x = to, v = 0; }
};

// mulberry32, as the mockup's: the same item gets the same shape every time.
struct Rng {
    u32 a;
    float next() {
        a += 0x6D2B79F5u;
        u32 t = (a ^ (a >> 15)) * (1u | a);
        t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
        return float(t ^ (t >> 14)) / 4294967296.0f;
    }
    float j(float amp) { return (next() * 2 - 1) * amp; }
};

constexpr int kPts = 9;
using Poly = std::array<SDL_FPoint, kPts>; // in percent of the shard's box
// Torn shapes, clockwise from the top left, all with kPts points so any morphs into any other.
constexpr float kShapes[6][kPts][2] = {
    {{0, 14}, {30, 4}, {70, 0}, {100, 6}, {94, 46}, {100, 96}, {58, 88}, {2, 100}, {5, 52}},      // torn banner
    {{0, 0}, {40, 8}, {80, 0}, {90, 18}, {104, 50}, {86, 100}, {45, 90}, {0, 100}, {9, 48}},      // arrow
    {{2, 22}, {36, 0}, {50, 40}, {64, 0}, {100, 14}, {97, 100}, {60, 92}, {0, 96}, {7, 60}},      // bitten top
    {{14, 0}, {52, 8}, {100, 0}, {95, 42}, {86, 100}, {48, 90}, {0, 100}, {4, 62}, {9, 30}},      // hard lean
    {{0, 6}, {50, 0}, {100, 12}, {100, 64}, {92, 100}, {70, 74}, {46, 100}, {22, 76}, {0, 96}},   // zigzag bottom
    {{6, 30}, {26, 2}, {60, 10}, {100, 0}, {90, 36}, {100, 72}, {70, 100}, {20, 90}, {0, 70}},    // burst
};
inline float clampp(float v) { return std::clamp(v, -4.0f, 104.0f); }
inline Poly shard_shape(u32 seed) {
    Rng r{seed};
    const auto& t = kShapes[std::min(5, int(r.next() * 6))];
    const bool flip = r.next() < 0.3f;
    Poly p;
    for (int i = 0; i < kPts; ++i) p[size_t(i)] = {clampp(t[i][0] + r.j(7)), clampp((flip ? 100 - t[i][1] : t[i][1]) + r.j(9))};
    return p;
}
inline std::array<SDL_FPoint, 4> sliver_shape(u32 seed) {
    Rng r{seed * 7 + 3};
    return {{{clampp(r.j(2)), clampp(68 + r.j(18))}, {100, clampp(4 + r.j(8))}, {clampp(96 + r.j(3)), clampp(30 + r.j(12))},
             {clampp(1 + r.j(2)), 100}}};
}
inline std::array<SDL_FPoint, 4> pink_shape(u32 seed) {
    Rng r{seed * 13 + 5};
    return {{{clampp(8 + r.j(6)), clampp(20 + r.j(10))}, {clampp(100 + r.j(3)), clampp(r.j(10))},
             {clampp(90 + r.j(6)), clampp(100 + r.j(4))}, {clampp(r.j(4)), clampp(90 + r.j(8))}}};
}

// --- drawing -----------------------------------------------------------------------------------
// One output pixel in render units, this frame (ui_font::pixels_per_unit): the width of the shapes' soft edges.
inline float g_pixel = 1;
// The home menu tab lit in the top bar behind a page (0 Race, 1 Championship, 2 Time Trial), set by the page drawing.
inline int g_tab = 0;

// A filled polygon (star-shaped about its centroid), a colour per corner, anti-aliased: SDL_RenderGeometry
// has none, so the edge gets a fringe one pixel wide, from the colour at its inside to clear at its outside,
// centred on the true edge.
inline void fan(SDL_Renderer* r, const SDL_FPoint* p, int n, const Color* cols) {
    if (n < 3) return;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    SDL_FPoint c{0, 0};
    float cr = 0, cg = 0, cb = 0, ca = 0, area = 0;
    for (int i = 0; i < n; ++i) {
        c.x += p[i].x / float(n), c.y += p[i].y / float(n);
        const SDL_FColor f = fcol(cols[i]);
        cr += f.r / float(n), cg += f.g / float(n), cb += f.b / float(n), ca += f.a / float(n);
        const SDL_FPoint& q = p[(i + 1) % n];
        area += p[i].x * q.y - q.x * p[i].y;
    }
    const float out = area >= 0 ? 1.0f : -1.0f;
    // Each edge's outward normal; each corner's offset (a mitre, at most 3 pixels).
    std::vector<SDL_FPoint> en(static_cast<size_t>(n)), inner(static_cast<size_t>(n)), outer(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const SDL_FPoint& a = p[i];
        const SDL_FPoint& b = p[(i + 1) % n];
        const float dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy);
        en[size_t(i)] = len > 1e-6f ? SDL_FPoint{out * dy / len, -out * dx / len} : SDL_FPoint{0, 0};
    }
    const float half = g_pixel * 0.5f;
    for (int i = 0; i < n; ++i) {
        const SDL_FPoint a = en[size_t((i + n - 1) % n)], b = en[size_t(i)];
        SDL_FPoint m{a.x + b.x, a.y + b.y};
        const float ml = std::hypot(m.x, m.y);
        if (ml < 1e-4f) m = b;
        else m.x /= ml, m.y /= ml;
        const float cosv = std::max(m.x * b.x + m.y * b.y, 1.0f / 3);
        const float d = half / cosv;
        inner[size_t(i)] = {p[i].x - m.x * d, p[i].y - m.y * d};
        outer[size_t(i)] = {p[i].x + m.x * d, p[i].y + m.y * d};
    }
    v.push_back({c, {cr, cg, cb, ca}, {0, 0}});
    for (int i = 0; i < n; ++i) v.push_back({inner[size_t(i)], fcol(cols[i]), {0, 0}});
    for (int i = 0; i < n; ++i) {
        SDL_FColor f = fcol(cols[i]);
        f.a = 0;
        v.push_back({outer[size_t(i)], f, {0, 0}});
    }
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        idx.insert(idx.end(), {0, 1 + i, 1 + j});                             // the core
        idx.insert(idx.end(), {1 + i, 1 + n + i, 1 + n + j, 1 + i, 1 + n + j, 1 + j}); // its fringe
    }
    SDL_RenderGeometry(r, nullptr, v.data(), int(v.size()), idx.data(), int(idx.size()));
}

// `rgba` (w x h) shrunk to dw x dh by area averaging (premultiplied, so edges do not darken): a texture drawn at
// that size then has no stair-steps, as one sampled bilinearly from three times its size does.
inline std::vector<u8> shrink(const u8* rgba, int w, int h, int dw, int dh) {
    std::vector<float> acc(size_t(dw * dh * 4), 0.0f);
    const float sx = float(w) / float(dw), sy = float(h) / float(dh);
    for (int y = 0; y < dh; ++y) {
        const float y0 = float(y) * sy, y1 = y0 + sy;
        for (int x = 0; x < dw; ++x) {
            const float x0 = float(x) * sx, x1 = x0 + sx;
            float sum[4] = {0, 0, 0, 0}, wsum = 0;
            for (int yy = int(y0); yy < std::min(h, int(std::ceil(y1))); ++yy) {
                const float wy = std::min(y1, float(yy + 1)) - std::max(y0, float(yy));
                for (int xx = int(x0); xx < std::min(w, int(std::ceil(x1))); ++xx) {
                    const float wgt = wy * (std::min(x1, float(xx + 1)) - std::max(x0, float(xx)));
                    const u8* q = rgba + (size_t(yy) * size_t(w) + size_t(xx)) * 4;
                    const float a = float(q[3]) / 255;
                    sum[0] += wgt * q[0] * a, sum[1] += wgt * q[1] * a, sum[2] += wgt * q[2] * a, sum[3] += wgt * a;
                    wsum += wgt;
                }
            }
            float* o = &acc[(size_t(y) * size_t(dw) + size_t(x)) * 4];
            if (wsum > 0) for (int k = 0; k < 4; ++k) o[k] = sum[k] / wsum;
        }
    }
    std::vector<u8> outp(acc.size());
    for (size_t i = 0; i < acc.size(); i += 4) {
        const float a = acc[i + 3];
        for (int k = 0; k < 3; ++k) outp[i + size_t(k)] = u8(std::clamp(a > 0 ? acc[i + size_t(k)] / a : 0.0f, 0.0f, 255.0f));
        outp[i + 3] = u8(std::clamp(a * 255 + 0.5f, 0.0f, 255.0f));
    }
    return outp;
}

// A picture kept at the size it is drawn, in output pixels: made again when that changes (window size).
struct SizedTexture {
    std::vector<u8> rgba; // the full-size source
    int w = 0, h = 0;
    SDL_Texture* tex = nullptr;
    int tw = 0, th = 0;
    ~SizedTexture() { if (tex) SDL_DestroyTexture(tex); }
    SDL_Texture* at(SDL_Renderer* r, float wpx, float hpx) {
        if (rgba.empty()) return nullptr;
        const int dw = std::clamp(int(std::lround(wpx)), 1, w), dh = std::clamp(int(std::lround(hpx)), 1, h);
        if (tex && dw == tw && dh == th) return tex;
        if (tex) SDL_DestroyTexture(tex);
        const std::vector<u8> px = dw == w && dh == h ? rgba : shrink(rgba.data(), w, h, dw, dh);
        tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, dw, dh);
        if (tex) {
            SDL_UpdateTexture(tex, nullptr, px.data(), dw * 4);
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
        }
        tw = dw, th = dh;
        return tex;
    }
};

inline void poly(SDL_Renderer* r, const std::vector<SDL_FPoint>& p, Color c) {
    std::vector<Color> cols(p.size(), c);
    fan(r, p.data(), int(p.size()), cols.data());
}
// A quad with a colour per corner (top left, top right, bottom right, bottom left).
inline void quad(SDL_Renderer* r, float x, float y, float w, float h, Color tl, Color tr, Color br, Color bl) {
    const SDL_FPoint p[4] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
    const Color c[4] = {tl, tr, br, bl};
    fan(r, p, 4, c);
}

// Text in GT3's style: slanted, with a hard shadow and a dark outline; `scale` grows it from its left
// end, `rot` (degrees) turns it about its start.
struct Style {
    FontFace face = FontFace::Heavy; // Barlow Condensed ExtraBold Italic: already slanted and heavy
    float em = 20;
    Color color = kInk;
    bool oblique = true, outline = false, shadow = true, heavy = true; // (no outline: the mockup's is under the fill, hidden)
    float scale = 1, rot = 0;
};
inline float text_w(const Style& st, std::string_view s) { return ui_font::width(st.face, st.em, s) * st.scale; }
inline void label(Ui& ui, float x, float baseline, std::string_view s, const Style& st) {
    const float rad = st.rot * 3.14159265f / 180;
    const float cs = std::cos(rad) * st.scale, sn = std::sin(rad) * st.scale;
    const bool own_italic = st.face == FontFace::Heavy; // (no synthetic slant or weight on top)
    const float sk = st.oblique && !own_italic ? kOblique : 0;
    // [cos -sin; sin cos] * scale * [1 sk; 0 1]
    TextTransform t{cs, cs * sk - sn, sn, sn * sk + cs, x, baseline};
    const float u = st.em / 26; // outline and shadow sizes follow the type
    const Color ink{0, 0, 0, u8(std::min<int>(st.color.a, 220))};
    if (st.shadow) ui.text_face(st.face, st.em, x + 2.4f * u, baseline + 2.4f * u, s, ink, &t);
    if (st.outline)
        for (int i = 0; i < 8; ++i) {
            const float a = float(i) * 3.14159265f / 4;
            TextTransform o = t;
            ui.text_face(st.face, st.em, x + std::cos(a) * 1.3f * u, baseline + std::sin(a) * 1.3f * u, s, ink, &o);
        }
    ui.text_face(st.face, st.em, x, baseline, s, st.color, &t);
    if (st.heavy && !own_italic) ui.text_face(st.face, st.em, x + 0.55f * u, baseline, s, st.color, &t);
}
inline Style plain(FontFace f, float em, Color c) {
    Style s;
    s.face = f, s.em = em, s.color = c, s.oblique = false, s.outline = false, s.shadow = false, s.heavy = false;
    return s;
}

// --- the shard ---------------------------------------------------------------------------------
struct Shard {
    Spring x, y, w, h, rot;
    std::array<Spring, kPts * 2> pts; // the shape, percent
    std::array<Spring, 8> sliver, pink;
    float kick = 1; // seconds since it last moved (the squash plays for 0.5 s)
    bool placed = false;
    struct Ghost {
        std::vector<SDL_FPoint> p;
        float age = 0, dx = 0;
    };
    std::vector<Ghost> ghosts;
    std::vector<SDL_FPoint> last; // the red shape as last drawn (window units)
    // Its colours: GT3: Sport's red, or (the race menu's pages) the yellow of GT3's race menu buttons.
    Color hi = kRedHi, mid = kRed, deep = kRedDeep, back{255, 180, 138};
    void yellow() { hi = {255, 226, 96}, mid = {255, 204, 0}, deep = {214, 150, 0}, back = {255, 246, 200}; }

    // To a box (design units) with `seed`'s shape; `rot` in degrees.
    void to(float bx, float by, float bw, float bh, float r, u32 seed, bool animate) {
        if (animate && placed && !last.empty()) ghosts.push_back({last, 0, bx < x.to ? 24.0f : -24.0f});
        x.to = bx, y.to = by, w.to = bw, h.to = bh, rot.to = r;
        const Poly s = shard_shape(seed);
        for (int i = 0; i < kPts; ++i) pts[size_t(i * 2)].to = s[size_t(i)].x, pts[size_t(i * 2 + 1)].to = s[size_t(i)].y;
        const auto sl = sliver_shape(seed), pk = pink_shape(seed);
        for (int i = 0; i < 4; ++i) {
            sliver[size_t(i * 2)].to = sl[size_t(i)].x, sliver[size_t(i * 2 + 1)].to = sl[size_t(i)].y;
            pink[size_t(i * 2)].to = pk[size_t(i)].x, pink[size_t(i * 2 + 1)].to = pk[size_t(i)].y;
        }
        if (!animate || !placed) {
            for (Spring* sp : {&x, &y, &w, &h, &rot}) sp->snap();
            for (auto& p : pts) p.snap();
            for (auto& p : sliver) p.snap();
            for (auto& p : pink) p.snap();
            kick = 1;
        } else {
            kick = 0;
        }
        placed = true;
    }
    void step(float dt) {
        // Box: springy, overshoots; the shape a little softer; the sliver and pink layer trail.
        for (Spring* sp : {&x, &y}) sp->step(dt, 210, 15);
        for (Spring* sp : {&w, &h}) sp->step(dt, 190, 16);
        rot.step(dt, 230, 12);
        for (auto& p : pts) p.step(dt, 180, 14);
        for (auto& p : pink) p.step(dt, 140, 13);
        for (auto& p : sliver) p.step(dt, 120, 11);
        kick += dt;
        for (auto& g : ghosts) g.age += dt;
        std::erase_if(ghosts, [](const Ghost& g) { return g.age > 0.38f; });
    }
    // The squash on landing: scale x, scale y, skew (degrees) and a flash, over 0.5 s.
    void squash(float& sx, float& sy, float& skew, float& flash) const {
        struct K { float t, sx, sy, sk; };
        static constexpr K keys[] = {{0, 0.82f, 1.3f, -16}, {0.3f, 1.12f, 0.86f, 7}, {0.62f, 0.97f, 1.05f, -2}, {1, 1, 1, 0}};
        const float p = std::clamp(kick / 0.5f, 0.0f, 1.0f);
        int i = 0;
        while (i < 2 && p > keys[i + 1].t) ++i;
        const float f = std::clamp((p - keys[i].t) / (keys[i + 1].t - keys[i].t), 0.0f, 1.0f);
        const float e = f * f * (3 - 2 * f);
        sx = keys[i].sx + (keys[i + 1].sx - keys[i].sx) * e;
        sy = keys[i].sy + (keys[i + 1].sy - keys[i].sy) * e;
        skew = keys[i].sk + (keys[i + 1].sk - keys[i].sk) * e;
        flash = p < 0.3f ? p / 0.3f : std::max(0.0f, 1 - (p - 0.3f) / 0.4f);
    }
    void draw(SDL_Renderer* r, const View& v, float alpha) {
        if (!placed) return;
        float sx, sy, skew, flash;
        squash(sx, sy, skew, flash);
        const float bx = v.x(x.x), by = v.y(y.x), bw = v.s(std::max(1.0f, w.x)), bh = v.s(std::max(1.0f, h.x));
        const float cx = bx + bw / 2, cy = by + bh / 2;
        const float rad = rot.x * 3.14159265f / 180, cs = std::cos(rad), sn = std::sin(rad), tk = std::tan(skew * 3.14159265f / 180);
        auto place = [&](float px, float py, float ox = 0, float oy = 0) -> SDL_FPoint { // percent of the box -> window
            float lx = (bx + bw * px / 100 + ox - cx) * sx, ly = (by + bh * py / 100 + oy - cy) * sy;
            lx += ly * tk;
            return {cx + lx * cs - ly * sn, cy + lx * sn + ly * cs};
        };
        // Ghosts: the old shape fading and sliding away, squashed flat.
        for (const Ghost& g : ghosts) {
            const float t = g.age / 0.38f;
            std::vector<SDL_FPoint> p = g.p;
            float gy = 0;
            for (auto& q : p) gy += q.y / float(p.size());
            for (auto& q : p) q.x += g.dx * v.k * t, q.y = gy + (q.y - gy) * (1 - 0.4f * t);
            poly(r, p, with_alpha(mid, 0.55f * (1 - t) * alpha));
        }
        // Pink layer behind, offset up and right.
        std::vector<SDL_FPoint> pk;
        for (int i = 0; i < 4; ++i) pk.push_back(place(pink[size_t(i * 2)].x, pink[size_t(i * 2 + 1)].x, v.s(6), v.s(-3)));
        poly(r, pk, with_alpha(back, 0.8f * alpha));
        // The red shard, lighter top left to darker bottom right.
        SDL_FPoint p[kPts];
        Color c[kPts];
        last.clear();
        for (int i = 0; i < kPts; ++i) {
            const float px = pts[size_t(i * 2)].x, py = pts[size_t(i * 2 + 1)].x;
            p[i] = place(px, py);
            last.push_back(p[i]);
            const float t = std::clamp((px + py) / 200, 0.0f, 1.0f);
            Color base = t < 0.45f ? mix(hi, mid, t / 0.45f) : mix(mid, deep, (t - 0.45f) / 0.55f);
            base = mix(base, Color{255, 200, 170}, 0.35f * flash);
            c[i] = with_alpha(base, alpha);
        }
        fan(r, p, kPts, c);
        // The white sliver along its top edge, 13 units tall, starting just above the box.
        std::vector<SDL_FPoint> sl;
        const float top = -11.0f / std::max(1.0f, h.x) * 100, tall = 13.0f / std::max(1.0f, h.x) * 100;
        for (int i = 0; i < 4; ++i)
            sl.push_back(place(3 + sliver[size_t(i * 2)].x * 1.01f, top + sliver[size_t(i * 2 + 1)].x / 100 * tall));
        poly(r, sl, with_alpha(Color{255, 255, 255}, 0.92f * alpha));
    }
};

// A page's heading (the home menu's panel heading): `title` (capitals) tilted up over GT3's slash, white-pink then red,
// `sub` in a line beside it. Design units: its baseline at y 190 from x 48.
inline void heading(Ui& ui, const View& v, std::string_view title, std::string_view sub, float alpha, Color slash = kRed,
                    Color slash_back = Color{255, 225, 210}, float baseline = 190) {
    SDL_Renderer* r = ui.renderer();
    Style h;
    h.em = v.s(70), h.color = with_alpha(kCream, alpha), h.rot = -3;
    const float x = v.x(48), base = v.y(baseline), w = text_w(h, title);
    const float rad = -3 * 3.14159265f / 180, cs = std::cos(rad), sn = std::sin(rad);
    auto P = [&](float dx, float dy) -> SDL_FPoint { return {x + dx * cs - dy * sn, base + dx * sn + dy * cs}; };
    const float H = v.s(70) * 0.72f;
    poly(r, {P(-v.s(30), -H * 0.08f), P(w + v.s(110), -H * 0.7f), P(w + v.s(104), -H * 0.5f), P(-v.s(26), H * 0.1f)},
         with_alpha(slash_back, alpha));
    poly(r, {P(-v.s(16), -H * 0.22f), P(w + v.s(80), -H * 0.62f), P(w + v.s(78), -H * 0.52f), P(-v.s(14), -H * 0.1f)},
         with_alpha(slash, alpha));
    label(ui, x, base, title, h);
    ui.text_face(FontFace::Body, v.s(18), x + w + v.s(40), v.y(baseline - 4), sub, with_alpha(kDim, alpha));
}

// The home menu behind another page of its look: its scene (still playing; dimmed as behind an open panel) and its top
// bar, `tab` lit. The home menu sets it while it lives; false when there is none (the page draws its own dark backdrop).
using Backdrop = std::function<void(App&, Ui&, double dt, int tab)>;
void set_backdrop(Backdrop b);
// The home menu's music (its shuffled mix), moved on by the pages above it too so it plays on through them.
using MenuMusic = std::function<void(App&, double dt)>;
void set_menu_music(MenuMusic m);
void menu_music(App& app, double dt);
bool draw_backdrop(App& app, Ui& ui, double dt, int tab);

// The design space in the window as the home menu fits it: the design fills the window's shorter way; `ex`, `ey`: the
// longer way's extra (design units), between what is anchored left or top and what is anchored right or bottom.
inline View fit_view(const Ui& ui, float* ex = nullptr, float* ey = nullptr) {
    View v;
    v.k = std::min(ui.width() / kDesignW, ui.height() / kDesignH);
    v.w = ui.width() / v.k, v.h = ui.height() / v.k;
    if (ex) *ex = std::max(0.0f, v.w - kDesignW);
    if (ey) *ey = std::max(0.0f, v.h - kDesignH);
    return v;
}

} // namespace sport
} // namespace gt3r
