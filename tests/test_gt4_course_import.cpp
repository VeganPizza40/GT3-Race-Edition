// A GT4 course's road and drivers' lines made into GT3's road section and drivers' file (gt4/course_import.h), on a
// made-up ring track. No game data.

#include "test_framework.h"

#include "formats/course/road.h"
#include "gt4/course_import.h"

#include <cmath>
#include <cstring>

using namespace gt3r;

namespace {

constexpr double kPi = 3.14159265358979323846;

// A ring of three rows of quads (radii 40, 44, 48, 52 m) with one quad of the middle row missing (a hole), walls round both
// edges, 32 gates across it and a main line of straights round its middle, counter-clockwise in (x, z).
struct Ring {
    gt4::RoadInput in;
    std::vector<gt4::LinePoint> main, right, left;
};

Ring make_ring() {
    Ring r;
    const int n = 96;
    const double radii[4] = {40, 44, 48, 52};
    for (int i = 0; i < n; ++i)
        for (double rad : radii) {
            const double a = 2 * kPi * i / n;
            r.in.V.push_back({rad * std::cos(a), 0, rad * std::sin(a)});
        }
    // vertex i * 4 + k: ring i, radius k
    auto at = [&](int i, int k) { return u32((i % n) * 4 + k); };
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < 3; ++k) {
            if (i == 10 && k == 1) continue; // the hole
            const u8 surface = k == 2 && i % 8 == 0 ? 1 : 0;
            r.in.T.push_back({at(i, k), at(i, k + 1), at(i + 1, k + 1), surface, 0});
            r.in.T.push_back({at(i, k), at(i + 1, k + 1), at(i + 1, k), surface, 0});
        }
    for (double rad : {38.0, 54.0})
        for (int i = 0; i < 64; ++i) {
            const double a = 2 * kPi * i / 64;
            r.in.walls.push_back({{rad * std::cos(a), 0, rad * std::sin(a)}, i == 0 ? 64u : 0u});
        }
    r.in.lap = 2 * kPi * 46;
    for (int i = 0; i < 32; ++i) {
        const double a = 2 * kPi * (i + 0.5) / 32;
        r.in.gates.push_back({{40 * std::cos(a), 0, 40 * std::sin(a)}, {52 * std::cos(a), 0, 52 * std::sin(a)}, r.in.lap * (i + 0.5) / 32});
    }
    r.in.grid = {{46, 0, -3}, {44, 0, -8}};
    auto line = [&](double rad) {
        std::vector<gt4::LinePoint> L;
        for (int i = 0; i < 24; ++i) {
            const double a = 2 * kPi * i / 24;
            gt4::LinePoint p;
            p.x = -rad * std::cos(a); // the drivers' frame: world x = -x, z = y
            p.y = rad * std::sin(a);
            p.speed = i == 3 ? -5 : 0;
            p.brake = i == 3 ? 10 : 0;
            L.push_back(p);
        }
        return L;
    };
    r.main = line(46), r.right = line(47.5), r.left = line(44.5);
    return r;
}

} // namespace

TEST(gt4_import_ring_road) {
    const Ring r = make_ring();
    gt4::ImportStats st;
    const gt4::RoadOutput o = gt4::build_road(r.in, r.main, r.right, r.left, 0x5BA40099, "build 12/10/26 00:00:00\n", &st);
    CHECK(st.holes_filled == 1);
    CHECK(st.gates_crossed == 32);
    CHECK(st.line_points_off_road == 0);
    CHECK(st.segments == 10); // 289 m in pieces of about 30
    CHECK(st.walls == 128);

    const course::Road road = course::Road::parse(o.gtrw);
    CHECK(road.course_id == 0x5BA40099);
    CHECK(std::fabs(road.length - float(r.in.lap)) < 1e-3f);
    CHECK(road.segments.size() == 10);
    CHECK(road.checkpoints.size() == 32);
    CHECK(road.grid.size() == 8);
    CHECK(road.wall_points.size() == 128);
    for (size_t i = 0; i < road.segments.size(); ++i) {
        const auto& nb = road.segments[i].neighbours;
        CHECK(nb.size() >= 2);
        CHECK(nb[0] == u16((i + 9) % 10));
        CHECK(nb[1] == u16((i + 1) % 10));
        CHECK(!road.segments[i].checkpoint_ids.empty());
    }
    // the road everywhere round the middle, the hole filled; a kerb where the outer row has one
    for (int i = 0; i < 360; i += 5) {
        const double a = i * kPi / 180;
        CHECK(road.height_at(float(46 * std::cos(a)), float(46 * std::sin(a))).has_value());
    }
    size_t kerbs = 0;
    for (const auto& seg : road.segments)
        for (const auto& t : seg.triangles) kerbs += t.material == 1;
    CHECK(kerbs == 24); // 12 kerb quads of the outer row
    CHECK(!road.height_at(0, 0).has_value());
    // the first grid place faces along the lap (counter-clockwise: at (46, 0) that is +z)
    CHECK(std::fabs(std::sin(road.grid[0].yaw)) < 0.2f);
    CHECK(std::cos(road.grid[0].yaw) > 0.9f);

    // the drivers' file: lines 0, 1 and 5, 24 points each; the main line's speed and braking on point 3 of every line
    u32 offs[7];
    std::memcpy(offs, o.ai.data() + 0x0C, sizeof offs);
    CHECK(offs[0] && offs[1] && offs[5] && !offs[2] && !offs[6]);
    for (int li : {0, 1, 5}) {
        u32 count;
        std::memcpy(&count, o.ai.data() + offs[li], 4);
        CHECK(count == 24);
        s32 flags;
        std::memcpy(&flags, o.ai.data() + offs[li] + 4 + 40 * 3, 4);
        CHECK(((flags >> 8) & 0xFF) == 10);
        CHECK(s8((flags >> 16) & 0xFF) == -5);
    }
    CHECK(std::memcmp(o.ai.data() + 0x28, "build 12/10/26", 14) == 0);
}

TEST(gt4_import_course_sections) {
    Bytes f(48 * 4, 0);
    auto add = [&](int slot, std::initializer_list<u8> b) {
        while (f.size() % 64) f.push_back(0);
        const u32 at = u32(f.size());
        std::memcpy(f.data() + 4 * slot, &at, 4);
        f.insert(f.end(), b);
    };
    add(21, {1, 2, 3});
    add(32, {4, 5});
    const auto s = gt4::course_sections(f);
    CHECK(s.size() == 2);
    CHECK(s[0].first == 21 && s[0].second.size() == 64 - 0 && s[0].second[0] == 1); // to the next section
    CHECK(s[1].first == 32 && s[1].second == Bytes({4, 5}));
}

#include "base/file.h"
#include "vfs/vfs.h"

TEST(vfs_generated_files) {
    Vfs vfs(nullptr);
    int made = 0;
    const std::string dir = test::temp_dir("gt4_generated").string();
    const std::string host = dir + "/course";
    Vfs::Generated g;
    g.mod_id = "gt4";
    g.courses = {dir + "/courses/x_gt4.ini"};
    g.files["courses/US/x_gt4"] = [&] {
        ++made;
        const Bytes b{1, 2, 3};
        return write_host_file(host, b) ? host : std::string();
    };
    vfs.set_generated(g);
    CHECK(vfs.exists("courses/US/x_gt4"));
    CHECK(!vfs.exists("courses/US/y_gt4"));
    CHECK(made == 0); // nothing made until read
    CHECK(vfs.source_of("courses/US/x_gt4") == "gt4");
    const auto b = vfs.read("courses/US/x_gt4");
    CHECK(b && *b == Bytes({1, 2, 3}));
    const auto s = vfs.open_stream("courses/US/x_gt4");
    CHECK(s && s->size == 3);
    const auto list = vfs.read(Vfs::kModCarsList);
    CHECK(list && std::string(list->begin(), list->end()) == "gt4\t" + dir + "/courses/x_gt4.ini\n");
    vfs.set_generated({});
    CHECK(!vfs.exists("courses/US/x_gt4"));
}

// A passing line's "follow": from its point nearest the main line's point i it becomes the main line's points set aside.
TEST(gt4_line_edits_pass_follow) {
    // a main line of 8 points round a 50 m circle (counter-clockwise arcs), a passing line of 6 points 3 m outside it
    gt4::CourseLines cl;
    auto circle = [](int n, double r) {
        std::vector<gt4::LinePoint> L;
        for (int i = 0; i < n; ++i) {
            const double a = 2 * kPi * i / n;
            // travel (-sin h, cos h) along the circle's tangent: h = a + pi; the centre to the left
            L.push_back({1, r * std::cos(a), r * std::sin(a), r, a, 0, 0});
        }
        return L;
    };
    cl.main = circle(8, 50);
    cl.main[5].speed = -12;
    cl.pass1 = circle(6, 53);
    cl.pass2 = cl.main;
    gt4::apply_line_edits(R"({"pass1": {"follow": {"from": 4, "offsets": [-2, -2, -2, -2, -2]}}})", cl);
    // pass1 kept its points before the one nearest main 4 (at angle pi: pass1's point 3), then main 4..7 2 m outside
    CHECK(cl.pass1.size() == 3 + 4);
    bool placed = true;
    for (int i = 4; i < 8; ++i) {
        const gt4::LinePoint& p = cl.pass1[size_t(i - 1)];
        placed = placed && std::abs(std::hypot(p.x, p.y) - 52) < 1e-6 && std::abs(p.r - cl.main[size_t(i)].r) < 2.5;
    }
    CHECK(placed);
    CHECK(cl.pass1[4].speed == -12);
    CHECK(std::abs(std::hypot(cl.pass1[0].x, cl.pass1[0].y) - 52) < 1e-6); // point 0 too
    CHECK(cl.pass2.size() == 8);                                           // the other line untouched
}

// --- a mod's course (GT4 Revisited) ---

// A ring of radius 100 m as such a mod traces it: a point every 4 m, the headings mirrored.
static std::vector<gt4::LinePoint> dense_ring(double r = 100) {
    std::vector<gt4::LinePoint> L;
    const int n = 300;
    for (int i = 0; i < n; ++i) {
        const double a = 2 * M_PI * i / n;
        gt4::LinePoint p;
        p.kind = 1, p.x = 2 * r * std::cos(a), p.y = 2 * r * std::sin(a), p.r = -2 * r, p.h = -a, p.brake = i == 40 ? 65 : 0;
        L.push_back(p);
    }
    return L;
}

TEST(gt4_mod_lines_made_into_pieces) {
    gt4::CourseLines cl{dense_ring(), dense_ring(98), dense_ring(102)};
    gt4::piece_dense_lines(cl);
    CHECK(cl.main.size() < 60 && cl.main.size() > 8);
    CHECK(cl.pass1.size() == cl.main.size() && cl.pass2.size() == cl.main.size()); // (still point for point)
    int braked = 0;
    for (size_t i = 0; i < cl.main.size(); ++i) {
        const gt4::LinePoint& p = cl.main[i];
        braked += p.brake == 65;
        CHECK(std::fabs((std::hypot(p.x, p.y)) - (200)) < 0.2);
        if (i + 1 < cl.main.size()) CHECK(std::fabs((std::fabs(p.r)) - (200)) < 4);
        // the travel direction (-sin h, cos h) runs the way the points do
        const gt4::LinePoint& q = cl.main[(i + 1) % cl.main.size()];
        CHECK((q.x - p.x) * -std::sin(p.h) + (q.y - p.y) * std::cos(p.h) > 0);
    }
    CHECK(braked == 1);
    // GT4's own lines (long pieces) stay as they are.
    gt4::CourseLines own{{}, {}, {}};
    for (int i = 0; i < 40; ++i) own.main.push_back(dense_ring()[size_t(i * 7)]);
    const double h = own.main[3].h;
    gt4::piece_dense_lines(own);
    CHECK(own.main.size() == 40 && own.main[3].h == h);
}

TEST(gt4_mod_single_line_walls_made_solid) {
    // A straight road along x, 10 m wide, and a wall of one line beside it: there and back over the same points.
    std::vector<std::pair<double, double>> road;
    for (int x = 0; x <= 60; x += 2) road.push_back({x, 0});
    const auto tarmac = [](double, double z) { return std::fabs(z) < 5; };
    std::vector<gt4::RoadInput::Wall> W;
    const double xs[] = {0, 20, 40, 20};
    for (u32 k = 0; k < 4; ++k) W.push_back({{xs[k], 0, 6}, k == 0 ? 4u : k == 3 ? 0x10000u - 4 : 0u});
    size_t made = 0;
    const auto out = gt4::solid_walls(W, road, tarmac, &made);
    CHECK(made == 1 && out.size() == 6 && out[0].tag == 6 && out[5].tag == 0x10000u - 6);
    double near = 1e9, far = 0;
    for (const auto& w : out) near = std::min(near, w.p.z), far = std::max(far, w.p.z);
    CHECK(std::fabs((near) - (6)) < 1e-6); // its face where the line was, its back away from the road
    CHECK(std::fabs((far) - (10)) < 1e-6);
}

TEST(gt4_mod_crossing_gates_trimmed) {
    // Gates round a bend of radius 20 m, 30 m to each side: they all reach past the bend's centre.
    std::vector<gt4::RoadInput::Gate> G;
    std::vector<std::pair<double, double>> line;
    for (int i = 0; i < 8; ++i) {
        const double a = 0.2 * i, c = std::cos(a), s = std::sin(a), off = 0.5 * i;
        line.push_back({20 * c + off, 20 * s});
        G.push_back({{-10 * c + off, 0, -10 * s}, {50 * c + off, 0, 50 * s}, double(i)});
    }
    CHECK(gt4::trim_gates(G, line) > 0);
    for (size_t i = 0; i + 1 < G.size(); ++i) {
        const auto side = [&](const gt4::RoadInput::Gate& g, double x, double z) {
            return (g.right.x - g.left.x) * (z - g.left.z) - (g.right.z - g.left.z) * (x - g.left.x);
        };
        const bool cross = side(G[i], G[i + 1].left.x, G[i + 1].left.z) * side(G[i], G[i + 1].right.x, G[i + 1].right.z) < 0 &&
                           side(G[i + 1], G[i].left.x, G[i].left.z) * side(G[i + 1], G[i].right.x, G[i].right.z) < 0;
        CHECK(!cross);
    }
    CHECK(gt4::trim_gates(G, line) == 0);
}
