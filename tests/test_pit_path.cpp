// A squeezed pit lane (AiCourse::pit_path, sim/exact/ai_setup.h): a mod course's lane round the inside of a hairpin of the
// track, where its race distance runs far faster than the lane, gets a path along the lane, and GT3's driver in the pit
// lane aims along it (ai_target); a lane whose distance runs with it gets none, and its driver aims by race distance as
// the program does.

#include "test_framework.h"

#include "sim/exact/ai_setup.h"
#include "sim/exact/tick.h"

using namespace gt3r;
namespace ex = gt3r::sim::exact;

namespace {

ex::AiPoint point(float x, float y, float dist) {
    ex::AiPoint p;
    p.x = ex::F(x), p.y = ex::F(y), p.dist = ex::F(dist);
    return p;
}

// A lane up the y axis, 10 m a point; `squeeze`: one piece of it 10 m long runs 100 m of race distance.
ex::AiCourse lane(bool squeeze) {
    ex::AiCourse k;
    k.lap_length = ex::F(1000.0f);
    float d = 100.0f;
    for (int i = 0; i < 10; ++i) {
        k.lines[3].push_back(point(0.0f, 10.0f * float(i), d));
        d += squeeze && i == 4 ? 100.0f : 10.0f;
    }
    for (int i = 0; i < 6; ++i) k.lines[4].push_back(point(0.0f, 15.0f * float(i), 100.0f + 15.0f * float(i)));
    k.pit_lines = true;
    return k;
}

} // namespace

TEST(pit_path_only_where_squeezed) {
    ex::AiCourse plain = lane(false);
    ex::ai_pit_path_setup(plain);
    CHECK(plain.pit_path.empty());
    ex::AiCourse squeezed = lane(true);
    ex::ai_pit_path_setup(squeezed);
    CHECK(!squeezed.pit_path.empty());
    // about a point a metre, from the line's point nearest the stop line's first to the one nearest its last
    CHECK(squeezed.pit_path.size() >= 70 && squeezed.pit_path.size() <= 80);
    CHECK(squeezed.pit_path.front()[1].host() == 0.0f);
}

TEST(pit_path_aims_along_the_lane) {
    ex::AiCourse k = lane(true);
    ex::ai_pit_path_setup(k);
    ex::Car c;
    c.pos.x = ex::F(2.0f), c.pos.y = ex::F(40.0f), c.speed = ex::F(10.0f), c.f3e4 = ex::F(140.0f);
    c.driver_kind = 2;
    ex::F dx, dy;
    ex::ai_target(c, k, 3, 5, ex::F(6.0f), dx, dy);
    // 6 m on along the lane from its nearest point (0, 40): (0, 46)
    CHECK(std::abs(dx.host() + 2.0f) < 0.01f);
    CHECK(std::abs(dy.host() - 6.0f) < 0.6f);
    // racing (not in a pit kind): the race distance's aim, as the program's
    c.driver_kind = 1;
    ex::ai_target(c, k, 3, 5, ex::F(6.0f), dx, dy);
    CHECK(!(std::abs(dy.host() - 6.0f) < 0.6f));
}
