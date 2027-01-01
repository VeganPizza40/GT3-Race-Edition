#pragma once

// Race Edition's car classes (docs/race-edition/CLASSES.md): every car's performance class (Road X .. D by power to
// weight, race cars by their series) and its theme (JDM Sports, Tuner, ...), and its balance of performance within the
// class (ballast and a power limit). The data is race_classes.ini, built into the game; a classes.ini in the user data
// folder replaces it, so classes and balance change without a rebuild.

#include "base/bytes.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gt3r::game {

struct RaceClass {
    std::string id, name, group; // group: road, race, rally, one-make, open; mod (a mod's cars, kModKey)
};
struct RaceTheme {
    std::string id, name;
};
struct CarClassEntry {
    std::string class_id, theme_id;
    s16 ballast_kg = 0;  // added to the car's weight in a balanced race
    u16 power_pm = 1000; // its engine's power, per mille of the car as built
    std::string pack;    // a mod car: its mod's class id (kModKey); class_id too, but for a road car, which has a road class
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
    // Adds a mod's class (once).
    void add_mod_class(const std::string& id, const std::string& name);
    // Adds cars the file does not list (a listed car's own line wins, with the added one's mod).
    void add_cars(const std::vector<std::pair<std::string, CarClassEntry>>& cars);

private:
    std::vector<RaceClass> classes_;
    std::vector<RaceTheme> themes_;
    std::vector<std::pair<std::string, CarClassEntry>> cars_; // sorted by label
};

// A multiclass race's groups (Race Edition): race classes, or themes ("Tuner vs American Muscle"). A theme group's key is
// "theme:" and the theme's id (a race car's theme is its class's id: its series).
inline constexpr std::string_view kThemeKey = "theme:";
inline bool is_theme_key(std::string_view key) { return key.substr(0, kThemeKey.size()) == kThemeKey; }
// A mod's cars are a class, and a theme, of their own, named after the mod: "mod:" and the mod's id. The game's race and
// rally classes are its own cars' alone; a mod's road cars are in the road classes as well.
inline constexpr std::string_view kModKey = "mod:";
inline bool is_mod_key(std::string_view key) {
    if (is_theme_key(key)) key.remove_prefix(kThemeKey.size());
    return key.substr(0, kModKey.size()) == kModKey;
}
// A class of a multiclass race made of several groups: "mix:" ("evenmix:": its places shared evenly between them) and the
// groups' keys joined by '|'; of themes, "theme:" before it and the keys without theirs.
inline constexpr std::string_view kMixKey = "mix:", kEvenMixKey = "evenmix:";
struct GroupMix {
    std::vector<std::string> groups; // whole keys ("theme:..." of a race by themes)
    bool even = false;
};
bool is_mix_key(std::string_view key);
// A key's groups: a mix's, else the key itself ("": none).
GroupMix mix_of(std::string_view key);
// The key of these groups together (one: its own).
std::string mix_key(const GroupMix& m);
// Whether a group of the key is there now.
bool is_known_group(std::string_view key);
// A car's group key in a race by classes or by themes; "" none.
std::string group_key(const CarClassEntry& e, bool themes);
std::string group_key(std::string_view label, bool themes);
// The same in a race between `groups` (mixes among them): its mod's when that is one of them, whatever road class it has.
std::string group_key_in(const CarClassEntry& e, const std::vector<std::string>& groups, bool themes);
std::string group_key_in(std::string_view label, const std::vector<std::string>& groups, bool themes);
// Whether a car is one of a group's: its class, its theme or its mod.
bool in_group(const CarClassEntry& e, std::string_view key);
// The classes that were for mod cars before each mod had its own ("gt3", "nascar" ...), in races saved then.
bool is_dropped_group(std::string_view key);
// A group's name (a class's or a theme's; a race series theme: its class's name), the key itself when unknown. A mix's:
// the words its groups' names share ("IMSA GTO"), else their names.
std::string group_name(std::string_view key);

// The game's classes: `user_file` (the data folder's classes.ini) when it exists and reads, else the built-in file.
// Loaded once, on first use, or again with reload().
const RaceClasses& race_classes();
void set_race_classes_file(std::string user_file);
void reload_race_classes();

// What a mod car says of itself, for its class.
struct AddedCar {
    std::string class_id, theme_id; // [car] class, theme (a road class and a theme; "": found from the rest; class "none": no road class)
    std::string donor;              // the disc car it is made from ("" for an exported car)
    std::string pack;               // the mod it came in ("": none, the game's own)
    int category = 0;               // 0 road, 1 race, 2 rally, -1 its donor's kind
    bool concept_car = false;
    int year = 0;
    float kg_per_ps = 0;            // 0: unknown
};
// An added car's class and theme. A race or rally car's: its mod's. A road car's: its own when it names a known one, else
// the road class whose cars' power to weight is nearest (its donor's when that is unknown), and its mod's besides. nullopt: none. No balance: as built.
std::optional<CarClassEntry> class_for_added_car(const RaceClasses& classes, const AddedCar& car);
// The mods' titles by id, which name their cars' classes ("": the game's own cars, in no mod's class); a mod not listed
// goes by its id. Before set_added_cars.
void set_mod_titles(std::vector<std::pair<std::string, std::string>> titles);
// The mod cars of the database loaded last, in place of those before (CarDatabase::load); race_classes() has them.
void set_added_cars(std::vector<std::pair<std::string, AddedCar>> cars);
// The built-in file's text.
std::string_view builtin_race_classes();

} // namespace gt3r::game
