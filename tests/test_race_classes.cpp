// Race Edition's car classes (game/race_classes.h): the built-in file, a user's file, and a balanced car in a race record.
// No game data.

#include "test_framework.h"

#include "game/opponent_mix.h"
#include "game/race_classes.h"
#include "sim/exact/race_record.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace gt3r;
namespace ex = gt3r::sim::exact;

TEST(race_classes_builtin) {
    const game::RaceClasses rc = game::RaceClasses::parse(game::builtin_race_classes());
    CHECK(rc.classes().size() == 24); // (Group B, the BMW 320i Cup and Formula Gran Turismo: GT4 cars only)
    CHECK(rc.themes().size() == 12);
    CHECK(rc.car_count() >= 230); // 188 cars and their copies
    std::set<std::string> used;
    bool themes_known = true;
    for (const game::RaceClass& c : rc.classes())
        CHECK(c.group == "road" || c.group == "race" || c.group == "rally" || c.group == "one-make" || c.group == "open");
    // Every car's theme is a theme, or (a race car) its class.
    for (const char* l : {"rx7_rz_00", "castrol_supra_00", "r34_gtr_rtune_00", "cerbera_speed12_00", "impreza_wrc_99",
                          "rx7_rz_00_ext", "s2000_e_99_ext", "rx7_lm_race_00"}) {
        const game::CarClassEntry* e = rc.car(l);
        CHECK(e != nullptr);
        if (!e) continue;
        used.insert(e->class_id);
        themes_known = themes_known && (rc.find_theme(e->theme_id) || rc.find_class(e->theme_id));
    }
    CHECK(themes_known);
    CHECK(rc.car("rx7_rz_00")->class_id == "road_s" && rc.car("rx7_rz_00")->theme_id == "jdm_sports"); // (by its pace)
    CHECK(rc.car("r34_gtr_rtune_00")->theme_id == "tuner");
    CHECK(rc.car("rx7_lm_race_00")->class_id == "gt500");
    CHECK(rc.car("cerbera_speed12_00")->class_id == "gt1_road");
    CHECK(rc.car("rx7_rz_00_ext")->class_id == rc.car("rx7_rz_00")->class_id);
    CHECK(rc.car("sample001") == nullptr);
}

TEST(race_classes_user_file) {
    const game::RaceClasses rc = game::RaceClasses::parse("[classes]\n"
                                                          "a = Class A | road\n"
                                                          "[themes]\n"
                                                          "t = Theme\n"
                                                          "[cars]\n"
                                                          "car1 = a, t, 40, 97.5 ; a comment\n"
                                                          "car2 = a, t\n"
                                                          "car3 = nowhere, t\n" // (no such class: skipped)
                                                          "car2 = a, t, -10\n"); // (a later line wins)
    CHECK(rc.car_count() == 2);
    CHECK(rc.car("car1")->ballast_kg == 40 && rc.car("car1")->power_pm == 975);
    CHECK(rc.car("car2")->ballast_kg == -10 && rc.car("car2")->power_pm == 1000);
    CHECK(rc.car("car3") == nullptr);
}

// A balanced car's ballast and power in a race record (version 11, only when a car has them).
TEST(race_record_balance) {
    ex::RaceRecord r;
    r.entries.resize(2);
    r.pads.assign(r.entries.size(), {});
    CHECK(r.serialize()[4] < 11);
    r.entries[1].ballast_kg = 35, r.entries[1].power_pm = 962;
    const Bytes file = r.serialize();
    CHECK(file[4] == 11);
    const ex::RaceRecord y = ex::RaceRecord::parse(file);
    CHECK(y.entries[1].ballast_kg == 35 && y.entries[1].power_pm == 962);
    CHECK(!y.entries[0].has_bop());
}

// A mod car's class: a race or rally car's is its mod's own, a road car has a road class too.
TEST(race_classes_added_car) {
    const game::RaceClasses rc = game::RaceClasses::parse(game::builtin_race_classes());
    game::AddedCar c;
    auto is = [&](const char* id, const char* theme, const char* pack) {
        const auto e = game::class_for_added_car(rc, c);
        const bool ok = e && e->class_id == id && e->theme_id == theme && e->pack == pack && e->ballast_kg == 0 && e->power_pm == 1000;
        if (!ok) std::printf("  %s, %s (not %s, %s)\n", e ? e->class_id.c_str() : "none", e ? e->theme_id.c_str() : "", id, theme);
        return ok;
    };
    c.donor = "arta_nsx_00", c.pack = "gt-pack", c.category = 1, c.kg_per_ps = 2.2f, c.year = 2019;
    CHECK(is("mod:gt-pack", "mod:gt-pack", "mod:gt-pack"));
    c.class_id = "gt500"; // (the game's race classes are its own cars')
    CHECK(is("mod:gt-pack", "mod:gt-pack", "mod:gt-pack"));
    c.class_id.clear(), c.category = 2;
    CHECK(is("mod:gt-pack", "mod:gt-pack", "mod:gt-pack"));
    c.category = -1; // (its donor's kind)
    CHECK(is("mod:gt-pack", "mod:gt-pack", "mod:gt-pack"));
    c.pack.clear();
    CHECK(!game::class_for_added_car(rc, c));
    c.pack = "gt-pack", c.category = 0, c.kg_per_ps = 6.6f; // (a road car made from a race car)
    CHECK(game::class_for_added_car(rc, c)->class_id == "road_c");
    c = {.donor = "rx7_rz_00", .pack = "p", .category = 0, .kg_per_ps = 4.6f};
    CHECK(is("road_a", "jdm_sports", "mod:p"));
    c.concept_car = true;
    CHECK(is("road_a", "concept_cars", "mod:p"));
    c.class_id = "road_x", c.theme_id = "tuner";
    CHECK(is("road_x", "tuner", "mod:p"));
    c.class_id = "none";
    CHECK(is("mod:p", "mod:p", "mod:p"));

    // The game's classes have them, named after their mods, until the next database's.
    game::set_mod_titles({{"p", "My Pack"}, {"made", ""}});
    game::set_added_cars({{"a_mod_car", {.donor = "rx7_rz_00", .pack = "p", .category = 0, .kg_per_ps = 4.6f}},
                          {"a_mod_racer", {.donor = "arta_nsx_00", .pack = "p", .category = 1, .kg_per_ps = 2.2f}},
                          {"rx7_rz_00", {.class_id = "road_d", .pack = "made"}}});
    const game::RaceClasses& all = game::race_classes();
    CHECK(all.car("a_mod_car") && all.car("a_mod_car")->class_id == "road_a" && all.car("a_mod_car")->pack == "mod:p");
    CHECK(all.car("rx7_rz_00")->class_id == "road_s" && all.car("rx7_rz_00")->pack.empty()); // (a listed car's own line)
    CHECK(all.classes().size() == rc.classes().size() + 1 && all.find_class("mod:p") && all.find_class("mod:p")->group == "mod");
    CHECK(game::group_name("mod:p") == "My Pack" && game::group_name("theme:mod:p") == "My Pack");
    CHECK(game::is_mod_key("mod:p") && game::is_mod_key("theme:mod:p") && !game::is_mod_key("road_a"));
    // In a race between groups a mod's road car is its mod's when that races, else its road class's.
    CHECK(game::group_key_in("a_mod_car", {"road_a", "gt500"}, false) == "road_a");
    CHECK(game::group_key_in("a_mod_car", {"road_a", "mod:p"}, false) == "mod:p");
    CHECK(game::group_key_in("a_mod_car", {"theme:mod:p"}, true) == "theme:mod:p");
    CHECK(game::in_group(*all.car("a_mod_car"), "mod:p") && game::in_group(*all.car("a_mod_car"), "road_a"));
    CHECK(!game::in_group(*all.car("a_mod_racer"), "gt500"));
    // A class of several groups: its key, its cars, its name.
    const std::string mix = game::mix_key({{"mod:p", "gt500"}, false}), even = game::mix_key({{"theme:mod:p", "theme:tuner"}, true});
    CHECK(mix == "mix:mod:p|gt500" && even == "theme:evenmix:mod:p|tuner" && game::mix_key({{"gt500"}, true}) == "gt500" && game::mix_key({}).empty());
    CHECK(game::is_mix_key(mix) && game::is_mix_key(even) && game::is_theme_key(even) && !game::is_mix_key("mod:p") && !game::is_mod_key(mix));
    CHECK((game::mix_of(mix).groups == std::vector<std::string>{"mod:p", "gt500"}) && !game::mix_of(mix).even);
    CHECK((game::mix_of(even).groups == std::vector<std::string>{"theme:mod:p", "theme:tuner"}) && game::mix_of(even).even);
    CHECK(game::mix_of("gt500").groups.size() == 1 && game::mix_of("").groups.empty() && game::mix_of("mix:").groups.empty());
    CHECK(game::in_group(*all.car("a_mod_racer"), mix) && game::in_group(*all.car("arta_nsx_00"), mix) && !game::in_group(*all.car("rx7_rz_00"), mix));
    CHECK(game::group_key_in("a_mod_racer", {"gt300", mix}, false) == mix && game::group_key_in("arta_nsx_00", {"gt300", mix}, false) == mix);
    CHECK(game::group_key_in("a_mod_car", {"road_a", mix}, false) == mix && game::group_key_in("rx7_rz_00", {"gt300", mix}, false) == "road_s");
    CHECK(game::group_key_in("a_mod_racer", {even}, true) == even && game::group_key_in("a_mod_racer", {mix, "mod:p"}, false) == "mod:p");
    CHECK(game::group_key_in("a_mod_racer", {"mix:mod:p|gt300", mix}, false) == game::group_key_in("a_mod_racer", {mix, "mix:mod:p|gt300"}, false));
    CHECK(game::is_known_group(mix) && game::is_known_group("mix:mod:gone|gt500") && !game::is_known_group("mix:mod:gone|mod:lost") && !game::is_known_group(""));
    CHECK(game::group_name(mix) == "My Pack + " + game::group_name("gt500") && game::group_name("mix:mod:gone|gt500") == game::group_name("gt500"));
    game::set_mod_titles({{"p", "Audi 90 IMSA GTO '89"}, {"q", "Mazda RX-7 imsa gto (GT4)"}, {"r", "Ford"}});
    game::set_added_cars({{"a", {.donor = "arta_nsx_00", .pack = "p", .category = 1}}, {"b", {.donor = "arta_nsx_00", .pack = "q", .category = 1}},
                          {"c", {.donor = "arta_nsx_00", .pack = "r", .category = 1}}});
    CHECK(game::group_name("mix:mod:p|mod:q") == "IMSA GTO" && game::group_name("mix:mod:p|mod:q|mod:r") == "Audi 90 IMSA GTO + 2 more");
    // The classes mod cars shared before.
    CHECK(game::is_dropped_group("gt3") && game::is_dropped_group("theme:nascar") && !game::is_dropped_group("gt500"));
    game::set_added_cars({});
    game::set_mod_titles({});
    CHECK(!game::race_classes().car("a_mod_car") && !game::race_classes().find_class("mod:p"));
}

// Opponents from chosen groups (Quick race's Custom): the shares, no repeats before a group is used up, the same again.
TEST(opponent_mix) {
    auto counts = [](const std::vector<int>& cars, int places, bool even) {
        std::vector<int> n(cars.size(), 0);
        for (int g : game::share_places(cars, places, even)) ++n[size_t(g)];
        return n;
    };
    CHECK((counts({13, 1, 1, 1}, 31, false) == std::vector<int>{25, 2, 2, 2}));
    CHECK((counts({13, 1, 1, 1}, 31, true) == std::vector<int>{8, 8, 8, 7}));
    CHECK((counts({1, 13, 0}, 2, false) == std::vector<int>{1, 1, 0})); // (each a place first)
    CHECK((counts({1, 13, 5}, 1, false) == std::vector<int>{0, 1, 0}));
    CHECK(game::share_places({0, 0}, 5, false).empty() && game::share_places({}, 5, true).empty());
    std::vector<std::vector<int>> groups(2);
    for (int i = 0; i < 13; ++i) groups[0].push_back(i);
    for (int i = 10; i < 30; ++i) groups[1].push_back(i); // (three cars in both)
    for (u32 seed = 0; seed < 40; ++seed) {
        const auto cars = game::mix_opponents(groups, 20, 31, true, seed);
        CHECK(cars.size() == 31);
        std::map<int, int> used;
        for (int k = 0; k < 20; ++k) ++used[cars[size_t(k)].car];
        CHECK(used.size() == 20); // (10 of each, no car twice)
        for (const game::MixedCar& c : cars) CHECK(std::count(groups[size_t(c.group)].begin(), groups[size_t(c.group)].end(), c.car) == 1);
    }
    auto labels = [&](u32 seed) {
        std::vector<int> v;
        for (const auto& c : game::mix_opponents(groups, 24, 31, true, seed)) v.push_back(c.car);
        return v;
    };
    CHECK(labels(3) == labels(3) && labels(3) != labels(4));
    CHECK(game::mix_opponents({{}, {}}, 5, 5, false, 1).empty());
}
