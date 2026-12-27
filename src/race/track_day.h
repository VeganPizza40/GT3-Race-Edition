#pragma once

// Race Edition's Track Day: what one day keeps while the player changes car, traffic or the time of day (each a new session
// on the same course): every car's best lap and laps, the time on track, and what the race screen asks the page to do next.
// Never saved: a day ends when the player leaves it.

#include "base/bytes.h"

#include <string>
#include <vector>

namespace gt3r::race {

class TrackDayLog {
public:
    static constexpr u32 kNoTime = 0x157529FF; // (sim::exact::kNoTime)
    struct Entry {
        std::string label; // the car
        int paint = 0;
        bool you = false;
        u32 best = kNoTime; // ms
        int laps = 0;
    };
    struct Car {
        std::string label;
        int paint = 0;
    };
    // What follows the race screen: nothing (the day is over), another car, other traffic, or the same again (a new time of day).
    enum class Next { End, Car, Traffic, Again };

    // A session begins: the player's car, then the others in the race's order. A car that was here before (the same car and
    // colour) goes on with its line.
    void begin(const Car& you, const std::vector<Car>& others);
    // Car k of the session (0 the player) as the session has it now: its best lap and laps of this session.
    void update(size_t k, u32 best, int laps);
    // The session's time on track so far (s).
    void clock(double s) { session_s_ = s; }
    void finish(); // the session's own figures become the day's

    const std::vector<Entry>& entries() const { return entries_; }
    // The cars with a timed lap, the fastest first (indices into entries()).
    std::vector<int> board() const;
    int line_of(size_t k) const { return k < line_.size() ? line_[k].entry : -1; } // car k's line
    int your_laps() const;                                                          // in every car
    double seconds() const { return before_s_ + session_s_; }

    Next next = Next::End;
    int tires = 5;       // the set the player is on (a tire type)
    bool manual = false; // the gearbox as last left
    int asm_on = -1, tcs_on = -1; // the aids as switched in the pits, for the rest of the day (-1: the options')
    float hour = -1;     // the clock as the session ended (-1: the course's own time)
    int time_pick = -1;  // Next::Again: the time of day chosen in the pits (race::TimeOfDay's index)

private:
    struct Line {
        int entry = -1;
        u32 best = kNoTime; // the entry's before the session
        int laps = 0;
    };
    std::vector<Entry> entries_;
    std::vector<Line> line_;
    double before_s_ = 0, session_s_ = 0;
};

} // namespace gt3r::race
