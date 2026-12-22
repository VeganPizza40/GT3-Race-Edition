// A track day's laps (race/track_day.h): kept over a change of car, of traffic and back.

#include "test_framework.h"

#include "race/track_day.h"

using namespace gt3r;
using namespace gt3r::race;

TEST(track_day_keeps_laps_across_sessions) {
    TrackDayLog d;
    d.begin({"mine", 0}, {{"a", 1}, {"a", 2}, {"a", 1}});
    CHECK(d.board().empty());
    d.update(0, 90000, 3);
    d.update(1, 80000, 4);
    d.update(3, 85000, 2); // (the same car and colour twice: two lines)
    d.clock(300);
    CHECK(d.board().size() == size_t(3));
    CHECK(d.entries()[size_t(d.board()[0])].best == 80000u);

    d.begin({"other", 0}, {{"a", 1}, {"b", 0}});
    CHECK(d.your_laps() == 3);
    d.update(0, TrackDayLog::kNoTime, 0);
    d.update(1, 81000, 1); // slower than its best: that stays, the laps add up
    d.clock(60);
    CHECK(d.entries()[size_t(d.line_of(1))].best == 80000u);
    CHECK(d.entries()[size_t(d.line_of(1))].laps == 5);
    CHECK(d.seconds() == 360);

    d.begin({"mine", 0}, {});
    d.update(0, 95000, 2);
    CHECK(d.entries()[size_t(d.line_of(0))].best == 90000u);
    CHECK(d.your_laps() == 5);
    d.finish();
    d.finish();
    CHECK(d.seconds() == 360);
}
