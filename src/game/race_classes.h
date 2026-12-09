#pragma once

// Race Edition's car classes (docs/race-edition/CLASSES.md): every car's performance class (Road X .. D by power to
// weight, race cars by their series) and its theme (JDM Sports, Tuner, ...), and its balance of performance within the
// class (ballast and a power limit). The data is race_classes.ini, built into the game; a classes.ini in the user data
// folder replaces it, so classes and balance change without a rebuild.

#include "base/bytes.h"

#include <string>
#include <string_view>
#include <vector>

namespace gt3r::game {

struct RaceClass {
    std::string id, name, group; // group: road, race, rally, one-make, open
};
struct RaceTheme {
    std::string id, name;
};
struct CarClassEntry {
    std::string class_id, theme_id;
    s16 ballast_kg = 0;  // added to the car's weight in a balanced race
    u16 power_pm = 1000; // its engine's power, per mille of the car as built
};

class RaceClasses {
public:
    // Parses the classes file (race_classes.ini's format); lines it cannot read are skipped and logged.
    static RaceClasses parse(std::string_view text);

    const std::vector<RaceClass>& classes() const { return classes_; }
    const std::vector<RaceTheme>& themes() const { return themes_; }
    const RaceClass* find_class(std::string_view id) const;
    const RaceTheme* find_theme(std::string_view id) const;
    // A car's entry by its label (a mod car's "mod:<label>" too); null: no class.
    const CarClassEntry* car(std::string_view label) const;
    size_t car_count() const { return cars_.size(); }

private:
    std::vector<RaceClass> classes_;
    std::vector<RaceTheme> themes_;
    std::vector<std::pair<std::string, CarClassEntry>> cars_; // sorted by label
};

// The game's classes: `user_file` (the data folder's classes.ini) when it exists and reads, else the built-in file.
// Loaded once, on first use, or again with reload().
const RaceClasses& race_classes();
void set_race_classes_file(std::string user_file);
void reload_race_classes();
// The built-in file's text.
std::string_view builtin_race_classes();

} // namespace gt3r::game
