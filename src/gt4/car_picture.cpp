// A car's picture for the car lists' strip (car_picture.h): a small software renderer.

#include "gt4/car_picture.h"

#include "formats/png_writer.h"

#include <algorithm>
#include <cmath>

namespace gt3r::gt4 {
namespace {

constexpr int kScale = 4; // samples a side per pixel
constexpr int W = kCarPictureWidth * kScale, H = kCarPictureHeight * kScale;
constexpr float kFill = 0.82f;                     // the car's share of the picture's width (or height)
constexpr float kGrey = 127.0f;                    // the disc photos' backdrop
constexpr float kYaw = 2.783f, kPitch = 0.12f;       // the car viewer's angles for the front left
constexpr float kDistance = 9.0f;                  // m: how strong the perspective is

struct Point {
    float x = 0, y = 0, w = 0; // on the picture (before it is fitted), 1 / depth
    float u = 0, v = 0, light = 0, shine = 0;
    float c[4] = {1, 1, 1, 1};
};

struct Tri {
    Point p[3];
    const scene::Texture* tex = nullptr;
    const scene::Primitive* prim = nullptr;
    bool blend = false;
};

float texel(const scene::Texture& t, float u, float v, float out[4]) {
    // (the nearest texel: the samples average it)
    auto wrap = [](float x, u32 n, bool clamp) {
        x = clamp ? std::clamp(x, 0.0f, 0.99999f) : x - std::floor(x);
        return std::min(u32(x * float(n)), n - 1);
    };
    const u32 px = t.rgba[size_t(wrap(v, t.height, t.clamp_v)) * t.width + wrap(u, t.width, t.clamp_u)];
    for (int i = 0; i < 4; ++i) out[i] = float(px >> (8 * i) & 0xFF) / 255.0f;
    return out[3];
}

} // namespace

Bytes car_picture(const std::vector<const scene::Model*>& parts) {
    const float cy = std::cos(kYaw), sy = std::sin(kYaw), cp = std::cos(kPitch), sp = std::sin(kPitch);
    // Lit from above, behind the camera's left, as the photos are.
    float L[3] = {-0.45f, 0.75f, 0.55f};
    const float ln = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    for (float& l : L) l /= ln;
    auto view = [&](const float* v, float* o) { // to the camera's axes: x right, y up, z towards it
        const float x = v[0] * cy + v[2] * sy, z = -v[0] * sy + v[2] * cy;
        o[0] = x, o[1] = v[1] * cp - z * sp, o[2] = v[1] * sp + z * cp;
    };
    std::vector<Tri> tris;
    for (const scene::Model* m : parts)
        for (const scene::Mesh& mesh : m->meshes) {
            if (mesh.lod != 0) continue;
            for (const scene::Primitive& p : mesh.primitives) {
                if (p.flags & (scene::kEnvironmentMap | scene::kAdditive | scene::kMultiplyDest | scene::kAlphaOnly |
                               scene::kDepthOnly | scene::kBrakeLit))
                    continue;
                for (u32 i = p.first_index; i + 3 <= p.first_index + p.index_count; i += 3) {
                    Tri t;
                    t.prim = &p;
                    if (p.texture >= 0 && size_t(p.texture) < m->textures.size()) t.tex = &m->textures[size_t(p.texture)];
                    if (t.tex && (!t.tex->width || !t.tex->height || t.tex->rgba.size() < size_t(t.tex->width) * t.tex->height)) t.tex = nullptr;
                    t.blend = (p.flags & scene::kAlphaBlend) != 0;
                    for (int k = 0; k < 3; ++k) {
                        const scene::Vertex& v = mesh.vertices[mesh.indices[i + u32(k)]];
                        float o[3], n[3];
                        view(v.pos, o), view(v.normal, n);
                        Point& q = t.p[k];
                        const float depth = std::max(kDistance - o[2], 0.5f);
                        q.w = 1.0f / depth, q.x = o[0] * q.w, q.y = -o[1] * q.w;
                        q.u = v.uv[0], q.v = v.uv[1];
                        const float nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                        const float d = nl > 0 ? (n[0] * L[0] + n[1] * L[1] + n[2] * L[2]) / nl : 0.5f;
                        q.light = 0.40f + 0.62f * std::max(d, 0.0f);
                        const float h = nl > 0 ? (n[0] * L[0] + n[1] * L[1] + n[2] * (L[2] + 1)) / nl / std::sqrt(2 + 2 * L[2]) : 0;
                        q.shine = std::pow(std::max(h, 0.0f), 24.0f) * 0.35f;
                        for (int c = 0; c < 4; ++c) q.c[c] = float(v.color >> (8 * c) & 0xFF) / 255.0f;
                    }
                    tris.push_back(t);
                }
            }
        }
    if (tris.empty()) return {};
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (const Tri& t : tris)
        for (const Point& p : t.p) x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
    if (x1 <= x0 || y1 <= y0) return {};
    const float s = std::min(float(W) * kFill / (x1 - x0), float(H) * kFill / (y1 - y0));
    const float ox = (float(W) - (x1 - x0) * s) / 2 - x0 * s, oy = (float(H) - (y1 - y0) * s) / 2 - y0 * s + float(H) * 0.03f;
    std::vector<float> depth(size_t(W) * H, 0.0f), rgb(size_t(W) * H * 3, kGrey);
    // Solid shapes, then the see-through ones over them.
    std::stable_sort(tris.begin(), tris.end(), [](const Tri& a, const Tri& b) { return !a.blend && b.blend; });
    for (const Tri& t : tris) {
        float px[3], py[3];
        for (int k = 0; k < 3; ++k) px[k] = t.p[k].x * s + ox, py[k] = t.p[k].y * s + oy;
        const float area = (px[1] - px[0]) * (py[2] - py[0]) - (px[2] - px[0]) * (py[1] - py[0]);
        if (std::abs(area) < 1e-6f) continue;
        const int ix0 = std::max(0, int(std::floor(std::min({px[0], px[1], px[2]})))), ix1 = std::min(W - 1, int(std::ceil(std::max({px[0], px[1], px[2]}))));
        const int iy0 = std::max(0, int(std::floor(std::min({py[0], py[1], py[2]})))), iy1 = std::min(H - 1, int(std::ceil(std::max({py[0], py[1], py[2]}))));
        for (int y = iy0; y <= iy1; ++y)
            for (int x = ix0; x <= ix1; ++x) {
                const float fx = float(x) + 0.5f, fy = float(y) + 0.5f;
                const float b1 = ((fx - px[0]) * (py[2] - py[0]) - (px[2] - px[0]) * (fy - py[0])) / area;
                const float b2 = ((px[1] - px[0]) * (fy - py[0]) - (fx - px[0]) * (py[1] - py[0])) / area;
                const float b0 = 1 - b1 - b2;
                if (b0 < 0 || b1 < 0 || b2 < 0) continue;
                const float w = b0 * t.p[0].w + b1 * t.p[1].w + b2 * t.p[2].w;
                const size_t at = size_t(y) * W + size_t(x);
                if (w < depth[at] * (t.blend ? 0.9995f : 1.0f)) continue;
                const float q[3] = {b0 * t.p[0].w / w, b1 * t.p[1].w / w, b2 * t.p[2].w / w};
                auto mix = [&](float Point::* f) { return q[0] * t.p[0].*f + q[1] * t.p[1].*f + q[2] * t.p[2].*f; };
                float c[4], tx[4] = {1, 1, 1, 1};
                for (int k = 0; k < 4; ++k) c[k] = q[0] * t.p[0].c[k] + q[1] * t.p[1].c[k] + q[2] * t.p[2].c[k];
                if (t.tex) texel(*t.tex, mix(&Point::u), mix(&Point::v), tx);
                const float a = t.blend ? std::clamp(tx[3] * c[3], 0.0f, 1.0f) : 1.0f;
                if ((t.prim->flags & scene::kAlphaTest) && tx[3] * c[3] <= (t.prim->alpha_ref >= 0 ? t.prim->alpha_ref : 0.03f)) continue;
                const float light = mix(&Point::light), shine = mix(&Point::shine) * 255.0f;
                for (int k = 0; k < 3; ++k) {
                    float& d = rgb[at * 3 + size_t(k)];
                    d = d * (1 - a) + std::min(255.0f, tx[k] * c[k] * light * 255.0f + shine) * a;
                }
                if (!t.blend) depth[at] = w;
            }
    }
    std::vector<u32> out(size_t(kCarPictureWidth) * kCarPictureHeight);
    for (int y = 0; y < kCarPictureHeight; ++y)
        for (int x = 0; x < kCarPictureWidth; ++x) {
            float sum[3] = {0, 0, 0};
            for (int j = 0; j < kScale; ++j)
                for (int i = 0; i < kScale; ++i)
                    for (int k = 0; k < 3; ++k) sum[k] += rgb[(size_t(y * kScale + j) * W + size_t(x * kScale + i)) * 3 + size_t(k)];
            u32 px = 0xFF000000u;
            for (int k = 0; k < 3; ++k) px |= u32(std::clamp(sum[k] / float(kScale * kScale) + 0.5f, 0.0f, 255.0f)) << (8 * k);
            out[size_t(y) * kCarPictureWidth + size_t(x)] = px;
        }
    return encode_png(kCarPictureWidth, kCarPictureHeight, out);
}

} // namespace gt3r::gt4
