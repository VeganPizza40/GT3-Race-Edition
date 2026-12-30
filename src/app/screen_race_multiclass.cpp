// Race Edition's multiclass races (race/multiclass.h, docs/race-edition/PHASE5.md 5.1): each entry's class, the HUD's
// class position and tag, and qualifying's class poles and gaps. The race gaps per class are in lap_events().

#include "app/screen_race_impl.h"
#include "base/log.h"
#include "game/race_classes.h"
#include "race/exact_field.h"

#include <algorithm>
#include <numeric>

namespace gt3r::race_screen {

namespace {

// A car's group key among the race's: its Race Edition class, or its theme in a race by themes, or its mod
// (game::group_key_in); a car without one, "".
std::string class_key(const std::string& label, const std::vector<std::string>& groups, bool themes) {
    return game::group_key_in(label, groups, themes);
}

} // namespace

void RaceScreen::setup_multiclass(const RaceField& f) {
    multiclass_ = {};
    for (PassingOrder& p : class_passing_) p.reset();
    if (race_classes_.size() < 2) return;
    const bool themes = game::is_theme_key(race_classes_.front());
    std::vector<std::string> keys{class_key(car_.label, race_classes_, themes)};
    for (int k = 0; k < f.opponents(); ++k) keys.push_back(class_key(f.opponent_label(k), race_classes_, themes));
    if (split_race_) keys.push_back(class_key(launch_source2_ ? launch_source2_->label : preset_.car2, race_classes_, themes));
    std::vector<std::string> names;
    for (const std::string& c : race_classes_) {
        std::string n = game::group_name(c); // ("Road A (performance)": "Road A", short on the HUD)
        if (size_t p = n.find(" ("); p != std::string::npos) n.resize(p);
        names.push_back(n);
    }
    multiclass_ = race::Multiclass(race_classes_, names, keys);
    if (split_race_) multiclass_.set_second(int(keys.size()) - 1);
    const int entries = f.opponents() + 1;
    // (the class poles last the visit, as its session best: kept while the field is the same)
    if (!class_poles_.fits(multiclass_.classes(), entries)) class_poles_.reset(multiclass_.classes(), entries);
    std::string list;
    for (int c = 0; c < multiclass_.classes(); ++c)
        list += (c ? ", " : "") + multiclass_.name(c) + " (" + std::to_string(multiclass_.size(c)) + ")";
    LOG_INFO("Race: multiclass, %s; the player in %s", list.c_str(), multiclass_.name(multiclass_.of_car(-1)).c_str());
}

std::vector<int> RaceScreen::class_order(const RaceField& f, bool practice) const {
    std::vector<int> order;
    if (!practice) {
        for (const RaceField::Standing& s : f.standings()) order.push_back(s.car);
        return order;
    }
    const ExactBestLaps b = exact_best_laps(f); // by entry: 0 the player
    std::vector<int> entries(b.car.size());
    std::iota(entries.begin(), entries.end(), 0);
    std::stable_sort(entries.begin(), entries.end(), [&](int a, int c) { return b.car[size_t(a)] < b.car[size_t(c)]; });
    for (int e : entries) order.push_back(e - 1);
    return order;
}

// The HUD's position as the player's class place (of its class's cars).
void RaceScreen::multiclass_hud(HudData& d, const RaceField& f, bool practice, int car) const {
    if (!multiclass_.active()) return;
    const std::vector<int> order = class_order(f, practice);
    const int cls = multiclass_.of_car(car);
    if (cls < 0) return;
    const int place = multiclass_.class_place(order, car);
    if (place <= 0) return;
    d.position = place;
    d.cars = multiclass_.size(cls);
}

// Qualifying with classes, after each step: every car's splits and laps into the class poles ("<car> on <class> pole"
// for each new one), and the player's gaps to its class's pole lap, taken before its own lap counts.
void RaceScreen::multiclass_practice_step(const RaceField& f) {
    if (!multiclass_.active()) return;
    const std::vector<RaceField::CarCrossing>& xs = f.last_crossings();
    if (xs.empty()) return;
    bool lines = false;
    for (const RaceField::CarCrossing& x : xs) lines = lines || x.crossing.line;
    const ExactBestLaps b = lines ? exact_best_laps(f) : ExactBestLaps{};
    const int mine = multiclass_.of_car(-1);
    for (const RaceField::CarCrossing& x : xs) {
        if (x.car < -1) continue;
        const int entry = x.car + 1, cls = multiclass_.of_car(x.car);
        const LapCrossing& c = x.crossing;
        if (!c.line) {
            if (x.car == -1 && cls == mine) {
                const long long p = class_poles_.pole_split(cls, c.point);
                if (p >= 0) class_gaps_.push_back(c.split_ms - p);
            }
            class_poles_.split(entry, c.point, c.split_ms);
            continue;
        }
        if (x.car == -1) {
            const long long p = class_poles_.pole_lap(cls);
            if (p >= 0) class_gaps_.push_back(c.split_ms - p);
        }
        // (a lap counts when the core kept it as the car's best: no course-out)
        const bool counts = size_t(entry) < b.car.size() && b.car[size_t(entry)] == u32(c.split_ms);
        if (!class_poles_.lap(entry, cls, c.split_ms, counts)) continue;
        if (cls == mine) practice_pole_car_ = x.car;
        const std::string name = x.car == -1 ? car_.name : car_display_name(f.opponent_label(x.car));
        post_info(session_ == Session::Practice ? name + " fastest in " + multiclass_.name(cls) : name + " on " + multiclass_.name(cls) + " pole");
    }
}

} // namespace gt3r::race_screen
