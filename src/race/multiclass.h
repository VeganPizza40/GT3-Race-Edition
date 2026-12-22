#pragma once

// Race Edition's multiclass races (docs/race-edition/PHASE5.md 5.1): up to four race classes in one field. Each entry
// (0 the player, k opponent k - 1) is in a class; the classes are in grid order, the fastest first. The race HUD's
// position counts the player's class only, and the gaps at the timing points are to the player's class's cars:
//   - races: the class's leader through the point (leading: the class's second), as race::PassingOrder keeps them;
//   - qualifying: the class's pole lap, its splits (ClassPoles).

#include "base/bytes.h"
#include "race/lap_events.h"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace gt3r::race {

class Multiclass {
public:
    static constexpr int kMaxClasses = 4;

    Multiclass() = default;
    // `order`: the race's class keys in grid order (2..4 of them; fewer: no multiclass); `entry_keys`: each entry's class
    // key (an entry whose class is not in `order` joins the last class); `names`: the classes' names (as `order`).
    Multiclass(const std::vector<std::string>& order, const std::vector<std::string>& names,
               const std::vector<std::string>& entry_keys);

    // Two players on one screen: player 2's entry, after the opponents' (unset: as the player's).
    void set_second(int entry) { second_ = entry; }
    bool active() const { return classes() > 1; }
    int classes() const { return int(names_.size()); }
    const std::string& name(int cls) const { return names_[size_t(cls)]; }
    // A car (Standing::car: -1 the player, k opponent k; -2 the second player, as the player) its class; -1 unknown.
    int of_car(int car) const;
    int size(int cls) const;
    // `order`: the cars in race order (Standing::car). The car's place in its class (1 ..; 0 not in the order).
    int class_place(std::span<const int> order, int car) const;
    // The car at class place `place` (1 ..) of `cls` in `order`.
    std::optional<int> car_at(std::span<const int> order, int cls, int place) const;
    // The grid after a qualifying: the classes in blocks in grid order, each by best lap (`best` by entry, no time
    // slowest, equal times in entry order). Entry k's grid slot.
    std::vector<int> grid(std::span<const u32> best) const;

private:
    std::vector<std::string> names_;
    std::vector<int> entry_class_; // by entry
    int second_ = 0;
};

// Qualifying with classes: each class's pole lap (its fastest lap and the lap's splits), and every car's splits on the
// lap it is running, from the cars' timing point crossings.
class ClassPoles {
public:
    static constexpr int kPoints = PassingOrder::kPoints;
    void reset(int classes, int entries);
    bool fits(int classes, int entries) const { return int(pole_.size()) == classes && int(running_.size()) == entries; }
    // Car `entry` passes split point `point` (a split, not the line) at `ms` into its lap.
    void split(int entry, int point, long long ms);
    // Car `entry` of class `cls` ends a lap of `ms`; `counts`: the lap counts for qualifying (no course-out). Returns
    // whether it is the class's new pole.
    bool lap(int entry, int cls, long long ms, bool counts);
    // The class's pole: its lap (ms, < 0 none), its split at a point (< 0 none), the entry that set it (-1 none).
    long long pole_lap(int cls) const { return cls >= 0 && cls < int(pole_.size()) ? pole_[size_t(cls)].lap : -1; }
    long long pole_split(int cls, int point) const;
    int pole_entry(int cls) const { return cls >= 0 && cls < int(pole_.size()) ? pole_[size_t(cls)].entry : -1; }

private:
    struct Lap {
        long long lap = -1;
        std::array<long long, kPoints> split{-1, -1, -1, -1};
        int entry = -1;
    };
    std::vector<Lap> pole_;    // by class
    std::vector<Lap> running_; // by entry: this lap's splits
};

} // namespace gt3r::race
