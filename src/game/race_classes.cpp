#include "game/race_classes.h"

#include "base/config.h"
#include "base/log.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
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

bool is_mix_key(std::string_view key) {
    if (is_theme_key(key)) key.remove_prefix(kThemeKey.size());
    return key.starts_with(kMixKey) || key.starts_with(kEvenMixKey);
}

GroupMix mix_of(std::string_view key) {
    GroupMix m;
    if (!is_mix_key(key)) {
        if (!key.empty()) m.groups.emplace_back(key);
        return m;
    }
    const std::string theme(is_theme_key(key) ? kThemeKey : std::string_view());
    key.remove_prefix(theme.size());
    m.even = key.starts_with(kEvenMixKey);
    key.remove_prefix(m.even ? kEvenMixKey.size() : kMixKey.size());
    while (!key.empty()) {
        const size_t e = std::min(key.find('|'), key.size());
        if (e) m.groups.push_back(theme + std::string(key.substr(0, e)));
        key.remove_prefix(std::min(e + 1, key.size()));
    }
    return m;
}

std::string mix_key(const GroupMix& m) {
    if (m.groups.size() < 2) return m.groups.empty() ? std::string() : m.groups.front();
    const bool themes = is_theme_key(m.groups.front());
    std::string key = std::string(themes ? kThemeKey : std::string_view()) + std::string(m.even ? kEvenMixKey : kMixKey);
    for (size_t k = 0; k < m.groups.size(); ++k)
        key += (k ? "|" : "") + (themes ? m.groups[k].substr(kThemeKey.size()) : m.groups[k]);
    return key;
}

bool is_known_group(std::string_view key) {
    for (const std::string& g : mix_of(key).groups) {
        const std::string_view id = std::string_view(g).substr(is_theme_key(g) ? kThemeKey.size() : 0);
        if (race_classes().find_class(id) || (is_theme_key(g) && race_classes().find_theme(id))) return true;
    }
    return false;
}

// Whether `key` is one of a mix's groups: as mix_of has them, without its strings (asked for every car on a page's frame).
static bool mix_has(std::string_view mix, std::string_view key) {
    if (is_theme_key(mix) != is_theme_key(key)) return false;
    if (is_theme_key(mix)) mix.remove_prefix(kThemeKey.size()), key.remove_prefix(kThemeKey.size());
    mix.remove_prefix(mix.starts_with(kEvenMixKey) ? kEvenMixKey.size() : kMixKey.size());
    while (!mix.empty()) {
        const size_t e = std::min(mix.find('|'), mix.size());
        if (e && mix.substr(0, e) == key) return true;
        mix.remove_prefix(std::min(e + 1, mix.size()));
    }
    return false;
}

std::string group_key_in(const CarClassEntry& e, const std::vector<std::string>& groups, bool themes) {
    // The group itself, else a mix with it (two mixes of one group: the same one whatever the groups' order).
    const auto with = [&](const std::string& key) {
        std::string best;
        for (const std::string& g : groups) {
            if (g == key) return g;
            if (!is_mix_key(g) || (!best.empty() && best <= g)) continue;
            if (mix_has(g, key)) best = g;
        }
        return best;
    };
    if (!e.pack.empty())
        if (std::string mod = with(themes ? std::string(kThemeKey) + e.pack : e.pack); !mod.empty()) return mod;
    const std::string own = group_key(e, themes);
    if (own.empty()) return own;
    const std::string in = with(own);
    return in.empty() ? own : in;
}

std::string group_key_in(std::string_view label, const std::vector<std::string>& groups, bool themes) {
    const CarClassEntry* e = race_classes().car(label);
    return e ? group_key_in(*e, groups, themes) : std::string();
}

bool in_group(const CarClassEntry& e, std::string_view key) {
    if (is_mix_key(key)) {
        for (const std::string& g : mix_of(key).groups)
            if (in_group(e, g)) return true;
        return false;
    }
    const bool themes = is_theme_key(key);
    if (themes) key.remove_prefix(kThemeKey.size());
    return !key.empty() && (key == e.pack || key == (themes ? e.theme_id : e.class_id));
}

bool is_dropped_group(std::string_view key) {
    if (is_theme_key(key)) key.remove_prefix(kThemeKey.size());
    for (const char* id : {"gt3", "nascar", "indycar", "super_touring", "imsa_gto", "historic_f1", "other_cups"})
        if (key == id) return !race_classes().find_class(id); // (a player's classes.ini may have one)
    return false;
}

// A mix's name: see group_name.
static std::string mix_name(std::string_view key) {
    std::vector<std::string> names;
    for (const std::string& g : mix_of(key).groups) {
        if (!is_known_group(g)) continue; // (a mod taken away)
        names.push_back(group_name(g));
        if (const size_t p = names.back().find(" ("); p != std::string::npos && p) names.back().resize(p);
    }
    if (names.empty()) return "Custom";
    if (names.size() == 1) return names.front();
    const auto words = [](const std::string& s) {
        std::vector<std::string> out{""};
        for (const char c : s) {
            if (std::isalnum(u8(c)) || u8(c) >= 0x80 || (c == '-' && !out.back().empty())) out.back() += c;
            else if (!out.back().empty()) out.emplace_back();
        }
        if (out.back().empty()) out.pop_back();
        return out;
    };
    const auto low = [](std::string s) {
        for (char& c : s) c = char(std::tolower(u8(c)));
        return s;
    };
    std::string shared;
    for (const std::string& w : words(names.front())) {
        const std::string l = low(w);
        if (l.size() < 3 || std::isdigit(u8(l[0]))) continue;
        if (l == "mod" || l == "mods" || l == "car" || l == "cars" || l == "pack" || l == "the" || l == "and" || l == "for" || l == "gt4" || l == "gt4r" || l == "gt3r") continue;
        const bool all = std::all_of(names.begin() + 1, names.end(), [&](const std::string& n) {
            const std::vector<std::string> ws = words(n);
            return std::any_of(ws.begin(), ws.end(), [&](const std::string& x) { return low(x) == l; });
        });
        if (all) shared += (shared.empty() ? "" : " ") + w;
    }
    if (!shared.empty()) return shared;
    if (names.size() == 2 && names[0].size() + names[1].size() <= 24) return names[0] + " + " + names[1];
    std::string first = names.front(); // (its first words)
    while (first.size() > 16 && first.find(' ') != std::string::npos) first.resize(first.rfind(' '));
    return first + " + " + std::to_string(names.size() - 1) + " more";
}

std::string group_name(std::string_view key) {
    if (is_mix_key(key)) return mix_name(key);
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
        else if (it->second.pack.empty()) it->second.pack = c.second.pack;
    }
}

void RaceClasses::add_mod_class(const std::string& id, const std::string& name) {
    if (!find_class(id)) classes_.push_back({id, name, "mod"});
}

namespace {

// The classes added cars are put in by power to weight: the median kg/PS of each class's disc cars (CLASSES.md's lists).
struct ClassWeight {
    const char* id;
    float kg_per_ps;
};
constexpr ClassWeight kRoadWeights[] = {{"gt1_road", 1.48f}, {"road_x", 2.27f}, {"road_s", 3.88f}, {"road_a", 4.73f},
                                        {"road_b", 5.71f},   {"road_c", 6.93f}, {"road_d", 9.63f}};

std::string nearest_class(std::span<const ClassWeight> list, float kg_per_ps) {
    const ClassWeight* best = &list[0];
    for (const ClassWeight& w : list)
        if (std::abs(std::log(kg_per_ps / w.kg_per_ps)) < std::abs(std::log(kg_per_ps / best->kg_per_ps))) best = &w;
    return best->id;
}

} // namespace

std::optional<CarClassEntry> class_for_added_car(const RaceClasses& rc, const AddedCar& car) {
    const CarClassEntry* donor = car.donor.empty() ? nullptr : rc.car(car.donor);
    const RaceClass* donor_class = donor ? rc.find_class(donor->class_id) : nullptr;
    const RaceClass* own = rc.find_class(car.class_id);
    const bool sized = car.kg_per_ps > 0;
    const bool road = car.category == 0 || (car.category < 0 && (!donor_class || donor_class->group == "road"));
    CarClassEntry e;
    if (!car.pack.empty()) e.pack = std::string(kModKey) + car.pack;
    if (road && car.class_id != "none" && (!own || own->group == "road")) {
        if (own) e.class_id = own->id;
        else if (sized) e.class_id = nearest_class(kRoadWeights, car.kg_per_ps);
        else if (donor_class && donor_class->group == "road") e.class_id = donor_class->id;
        if (!rc.find_class(e.class_id)) e.class_id.clear(); // (a classes.ini of the player's without it)
    }
    if (e.class_id.empty()) { // (its mod's alone)
        if (e.pack.empty()) return std::nullopt;
        e.class_id = e.theme_id = e.pack;
        return e;
    }
    if (rc.find_theme(car.theme_id)) e.theme_id = car.theme_id;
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
std::vector<std::pair<std::string, std::string>> g_titles; // (set_mod_titles)

bool same(const AddedCar& a, const AddedCar& b) {
    return a.class_id == b.class_id && a.theme_id == b.theme_id && a.pack == b.pack && a.donor == b.donor && a.category == b.category &&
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
    for (const auto& [label, added] : g_added) {
        AddedCar car = added;
        std::string title = car.pack;
        for (const auto& [id, name] : g_titles)
            if (id == car.pack) title = name;
        if (title.empty()) car.pack.clear(); // (the game's own)
        if (car.pack.empty() && r->car(label)) continue; // (its own line in the file)
        if (!car.class_id.empty() && car.class_id != "none" && !r->find_class(car.class_id))
            LOG_WARN("Car classes: %s: no class '%s'", label.c_str(), car.class_id.c_str());
        if (std::optional<CarClassEntry> e = class_for_added_car(*r, car)) {
            LOG_INFO("Car classes: mod car %s: %s, %s (%.2f kg/PS)", label.c_str(), e->class_id.c_str(), e->theme_id.c_str(), double(car.kg_per_ps));
            if (!e->pack.empty()) r->add_mod_class(e->pack, title);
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

void set_mod_titles(std::vector<std::pair<std::string, std::string>> titles) {
    std::lock_guard lock(g_mutex);
    if (titles == g_titles) return;
    g_titles = std::move(titles);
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
