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
    CHECK(rc.classes().size() == 31); // (Group B, the BMW 320i Cup and Formula Gran Turismo: GT4 cars only)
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

// A mod car's class: its own, else its donor's while its power to weight fits, else the nearest of its kind.
TEST(race_classes_added_car) {
    const game::RaceClasses rc = game::RaceClasses::parse(game::builtin_race_classes());
    game::AddedCar c;
    auto is = [&](const char* id, const char* theme) {
        const auto e = game::class_for_added_car(rc, c);
        const bool ok = e && e->class_id == id && e->theme_id == theme && e->ballast_kg == 0 && e->power_pm == 1000;
        if (!ok) std::printf("  %s, %s (not %s, %s)\n", e ? e->class_id.c_str() : "none", e ? e->theme_id.c_str() : "", id, theme);
        return ok;
    };
    c.donor = "arta_nsx_00", c.category = 1, c.kg_per_ps = 2.2f, c.year = 2004;
    CHECK(is("gt500", "gt500"));
    c.year = 2019; // (since GT3 began)
    CHECK(is("gt3", "gt3"));
    struct Named {
        const char *name, *id;
        float k;
        int year;
    };
    // (names of mods on gtmods.site, all made from the NSX)
    for (const Named& n : std::initializer_list<Named>{{"911 GT3 R rennsport '23", "gt3", 2.11f, 2023}, {"720S GT3 '19", "gt3", 2.23f, 2019},
             {"TF Sport Covette C8R", "gt3", 2.33f, 2024}, {"Corvette C8.R GT3", "gt3", 2.3f, 2024}, {"992 LMGT3 Manthey", "gt3", 2.2f, 2024},
             {"R8 LMS Evo", "gt3", 2.11f, 2020}, {"Corvette C8.R GTLM", "gt2_gts", 2.4f, 2020}, {"M3 GT2 (E92)", "gt2_gts", 2.4f, 2009},
             {"911 GT3 Cup '11", "other_cups", 2.67f, 2011},
             {"850i (GT3R)", "gt500", 2.3f, 1991}, {"300ZX GT500", "gt500", 2.2f, 1994}, {"NSX GT300", "gt500", 2.2f, 2000},
             {"Mustang Turbo IMSA GTO '89", "imsa_gto", 1.76f, 1989}, {"Cutlass Supreme Trans-Am '92", "imsa_gto", 1.9f, 1992},
             {"S60R BTCC", "super_touring", 3.47f, 2003}, {"156 STCC", "super_touring", 3.2f, 2001}, {"Lumina NASCAR", "nascar", 2.1f, 1990},
             {"Abt Audi TT-R Touring Car", "touring_cars", 2.3f, 2002}, {"Commodore VT V8 Supercar", "touring_cars", 2.2f, 1999},
             {"Reynard CART '01", "indycar", 0.8f, 2001}, {"V8 IndyCar", "indycar", 1.0f, 2011}, {"R8C Le Mans '99", "le_mans_prototypes_gt1", 1.48f, 1999},
             {"LMP01 Evo", "le_mans_prototypes_gt1", 1.48f, 2003}, {"McLaren F1 GTR '95", "le_mans_prototypes_gt1", 1.7f, 1995},
             {"Espace F1", "unlimited", 1.6f, 1995}, {"P34 F1 '76", "historic_f1", 1.2f, 1976}, {"Excel X3 Cup Car", "other_cups", 9.0f, 1995},
             {"Fusca Copa", "other_cups", 4.65f, 1977}}) {
        c.name = n.name, c.kg_per_ps = n.k, c.year = n.year;
        CHECK(is(n.id, n.id));
    }
    // (the series a mod is named after says it of its cars whose own names name none)
    c.name = "Lumina No. 51 Mello Yello", c.pack = "NASCAR", c.kg_per_ps = 2.56f, c.year = 1990;
    CHECK(is("nascar", "nascar"));
    c.name = "Impala SS No. 39 U.S. Army", c.pack = "nascar-mod-pack", c.kg_per_ps = 1.85f, c.year = 2010;
    CHECK(is("nascar", "nascar"));
    c.name = "720S GT3 '19", c.kg_per_ps = 2.23f, c.year = 2019;
    CHECK(is("gt3", "gt3"));
    c.name = "Lumina", c.pack = "gt3-car-pack", c.kg_per_ps = 2.56f, c.year = 1990; // (the game's name)
    CHECK(is("gt500", "gt500"));
    c.pack.clear();
    c.name = "312/67", c.donor = "mclaren_mp4_5b", c.kg_per_ps = 1.33f, c.year = 1967; // (made from a Formula car)
    CHECK(is("historic_f1", "historic_f1"));
    c.donor = "arta_nsx_00", c.kg_per_ps = 2.2f, c.year = 2019;
    CHECK(game::mentions_jgtc("Supra (JGTC) '99") && game::mentions_jgtc("silvia_jgtc99") && !game::mentions_jgtc("JGT Supra"));
    c.jgtc = true; // (GT500 or GT300, whatever else it says and is made from)
    CHECK(is("gt500", "gt500"));
    c.kg_per_ps = 1.4f;
    CHECK(is("gt500", "gt500"));
    c.year = 1999;
    c.kg_per_ps = 3.6f, c.donor = "viper_gtsr_oreca_00";
    CHECK(is("gt300", "gt300"));
    c.name = "Silvia GT300", c.kg_per_ps = 2.8f; // (the class it names, when it could be)
    CHECK(is("gt300", "gt300"));
    c.jgtc = false, c.kg_per_ps = 2.2f, c.donor = "arta_nsx_00";
    c.name = "911 GT3", c.category = 0; // (a road car's name says nothing)
    CHECK(game::class_for_added_car(rc, c)->class_id != "gt3");
    c.name = "NSX GT300", c.category = 1; // (too quick for it)
    CHECK(is("gt500", "gt500"));
    c.name.clear();
    c.kg_per_ps = 4.0f; // (slower than its donor's class)
    CHECK(is("gt300", "gt300"));
    c.kg_per_ps = 0.7f, c.year = 2019;
    CHECK(is("formula_gt", "formula_gt"));
    c.kg_per_ps = 2.2f, c.year = 2004, c.category = -1; // (its donor's kind)
    CHECK(is("gt500", "gt500"));
    c.category = 0, c.kg_per_ps = 6.6f;
    CHECK(game::class_for_added_car(rc, c)->class_id == "road_c");
    c = {.donor = "rx7_rz_00", .category = 0, .kg_per_ps = 4.6f};
    CHECK(is("road_a", "jdm_sports"));
    c.concept_car = true;
    CHECK(is("road_a", "concept_cars"));
    c.class_id = "road_x", c.theme_id = "tuner";
    CHECK(is("road_x", "tuner"));
    c.class_id = "none";
    CHECK(!game::class_for_added_car(rc, c));
    // The classes for added cars only: none of the game's own cars are in them, so no list shows them.
    for (const char* id : {"indycar", "historic_f1", "imsa_gto", "nascar", "super_touring", "other_cups"}) {
        CHECK(rc.find_class(id));
        CHECK(game::builtin_race_classes().find(std::string(" = ") + id + ",") == std::string_view::npos);
    }
    // The game's classes have them, until the next database's.
    game::set_added_cars({{"a_mod_car", {.donor = "rx7_rz_00", .kg_per_ps = 4.6f}}, {"rx7_rz_00", {.class_id = "road_d"}}});
    CHECK(game::race_classes().car("a_mod_car") && game::race_classes().car("a_mod_car")->class_id == "road_a");
    CHECK(game::race_classes().car("rx7_rz_00")->class_id == "road_s"); // (a listed car's own line)
    game::set_added_cars({{"maserati_gt2_marcvds", {.name = "Maserati MC20 GT2", .donor = "impreza_lm_race_00", .category = 1, .year = 2024, .kg_per_ps = 2.61f}}});
    CHECK(game::race_classes().car("maserati_gt2_marcvds")->class_id == "gt3"); // (a mod car's, whatever its name)
    game::set_added_cars({});
    CHECK(!game::race_classes().car("a_mod_car"));
}
