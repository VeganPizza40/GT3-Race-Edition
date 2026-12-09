// Race Edition's multiclass races (race/multiclass.h): classes, class places, the qualifying grid and class poles.

#include "test_framework.h"

#include "race/multiclass.h"

using namespace gt3r;
using namespace gt3r::race;

namespace {
// The player (entry 0) in GT300 with opponents 0, 1 GT500 and 2, 3 GT300; class order GT500, GT300.
Multiclass field() { return Multiclass({"gt500", "gt300"}, {"GT500", "GT300"}, {"gt300", "gt500", "gt500", "gt300", "gt300"}); }
} // namespace

TEST(multiclass_classes) {
    const Multiclass m = field();
    CHECK(m.active() && m.classes() == 2);
    CHECK(m.of_car(-1) == 1 && m.of_car(0) == 0 && m.of_car(1) == 0 && m.of_car(2) == 1 && m.of_car(3) == 1);
    CHECK(m.size(0) == 2 && m.size(1) == 3);
    CHECK(!Multiclass({"gt500"}, {"GT500"}, {"gt500", "gt500"}).active());
    // an entry in no listed class joins the last class
    CHECK(Multiclass({"a", "b"}, {"A", "B"}, {"a", "zzz"}).of_car(0) == 1);
}

TEST(multiclass_places) {
    const Multiclass m = field();
    const std::vector<int> order{0, 2, 1, -1, 3}; // overall: GT500, GT300, GT500, the player, GT300
    CHECK(m.class_place(order, -1) == 2);          // the player: 2nd GT300 car
    CHECK(m.class_place(order, 1) == 2 && m.class_place(order, 0) == 1 && m.class_place(order, 3) == 3);
    CHECK(m.car_at(order, 1, 1) == 2 && m.car_at(order, 1, 2) == -1 && m.car_at(order, 0, 2) == 1);
    CHECK(!m.car_at(order, 0, 3));
}

TEST(multiclass_grid) {
    const Multiclass m = field();
    // best laps by entry: the player 90 s, GT500 80 / none, GT300 85 / 95
    const std::vector<u32> best{90000, 80000, 0x157529FF, 85000, 95000};
    const std::vector<int> slot = m.grid(best);
    CHECK(slot[1] == 0 && slot[2] == 1); // GT500 first, the one with no time behind
    CHECK(slot[3] == 2 && slot[0] == 3 && slot[4] == 4);
}

TEST(multiclass_class_poles) {
    ClassPoles p;
    p.reset(2, 3);
    CHECK(p.pole_lap(0) < 0 && p.pole_split(0, 0) < 0);
    p.split(1, 0, 30000);
    p.split(1, 1, 60000);
    CHECK(p.lap(1, 0, 90000, true));
    CHECK(p.pole_lap(0) == 90000 && p.pole_split(0, 1) == 60000 && p.pole_entry(0) == 1);
    p.split(2, 0, 29000);
    CHECK(!p.lap(2, 0, 91000, true)); // slower: no pole
    p.split(2, 0, 28000);
    CHECK(!p.lap(2, 0, 85000, false)); // a lap that does not count
    CHECK(p.pole_lap(0) == 90000);
    CHECK(p.lap(0, 1, 99000, true) && p.pole_lap(1) == 99000 && p.pole_split(1, 0) < 0); // the other class's own
    CHECK(p.fits(2, 3) && !p.fits(2, 4));
}
