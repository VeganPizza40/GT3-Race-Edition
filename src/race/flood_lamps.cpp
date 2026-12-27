#include "race/flood_lamps.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace gt3r::race {
namespace {

// Metres; `angle`: where the lamps face, degrees from +x towards +z (999: all round); `power`: 1 a big tower.
struct Row {
    short x, y, z, angle;
    float power;
};

// The road courses and the oval share the ground and its towers.
constexpr Row kMotegi[] = {
    {-582, 28, -132, -31, 1.0f}, {-537, 28, -45, -31, 1.0f}, {-491, 29, 43, -32, 1.0f}, {-453, 28, 117, -31, 1.0f},
    {-407, 29, 206, -31, 1.0f}, {-366, 10, -27, 161, 1.0f}, {-358, 28, 300, -31, 1.0f}, {-344, 9, 12, 151, 1.0f},
    {-332, 7, -60, 150, 1.0f}, {-327, 9, 42, 149, 1.0f}, {-305, 9, 82, 149, 1.0f}, {-304, 7, -8, 150, 1.0f},
    {-289, 9, 112, 147, 1.0f}, {-276, 7, 43, 150, 1.0f}, {-267, 9, 152, 149, 1.0f}, {-248, 7, 93, 150, 1.0f},
    {-221, 7, 143, 150, 1.0f}, {106, 23, 493, -132, 1.0f}, {201, 29, 408, -131, 1.0f}, {586, 37, -51, -45, 1.0f},
};
constexpr Row kSarthe[] = {
    {-1368, 9, -1023, -32, 0.8f}, {-1364, 10, -1153, 3, 0.8f}, {-1325, 13, -1801, 21, 0.4f},
    {-1311, 18, -1608, 176, 0.8f}, {-1306, 8, -940, -22, 0.8f}, {-1303, 18, -1716, -168, 0.8f},
    {-1269, 23, -1827, -152, 0.8f}, {-1253, 0, 88, -109, 0.65f}, {-1248, 5, 690, -30, 0.65f},
    {-1235, 5, -961, 169, 0.65f}, {-1231, 26, -1887, -146, 0.8f}, {-1224, 25, -1963, 43, 0.8f},
    {-1223, 1, -720, 165, 0.4f}, {-1216, 1, -694, 165, 0.4f}, {-1208, 1, -666, 165, 0.4f},
    {-1206, 4, -842, 166, 0.65f}, {-1184, 3, 165, 156, 0.65f}, {-1180, 29, -1945, -136, 0.8f},
    {-1177, 4, -723, 161, 0.65f}, {-1149, 3, -604, 173, 0.65f}, {-1131, -1, 37, 10, 0.65f},
    {-1124, 4, -329, -163, 0.8f}, {-1123, -1, 12, 17, 0.65f}, {-1115, -2, -14, 17, 0.65f},
    {-1114, 2, -486, -160, 0.65f}, {-1110, 6, 297, -23, 0.65f}, {-1110, 34, -1990, -104, 0.8f},
    {-1107, -2, -39, 21, 0.65f}, {-1105, 7, 433, -3, 0.65f}, {-1096, -2, -63, 25, 0.65f}, {-1096, 4, -192, -14, 0.8f},
    {-1094, -4, -138, -179, 0.4f}, {-1084, -2, -88, 24, 0.65f}, {-1079, -2, -167, -7, 0.65f},
    {-1076, -2, -140, -7, 0.65f}, {-1072, -2, -112, 9, 0.65f}, {-1029, 39, -2064, -158, 0.8f},
    {-964, 36, -2156, -34, 0.65f}, {-925, 34, -2129, -121, 0.65f}, {-889, 32, -2257, -30, 0.65f},
    {-888, 4, 1313, 174, 0.65f}, {-783, 25, -2236, -33, 0.65f}, {-718, 1, 1938, 999, 0.4f},
    {-677, 2, 1921, 999, 0.4f}, {-675, 25, -2340, 43, 0.65f}, {-671, 24, -2256, -167, 0.65f},
    {-636, 3, 1905, 999, 0.4f}, {-596, 3, 1890, -111, 0.4f}, {-582, 23, -2291, -72, 0.65f},
    {-564, 24, -2467, -131, 0.4f}, {-555, 3, 1875, 999, 0.4f}, {-535, 18, -2357, 162, 0.4f},
    {-505, 22, -2513, -125, 0.4f}, {-478, 24, -2529, -180, 0.65f}, {-432, 21, -2549, -113, 0.4f},
    {-421, 8, 1811, 92, 0.65f}, {-368, 8, 2005, -132, 0.65f}, {-287, 20, -2600, 70, 0.4f},
    {-210, 19, -2614, 146, 0.4f}, {-207, 17, -2607, 149, 0.4f}, {-177, 17, -2562, 999, 0.4f},
    {132, 16, 2381, -78, 0.65f}, {213, 6, -1807, 72, 0.4f}, {320, 5, -1488, 32, 0.65f}, {539, 3, -664, 100, 0.65f},
    {566, 18, 2604, -86, 0.65f}, {582, -3, -724, 162, 0.4f}, {645, 3, -537, 145, 0.65f}, {1153, 2, 1091, -17, 0.4f},
    {1227, 9, 1135, 161, 0.65f}, {1235, 11, 1350, 2, 0.65f}, {1239, 13, 2780, 104, 0.4f}, {1251, 14, 2783, 104, 0.4f},
    {1263, 14, 2786, 104, 0.4f}, {1275, 15, 2789, 104, 0.4f}, {1287, 15, 2792, 94, 0.4f}, {1299, 15, 2795, 104, 0.4f},
    {1306, 16, 2799, -105, 0.4f}, {1322, 10, 1602, 158, 0.65f}, {1362, 17, 2869, -81, 0.4f},
    {1380, 17, 2820, -130, 0.4f},
};

std::span<const Row> rows(const std::string& course) {
    if (course.starts_with("motegi") || course == "oval_gt4") return kMotegi;
    if (course.starts_with("sarthe")) return kSarthe;
    return {};
}

} // namespace

std::vector<render::DrawOptions::Flood> flood_lamps(const std::string& course) {
    std::vector<render::DrawOptions::Flood> out;
    for (const Row& r : rows(course)) {
        render::DrawOptions::Flood f;
        f.pos = {float(r.x), float(r.y), float(r.z)};
        const float a = float(r.angle) * 3.14159265f / 180.0f;
        f.dir = r.angle == 999 ? render::Vec3{0, 0, 0} : render::Vec3{std::cos(a), 0, std::sin(a)};
        f.range = 50.0f + 80.0f * r.power;
        f.strength = 0.5f + 0.5f * r.power;
        out.push_back(f);
    }
    return out;
}

std::vector<render::DrawOptions::Flood> near_floods(const std::vector<render::DrawOptions::Flood>& all,
                                                    const render::Vec3& eye, float strength) {
    std::vector<render::DrawOptions::Flood> out;
    if (strength <= 0.01f || all.empty()) return out;
    std::vector<std::pair<float, const render::DrawOptions::Flood*>> by;
    for (const render::DrawOptions::Flood& f : all) by.push_back({render::length(f.pos - eye), &f});
    const size_t n = std::min<size_t>(by.size(), render::DrawOptions::kMaxFloods);
    std::partial_sort(by.begin(), by.begin() + std::ptrdiff_t(std::min(n + 1, by.size())), by.end(),
                      [](const auto& a, const auto& b) { return a.first < b.first; });
    const float end = std::min(by.size() > n ? by[n].first : 700.0f, 700.0f);
    for (size_t i = 0; i < n; ++i) {
        render::DrawOptions::Flood f = *by[i].second;
        f.strength *= std::min(strength, 1.0f) * std::clamp((end - by[i].first) / (0.25f * end + 1.0f), 0.0f, 1.0f);
        if (f.strength > 0) out.push_back(f);
    }
    return out;
}

std::vector<Lamp> flood_glows(const std::vector<render::DrawOptions::Flood>& all) {
    std::vector<Lamp> out;
    for (const render::DrawOptions::Flood& f : all) {
        Lamp l;
        l.pos = f.pos + f.dir * 1.2f; // (in front of the lamps, clear of their frame)
        l.dir = f.dir;
        out.push_back(l);
    }
    return out;
}

LampType flood_glow_type() {
    LampType t;
    t.rgb = {0.92f, 0.97f, 1.0f};
    t.intensity = 1.0f, t.glow = 2.2f, t.halo = 3.6f, t.halo_gain = 0.7f, t.exponent = 0;
    t.att_c = 0.8f, t.att_l = 0.004f, t.att_q = 0, t.max_dist = 900;
    return t;
}

} // namespace gt3r::race
