#pragma once

// Time of day (ours, not GT3's): a day course drawn at another time of day, fixed or moving
// with the race clock. GT3 bakes each course's light into its file (docs/formats/course.md
// "Lighting"), so this does not relight the scenery: it grades it. The scenery, the backdrop
// and the sky are multiplied by colours that follow the hour, the cars' light by their
// brightness, the sun's disc and glare fade out below the horizon, and the cars' lamp glows
// (GT3's night-course lamp pass) fade in after sunset. Night and dusk courses keep their own
// look. Set from Quick race's custom race ("Time of day", "Time speed"), or GT3R_RACE's tod= / tod_speed=.
// docs/dev/RACE.md "Time of day (ours)".

#include "base/bytes.h"

#include <array>
#include <string>

namespace gt3r::race {

struct TodLook {
    std::array<float, 3> scenery{1, 1, 1}; // the course's scenery, billboards and pylons
    std::array<float, 3> sky{1, 1, 1};     // sky domes and the backdrop
    std::array<float, 3> car{1, 1, 1};     // the cars' light (colour)
    float sun = 1;                         // the sun disc and glare
    float lamps = 0;                       // the cars' lamp glows, 0..1
    float car_brightness() const;          // the luminance of `car`
    // A course with an evening light of its own (CourseCycle): how much of its own sky shows over the day sky, that sky's
    // colour on top of `sky`, and what `scenery` holds of the course's correction (the smoke goes without it).
    float own_sky = 1;
    std::array<float, 3> own_sky_tint{1, 1, 1}, gain{1, 1, 1};
};

// Ours: a course GT3 or GT4 lit for its own hour that the clock can still change. Its scenery's baked light is taken back to
// a day course's by a colour, and by day another course's sky stands in for its own, which returns around its own hour.
struct CourseCycle {
    const char* course;
    const char* day_sky;            // the course whose sky it has by day (null: its own is a day sky)
    float hour;                     // the hour its own sky and light show
    std::array<float, 3> scenery;   // its baked light -> midday's
    std::array<float, 3> car;       // its car lights -> midday's
    bool own_light;                 // at its hour its light is just as it was made (a sunset); else the day's keys go on over it
};

const CourseCycle* course_cycle(const std::string& course); // null: none

class TimeOfDay {
public:
    // The named start times the menu offers, `index` 0 = the course's own (off).
    static constexpr int kTimes = 9;
    static const char* time_name(int index);   // "Track", "Dawn", ...
    static const char* time_key(int index);    // "track", "dawn", ... (config.ini)
    static float time_hour(int index);         // the hour of a named time (-1: the course's own)
    static int time_index(const std::string& key); // 0 when unknown
    // Time speeds: race seconds to clock seconds (0 = the clock stands still).
    static constexpr int kSpeeds = 7;
    static int speed_value(int index); // 0, 10, 30, 60, 120, 240, 480
    static int speed_index(int value); // nearest
    static std::string speed_name(int index);

    // start_hour < 0: off, unless speed > 0 (then the clock starts at midday).
    void configure(float start_hour, float speed);
    // Turned off for a course with its own time of day (night or dusk).
    void disable() { active_ = false; }
    bool active() const { return active_; }
    bool moving() const { return active_ && speed_ > 0; }
    float start_hour() const { return start_; }
    float speed() const { return speed_; }
    // The hour (0..24) after `race_seconds` of the race clock.
    float hour(double race_seconds) const;
    TodLook look(double race_seconds) const { return at(hour(race_seconds), cycle_); }
    void set_cycle(const CourseCycle* c) { cycle_ = c; }
    // The look at an hour of the day.
    static TodLook at(float hour, const CourseCycle* cycle = nullptr);
    // Whether a course (its file) has a time of day of its own, which this leaves alone: evening or night car models, course
    // lamps, or a point-light course (RaceScreen's setup goes by the same).
    static bool course_has_own(ByteSpan course_file);
    static bool course_fixed(const std::string& course, ByteSpan course_file) { return !course_cycle(course) && course_has_own(course_file); }

private:
    bool active_ = false;
    float start_ = 12, speed_ = 0;
    const CourseCycle* cycle_ = nullptr;
};

} // namespace gt3r::race
