#include "game/race_classes.h"

#include "base/config.h"
#include "base/log.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <span>
#include <sstream>

namespace gt3r::race_classes_data {
extern const unsigned char kClasses[];
extern const std::size_t kClasses_size;
} // namespace gt3r::race_classes_data

namespace gt3r::game {

namespace {

// A value up to its comment (`; ...`), trimmed.
std::string_view value_of(std::string_view v) {
    if (const size_t c = v.find(';'); c != std::string_view::npos) v = v.substr(0, c);
    return trim(v);
}

} // namespace

RaceClasses RaceClasses::parse(std::string_view text) {
    RaceClasses r;
    const IniDocument doc = IniDocument::parse(text);
    if (const IniDocument::Section* s = doc.find("classes"))
        for (const auto& [k, v] : s->entries) {
            const std::vector<std::string_view> f = split(value_of(v), '|');
            if (f.empty()) continue;
            r.classes_.push_back({std::string(trim(k)), std::string(trim(f[0])), f.size() > 1 ? to_lower(trim(f[1])) : "road"});
        }
    if (const IniDocument::Section* s = doc.find("themes"))
        for (const auto& [k, v] : s->entries) r.themes_.push_back({std::string(trim(k)), std::string(value_of(v))});
    if (const IniDocument::Section* s = doc.find("cars"))
        for (const auto& [k, v] : s->entries) {
            const std::vector<std::string_view> f = split(value_of(v), ',');
            const std::string label(trim(k));
            if (f.size() < 2 || !r.find_class(trim(f[0]))) {
                LOG_WARN("Car classes: %s: needs a known class and a theme", label.c_str());
                continue;
            }
            CarClassEntry e;
            e.class_id = std::string(trim(f[0]));
            e.theme_id = std::string(trim(f[1]));
            if (f.size() > 2) e.ballast_kg = s16(std::clamp(std::atoi(std::string(trim(f[2])).c_str()), -500, 1000));
            if (f.size() > 3) {
                const double pct = std::atof(std::string(trim(f[3])).c_str());
                if (pct > 0) e.power_pm = u16(std::clamp(int(std::lround(pct * 10)), 100, 3000));
            }
            r.cars_.emplace_back(label, std::move(e));
        }
    std::stable_sort(r.cars_.begin(), r.cars_.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    // (a later line for the same car wins)
    std::vector<std::pair<std::string, CarClassEntry>> unique;
    for (auto& c : r.cars_) {
        if (!unique.empty() && unique.back().first == c.first) unique.back() = std::move(c);
        else unique.push_back(std::move(c));
    }
    r.cars_ = std::move(unique);
    return r;
}

const RaceClass* RaceClasses::find_class(std::string_view id) const {
    for (const RaceClass& c : classes_)
        if (c.id == id) return &c;
    return nullptr;
}

const RaceTheme* RaceClasses::find_theme(std::string_view id) const {
    for (const RaceTheme& t : themes_)
        if (t.id == id) return &t;
    return nullptr;
}

std::string group_key(const CarClassEntry& e, bool themes) {
    if (!themes) return e.class_id;
    return e.theme_id.empty() ? std::string() : std::string(kThemeKey) + e.theme_id;
}

std::string group_key(std::string_view label, bool themes) {
    const CarClassEntry* e = race_classes().car(label);
    return e ? group_key(*e, themes) : std::string();
}

std::string group_name(std::string_view key) {
    const RaceClasses& rc = race_classes();
    if (is_theme_key(key)) {
        const std::string_view id = key.substr(kThemeKey.size());
        if (const RaceTheme* t = rc.find_theme(id)) return t->name;
        if (const RaceClass* c = rc.find_class(id)) return c->name;
        return std::string(id);
    }
    const RaceClass* c = rc.find_class(key);
    return c ? c->name : std::string(key);
}

const CarClassEntry* RaceClasses::car(std::string_view label) const {
    auto it = std::lower_bound(cars_.begin(), cars_.end(), label, [](const auto& a, std::string_view l) { return a.first < l; });
    return it != cars_.end() && it->first == label ? &it->second : nullptr;
}

void RaceClasses::add_cars(const std::vector<std::pair<std::string, CarClassEntry>>& cars) {
    for (const auto& c : cars) {
        auto it = std::lower_bound(cars_.begin(), cars_.end(), c.first, [](const auto& a, const std::string& l) { return a.first < l; });
        if (it == cars_.end() || it->first != c.first) cars_.insert(it, c);
    }
}

namespace {

// The classes added cars are put in by power to weight: the median kg/PS of each class's disc cars (CLASSES.md's lists).
struct ClassWeight {
    const char* id;
    float kg_per_ps;
};
constexpr ClassWeight kRoadWeights[] = {{"gt1_road", 1.48f}, {"road_x", 2.27f}, {"road_s", 3.88f}, {"road_a", 4.73f},
                                        {"road_b", 5.71f},   {"road_c", 6.93f}, {"road_d", 9.63f}};
constexpr ClassWeight kRaceWeights[] = {{"le_mans_prototypes_gt1", 1.48f}, {"gt2_gts", 1.93f}, {"gt500", 2.34f}, {"gt300", 3.83f}};
// The other race and rally classes, for whether a donor's class still fits.
constexpr ClassWeight kOtherWeights[] = {{"formula_gt", 0.61f},     {"formula_classic", 0.67f}, {"gt2_gts_b", 2.40f}, {"gt3", 2.20f},
                                         {"touring_cars", 2.22f},   {"classic_racers", 2.70f},  {"wrc", 4.05f},
                                         {"historic_rally", 3.60f}};

float class_weight(std::string_view id) {
    for (const auto& list : {std::span<const ClassWeight>(kRoadWeights), std::span<const ClassWeight>(kRaceWeights),
                             std::span<const ClassWeight>(kOtherWeights)})
        for (const ClassWeight& w : list)
            if (id == w.id) return w.kg_per_ps;
    return 0;
}

std::string nearest_class(std::span<const ClassWeight> list, float kg_per_ps) {
    const ClassWeight* best = &list[0];
    for (const ClassWeight& w : list)
        if (std::abs(std::log(kg_per_ps / w.kg_per_ps)) < std::abs(std::log(kg_per_ps / best->kg_per_ps))) best = &w;
    return best->id;
}

// A name as " WORD WORD ", capitals and digits only: "Mustang Trans-Am '92" is " MUSTANG TRANS AM 92 ".
std::string words_of(std::string_view name) {
    std::string w = " ";
    for (const char c : name) {
        const auto ch = static_cast<unsigned char>(c);
        if (std::isalnum(ch)) w += char(std::toupper(ch));
        else if (w.back() != ' ') w += ' ';
    }
    if (w.back() != ' ') w += ' ';
    return w;
}

// The class of the series a race or rally car's name says it was built for, whatever car it is made from; "": none. The
// words that other cars have in their names too count only near the class's power to weight (kg_per_ps 0: unknown).
const char* series_class(const AddedCar& car, bool by_pack = false) {
    const std::string w = words_of(by_pack ? car.pack : car.name);
    const float k = car.kg_per_ps;
    const auto says = [&](std::initializer_list<const char*> list) {
        return std::any_of(list.begin(), list.end(), [&](const char* p) { return w.find(" " + std::string(p) + " ") != std::string::npos; });
    };
    const auto near = [&](const char* id) { return k <= 0 || std::abs(std::log(k / class_weight(id))) < std::log(1.5f); };
    if (says({"GT500"}) && near("gt500")) return "gt500";
    if (says({"GT300"}) && near("gt300")) return "gt300";
    if (car.jgtc) return k <= 0 || k < 2.99f ? "gt500" : "gt300"; // (halfway between the two)
    if (says({"NASCAR"})) return "nascar";
    if (says({"INDYCAR", "INDY CAR", "CART", "CHAMP CAR", "CHAMPCAR"})) return "indycar";
    if (says({"IMSA GTO", "IMSA GTU", "TRANS AM"})) return "imsa_gto";
    if (says({"BTCC", "STCC", "WTCC", "ETCC", "TCR", "SUPER TOURING", "SUPER TOURER", "SUPERTOURING"})) return "super_touring";
    if (says({"TOURING CAR", "V8 SUPERCAR", "V8 SUPERCARS", "DTM"})) return near("touring_cars") || k < 2.22f ? "touring_cars" : "super_touring";
    // GTE and GTLM cars are what GT2 / GTS was.
    if (says({"GT2", "GTE", "GTLM"}) && near("gt2_gts")) return "gt2_gts";
    // ("GT3R" is often the game's name, as "GT3" is in a pack's, so they say nothing; a GT3 Cup car is a one-make cup's.)
    if (!by_pack && says({"GT3", "LMGT3", "GTD", "R8 LMS", "C8R", "C8 R"}) && !says({"CUP"}) && near("gt3")) return "gt3";
    if (says({"GT1", "LMP", "LMP1", "LMP2", "LMP01", "LMP02", "LMP3", "LMP900", "LMP675", "LMH", "LMDH", "GTP", "GROUP C", "LE MANS",
              "HYPERCAR", "F1 GTR", "CLK GTR"}) &&
        near("le_mans_prototypes_gt1"))
        return "le_mans_prototypes_gt1";
    if (says({"GROUP B"})) return "group_b";
    if (says({"WRC"})) return "wrc";
    if (says({"F1", "FORMULA 1", "FORMULA ONE"})) {
        if (k >= 1.35f) return "unlimited"; // (a special with an F1 engine)
        return car.year > 0 && car.year < 1980 ? "historic_f1" : car.year >= 2000 ? "formula_gt" : "formula_classic";
    }
    if (!by_pack && says({"CUP", "COPA"})) return "other_cups";
    return "";
}

} // namespace

bool mentions_jgtc(std::string_view text) {
    constexpr std::string_view kWord = "JGTC";
    return std::search(text.begin(), text.end(), kWord.begin(), kWord.end(),
                       [](char a, char b) { return std::toupper(static_cast<unsigned char>(a)) == b; }) != text.end();
}

std::optional<CarClassEntry> class_for_added_car(const RaceClasses& rc, const AddedCar& car) {
    if (car.class_id == "none") return std::nullopt;
    const CarClassEntry* donor = car.donor.empty() ? nullptr : rc.car(car.donor);
    const RaceClass* donor_class = donor ? rc.find_class(donor->class_id) : nullptr;
    const bool sized = car.kg_per_ps > 0;
    const int category = car.category >= 0 ? car.category : !donor_class ? 0 : donor_class->group == "race" ? 1 : donor_class->group == "rally" ? 2 : 0;
    const char* group = category == 1 ? "race" : category == 2 ? "rally" : "road";
    CarClassEntry e;
    bool named = true; // (by its maker, or the series in its name or its pack's)
    if (rc.find_class(car.class_id)) e.class_id = car.class_id;
    else if (const char* s = category != 0 ? series_class(car) : ""; *s && rc.find_class(s)) e.class_id = s;
    else if (const char* p = category == 1 ? series_class(car, true) : ""; *p && rc.find_class(p)) e.class_id = p;
    else named = false;
    if (named) {
        // (its class is known)
    } else if (category == 1 && car.year > 0 && car.year < 1980 && donor_class && donor_class->id.rfind("formula_", 0) == 0)
        e.class_id = "historic_f1"; // (GT3's own Formula cars are from 1986 on)
    else if (category != 0 && donor_class && donor_class->group == group) {
        const float w = class_weight(donor_class->id);
        constexpr float kNear = 1.2f; // (as far as the race classes' own cars spread)
        if (!sized || w <= 0 || (car.kg_per_ps < w * kNear && car.kg_per_ps > w / kNear)) e.class_id = donor_class->id;
    }
    if (e.class_id.empty()) {
        if (!sized) return std::nullopt;
        if (category == 0) e.class_id = nearest_class(kRoadWeights, car.kg_per_ps);
        else if (category == 2)
            e.class_id = car.year > 0 && car.year < 1980 ? "historic_rally" : car.kg_per_ps < 3.0f ? "group_b" : "wrc";
        else if (car.kg_per_ps < 1.0f) e.class_id = car.year >= 2000 ? "formula_gt" : "formula_classic";
        else if (car.year > 0 && car.year < 1980) e.class_id = "classic_racers";
        else e.class_id = nearest_class(kRaceWeights, car.kg_per_ps);
    }
    // GT500 is the JGTC's: a race car as quick from 2006 on, when GT3 began, is a GT3 car's rival (today's GT300 cars too).
    if (!named && e.class_id == "gt500" && car.year >= 2006 && rc.find_class("gt3")) e.class_id = "gt3";
    const RaceClass* c = rc.find_class(e.class_id);
    if (!c) return std::nullopt; // (a classes.ini of the player's without it)
    if (c->group != "road") e.theme_id = c->id; // (a race car's theme is its series)
    else if (rc.find_theme(car.theme_id)) e.theme_id = car.theme_id;
    else if (car.concept_car) e.theme_id = "concept_cars";
    else if (donor && rc.find_theme(donor->theme_id)) e.theme_id = donor->theme_id;
    else if (car.year > 0 && car.year < 1980) e.theme_id = "classic_sports";
    else e.theme_id = "sport_saloons_coupes";
    return e;
}

std::string_view builtin_race_classes() {
    return {reinterpret_cast<const char*>(race_classes_data::kClasses), race_classes_data::kClasses_size};
}

namespace {

std::mutex g_mutex;
std::string g_user_file;
std::shared_ptr<const RaceClasses> g_classes;
std::vector<std::shared_ptr<const RaceClasses>> g_retired; // (race_classes() gave out references to them)
std::vector<std::pair<std::string, AddedCar>> g_added;

bool same(const AddedCar& a, const AddedCar& b) {
    return a.class_id == b.class_id && a.theme_id == b.theme_id && a.name == b.name && a.jgtc == b.jgtc && a.pack == b.pack && a.donor == b.donor && a.category == b.category &&
           a.concept_car == b.concept_car && a.year == b.year && a.kg_per_ps == b.kg_per_ps;
}

void drop_classes() {
    if (g_classes) g_retired.push_back(std::move(g_classes));
    g_classes.reset();
}

std::shared_ptr<RaceClasses> load_file_classes() {
    if (!g_user_file.empty()) {
        std::ifstream f(g_user_file, std::ios::binary);
        if (f) {
            std::stringstream ss;
            ss << f.rdbuf();
            auto r = std::make_shared<RaceClasses>(RaceClasses::parse(ss.str()));
            if (r->car_count() > 0) {
                LOG_INFO("Car classes: %s (%zu classes, %zu cars)", g_user_file.c_str(), r->classes().size(), r->car_count());
                return r;
            }
            LOG_WARN("Car classes: %s has no cars: the built-in classes instead", g_user_file.c_str());
        }
    }
    auto r = std::make_shared<RaceClasses>(RaceClasses::parse(builtin_race_classes()));
    LOG_INFO("Car classes: built-in (%zu classes, %zu cars)", r->classes().size(), r->car_count());
    return r;
}

std::shared_ptr<const RaceClasses> load_classes() {
    std::shared_ptr<RaceClasses> r = load_file_classes();
    std::vector<std::pair<std::string, CarClassEntry>> cars;
    for (const auto& [label, car] : g_added) {
        if (r->car(label)) continue; // (its own line in the file)
        if (!car.class_id.empty() && car.class_id != "none" && !r->find_class(car.class_id))
            LOG_WARN("Car classes: %s: no class '%s'", label.c_str(), car.class_id.c_str());
        if (std::optional<CarClassEntry> e = class_for_added_car(*r, car)) {
            LOG_INFO("Car classes: mod car %s: %s, %s (%.2f kg/PS)", label.c_str(), e->class_id.c_str(), e->theme_id.c_str(), double(car.kg_per_ps));
            cars.emplace_back(label, std::move(*e));
        }
    }
    r->add_cars(cars);
    return r;
}

} // namespace

const RaceClasses& race_classes() {
    std::lock_guard lock(g_mutex);
    if (!g_classes) g_classes = load_classes();
    return *g_classes;
}

void set_race_classes_file(std::string user_file) {
    std::lock_guard lock(g_mutex);
    g_user_file = std::move(user_file);
    drop_classes();
}

void reload_race_classes() {
    std::lock_guard lock(g_mutex);
    drop_classes();
}

void set_added_cars(std::vector<std::pair<std::string, AddedCar>> cars) {
    std::lock_guard lock(g_mutex);
    const auto equal = [](const auto& a, const auto& b) { return a.first == b.first && same(a.second, b.second); };
    if (std::equal(cars.begin(), cars.end(), g_added.begin(), g_added.end(), equal)) return;
    g_added = std::move(cars);
    drop_classes();
}

} // namespace gt3r::game
