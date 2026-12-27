// The time of day (race/time_of_day.h): the look at an hour, the clock, and the menu's named times and speeds.

#include "test_framework.h"

#include "race/flood_lamps.h"
#include "race/time_of_day.h"

#include <cmath>
#include <string>

using namespace gt3r;
using namespace gt3r::race;

namespace {

bool near(float a, float b, float tol = 1e-4f) { return std::fabs(a - b) <= tol; }

float max_step(const TodLook& a, const TodLook& b) {
    float m = std::fabs(a.sun - b.sun);
    m = std::fmax(m, std::fabs(a.lamps - b.lamps));
    for (size_t c = 0; c < 3; ++c) {
        m = std::fmax(m, std::fabs(a.scenery[c] - b.scenery[c]));
        m = std::fmax(m, std::fabs(a.sky[c] - b.sky[c]));
        m = std::fmax(m, std::fabs(a.car[c] - b.car[c]));
    }
    return m;
}

} // namespace

TEST(time_of_day_midday_is_the_course_as_drawn) {
    const TodLook l = TimeOfDay::at(12.0f);
    for (size_t c = 0; c < 3; ++c) CHECK(near(l.scenery[c], 1) && near(l.sky[c], 1) && near(l.car[c], 1));
    CHECK(near(l.sun, 1));
    CHECK(near(l.lamps, 0));
}

TEST(time_of_day_night_is_dark_with_lamps_and_no_sun) {
    const TodLook l = TimeOfDay::at(23.0f);
    CHECK(near(l.sun, 0));
    CHECK(near(l.lamps, 1));
    for (size_t c = 0; c < 3; ++c) CHECK(l.scenery[c] < 0.5f && l.sky[c] < l.scenery[c]);
    CHECK(l.scenery[2] > l.scenery[0]); // moonlight: bluer than it is red
    CHECK(l.car_brightness() < 0.5f);
}

TEST(time_of_day_changes_smoothly_and_wraps) {
    // A minute of the clock never moves any part of the look by more than a little, midnight included.
    float worst = 0;
    for (int m = 0; m < 24 * 60; ++m)
        worst = std::fmax(worst, max_step(TimeOfDay::at(float(m) / 60.0f), TimeOfDay::at(float(m + 1) / 60.0f)));
    CHECK(worst < 0.03f);
    CHECK(max_step(TimeOfDay::at(0.0f), TimeOfDay::at(24.0f)) < 1e-6f);
    CHECK(max_step(TimeOfDay::at(-1.0f), TimeOfDay::at(23.0f)) < 1e-6f);
    CHECK(max_step(TimeOfDay::at(25.0f), TimeOfDay::at(1.0f)) < 1e-6f);
}

TEST(time_of_day_clock) {
    TimeOfDay t;
    t.configure(-1, 0);
    CHECK(!t.active());
    t.configure(18.0f, 0);
    CHECK(t.active() && !t.moving());
    CHECK(near(t.hour(600.0), 18.0f));
    t.configure(18.0f, 60); // a race minute is an hour of the day
    CHECK(t.moving());
    CHECK(near(t.hour(-5.0), 18.0f)); // the countdown: the clock waits for the start
    CHECK(near(t.hour(120.0), 20.0f));
    CHECK(near(t.hour(420.0), 1.0f)); // past midnight
    t.configure(-1, 30); // moving with the course's own time: from midday
    CHECK(t.active() && near(t.start_hour(), 12.0f));
    t.disable();
    CHECK(!t.active());
}

TEST(time_of_day_menu_names) {
    CHECK(near(TimeOfDay::time_hour(0), -1)); // "Track": the course's own
    for (int i = 0; i < TimeOfDay::kTimes; ++i) CHECK(TimeOfDay::time_index(TimeOfDay::time_key(i)) == i);
    CHECK(TimeOfDay::time_index("nonsense") == 0);
    CHECK(TimeOfDay::at(TimeOfDay::time_hour(TimeOfDay::time_index("night"))).lamps > 0.99f);
    for (int i = 0; i < TimeOfDay::kSpeeds; ++i) CHECK(TimeOfDay::speed_index(TimeOfDay::speed_value(i)) == i);
    CHECK(TimeOfDay::speed_name(0) == "Off");
    CHECK(TimeOfDay::speed_name(TimeOfDay::speed_index(60)) == "1 min = 1 hour");
    CHECK(TimeOfDay::speed_name(TimeOfDay::speed_index(240)) == "1 min = 4 hours");
    CHECK(TimeOfDay::speed_name(TimeOfDay::speed_index(10)) == "1 min = 10 min");
}

// The courses lit for their own evening (CourseCycle): brighter by day under another course's sky, their own light and sky at
// their hour, dark at night, and no jump between.
TEST(time_of_day_courses_with_a_cycle_of_their_own) {
    CHECK(course_cycle("trialmt") == nullptr && course_cycle("hongkong_gt4") == nullptr);
    for (const char* name : {"laguna", "motegi_gt4", "motegi_east_gt4", "motegi_west_gt4", "sarthe_gt4"}) {
        const CourseCycle* c = course_cycle(name);
        CHECK(c != nullptr);
        if (!c) continue;
        CHECK(TimeOfDay::at(23, c).scenery[0] < 0.6f && TimeOfDay::at(23, c).lamps == 1.0f);
        if (c->day_sky) {
            CHECK(TimeOfDay::at(13, c).own_sky == 0.0f && TimeOfDay::at(13, c).sun == 0.0f);
            CHECK(TimeOfDay::at(c->hour, c).own_sky > 0.95f);
            const TodLook own = TimeOfDay::at(c->hour, c);
            for (size_t k = 0; k < 3; ++k) {
                CHECK(TimeOfDay::at(13, c).scenery[k] > 1.0f);
                CHECK(near(own.sky[k] * own.own_sky_tint[k], 1.0f, 1e-3f));
                if (c->own_light) CHECK(near(own.scenery[k], 1.0f, 1e-3f));
            }
        } else {
            CHECK(TimeOfDay::at(13, c).own_sky == 1.0f);
        }
        for (float h = 0; h < 24; h += 0.02f) {
            const TodLook a = TimeOfDay::at(h, c), b = TimeOfDay::at(h + 0.02f, c);
            CHECK(max_step(a, b) < 0.06f && std::fabs(a.own_sky - b.own_sky) < 0.06f);
        }
    }
}

// The floodlights (race/flood_lamps.h): none by day, at most what a view takes, and no lamp jumps as the camera moves.
TEST(time_of_day_floodlights) {
    CHECK(flood_lamps("laguna").empty() && flood_lamps("trialmt").empty());
    for (const char* name : {"motegi_gt4", "motegi_east_gt4", "motegi_west_gt4", "oval_gt4", "sarthe_gt4", "sarthe_old_gt4"}) {
        const auto all = flood_lamps(name);
        CHECK(all.size() >= 20 && flood_glows(all).size() == all.size());
        CHECK(near_floods(all, all[0].pos, 0).empty());
        auto strength_at = [&](const render::Vec3& eye, const render::Vec3& lamp) {
            for (const auto& f : near_floods(all, eye, 1))
                if (render::length(f.pos - lamp) < 0.01f) return f.strength;
            return 0.0f;
        };
        for (float x = -300; x < 300; x += 1.0f) {
            const render::Vec3 a = all[0].pos + render::Vec3{x, 0, x * 0.5f}, b = a + render::Vec3{1, 0, 0.5f};
            CHECK(near_floods(all, a, 1).size() <= size_t(render::DrawOptions::kMaxFloods));
            for (const auto& f : all) CHECK(std::fabs(strength_at(a, f.pos) - strength_at(b, f.pos)) < 0.1f);
        }
    }
}
