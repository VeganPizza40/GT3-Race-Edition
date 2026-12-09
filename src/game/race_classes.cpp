#include "game/race_classes.h"

#include "base/config.h"
#include "base/log.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <mutex>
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

std::string_view builtin_race_classes() {
    return {reinterpret_cast<const char*>(race_classes_data::kClasses), race_classes_data::kClasses_size};
}

namespace {

std::mutex g_mutex;
std::string g_user_file;
std::shared_ptr<const RaceClasses> g_classes;

std::shared_ptr<const RaceClasses> load_classes() {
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

} // namespace

const RaceClasses& race_classes() {
    std::lock_guard lock(g_mutex);
    if (!g_classes) g_classes = load_classes();
    return *g_classes;
}

void set_race_classes_file(std::string user_file) {
    std::lock_guard lock(g_mutex);
    g_user_file = std::move(user_file);
    g_classes.reset();
}

void reload_race_classes() {
    std::lock_guard lock(g_mutex);
    g_classes.reset();
}

} // namespace gt3r::game
