// Race Edition's car classes (game/race_classes.h): the built-in file, a user's file, and a balanced car in a race record.
// No game data.

#include "test_framework.h"

#include "game/race_classes.h"
#include "sim/exact/race_record.h"

#include <set>
#include <string>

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
