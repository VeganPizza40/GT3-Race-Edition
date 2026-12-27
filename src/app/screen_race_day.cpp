// Race Edition's Track Day (docs/race-edition/TRACK_DAY.md): an open session with traffic, no grid and no finish. It runs on
// the free practice's conductor (the player from the pit box, the others already on track) with the race's Track Day
// switches (sim::exact::RaceSetup::track_day). Stopping in the pit box opens the pit menu; another car, other traffic or
// another time of day is a new session, which the Track Day page starts (race::TrackDayLog::Next), the day's laps kept.

#include "app/screen_race_impl.h"
#include "app/sport_look.h"
#include "base/log.h"
#include "game/race_classes.h"
#include "race/exact_field.h"
#include "sim/exact/race.h"

#include <cmath>

namespace gt3r::race_screen {

using namespace sport;

namespace {
constexpr std::array<int, 3> kDayTires = race::kChoiceStages; // hard, medium, soft

std::string lap_text(u32 ms) {
    char b[32];
    std::snprintf(b, sizeof b, "%u'%02u.%03u", ms / 60000, ms / 1000 % 60, ms % 1000);
    return b;
}

const char* short_tire(int stage) { return stage == 3 ? "Hard" : stage == 5 ? "Medium" : stage == 7 ? "Soft" : "Own"; }
} // namespace

const sim::exact::Car* RaceScreen::day_car() const {
    const sim::exact::ExactRace* r = solo_field_ ? exact_race_of(*solo_field_) : nullptr;
    return r ? &r->cars()[0] : nullptr;
}

bool RaceScreen::day_has_box() const {
    const sim::exact::ExactRace* r = solo_field_ ? exact_race_of(*solo_field_) : nullptr;
    return r && r->has_pit_box();
}

// The day's session as the race screen opens it: a free practice from the start, no race before or after it.
void RaceScreen::day_enter() {
    free_run_ = true;
    race_mode_ = false;
    race_laps_ = 0;
    session_ = Session::TrackDay;
    session_limit_s_ = -1;
}

// The race is built: the day's lines for its cars.
void RaceScreen::day_begin() {
    if (!day_ || !solo_field_) return;
    std::vector<race::TrackDayLog::Car> others;
    for (int i = 0; i < solo_field_->opponents(); ++i)
        others.push_back({solo_field_->opponent_label(i), size_t(i) < race_opponent_paints_.size() ? race_opponent_paints_[size_t(i)] : 0});
    day_->begin({launch_.request.car, preset_.paint}, others);
    day_->next = race::TrackDayLog::Next::End;
    day_laps_ = day_last_laps_ = 0;
    day_served_ = true; // (it starts from the box: no menu until it comes back)
    day_menu_ = false;
    day_tires_ = day_->tires;
    day_fit_ = -1;
    day_time_ = -1;
    LOG_INFO("Race: track day, %d other cars%s", solo_field_->opponents(), day_has_box() ? "" : ", no pit boxes on this course");
}

void RaceScreen::day_sync() {
    if (!day_ || !solo_field_) return;
    const ExactBestLaps b = exact_best_laps(*solo_field_);
    for (size_t k = 0; k < b.car.size(); ++k)
        day_->update(k, b.car[k], k == 0 ? day_laps_ + day_last_laps_ : solo_field_->opponent_laps(int(k) - 1));
    day_->clock(race_time_);
    day_->tires = day_tires_;
    day_->manual = !controls_.config().automatic;
    day_->hour = tod_.active() ? tod_.hour(race_time_) : -1.0f;
}

// After a race step: the player's laps (its count starts again each time it leaves its box), and its stop.
void RaceScreen::day_step() {
    const sim::exact::Car* c = day_car();
    if (!day_ || !c) return;
    static const char* log = SDL_getenv("GT3R_DAY_LOG"); // (tests: "<seconds the player is asked in at>", and where every car is)
    if (log) {
        const auto& cars = exact_race_of(*solo_field_)->cars();
        const int step = int(std::lround(race_time_ * 60));
        if (const int at = std::atoi(log); at > 0 && step == at * 60)
            const_cast<sim::exact::Car*>(c)->x535 = u8(c->x535 | 8);
        if (step % 600 == 0) {
            std::string s;
            for (const sim::exact::Car& k : cars)
                s += " " + std::to_string(int(k.driver_kind)) + "/" + std::to_string(int(k.laps)) + "/" + std::to_string(int(k.hold));
            LOG_INFO("Day %d s:%s", step / 60, s.c_str());
        }
    }
    const int laps = std::max(0, int(c->laps) - int(c->lap_base) - 1);
    if (laps < day_last_laps_) day_laps_ += day_last_laps_;
    day_last_laps_ = laps;
    const bool standing = c->driver_kind == 3 && c->hold != 0 && c->hold < 240; // (a second into its stop: at rest)
    if (c->driver_kind != 3) day_served_ = false;
    else if (standing && !day_served_) day_served_ = true, day_stop_ = true; // (the menu, once the frame's steps are done)
}

void RaceScreen::day_open_pits(App& app) {
    day_stop_ = false;
    open_pause(app);
    day_menu_ = true;
    day_fit_ = -1;
    pause_sel_ = 0;
    day_sync();
    day_time_ = -1;
    LOG_INFO("Race: track day, in the pits at %.1f s, %d laps", race_time_, day_laps_ + day_last_laps_);
}

// "Return to the pits": the car in its box at once.
void RaceScreen::day_to_box(App& app) {
    day_sync();
    if (!solo_field_ || !exact_to_pit_box(*solo_field_)) return;
    day_settle();
    day_served_ = true;
    day_open_pits(app);
}

// The view and the lap count after the car was put in its box.
void RaceScreen::day_settle() {
    prev_ = render_state_ = vehicle_->state();
    day_laps_ += std::exchange(day_last_laps_, 0);
    was_started_ = false;
    camera_.snap(render_state_);
}

void RaceScreen::day_head_out(App& app) {
    if (day_time_ >= 0 || day_fit_ >= 0) { // another time of day (or tires where there is no box): the session again with it
        day_->time_pick = day_time_;
        if (day_fit_ >= 0) day_tires_ = player_tire_sets_[size_t(day_fit_)].stage;
        day_->next = race::TrackDayLog::Next::Again;
        leave(app);
        return;
    }
    if (day_has_box()) {
        exact_to_pit_box(*solo_field_); // (from the box, however it stopped: the clock's lap starts at the line)
        for (size_t k = 0; k < kDayTires.size(); ++k)
            if (kDayTires[k] == day_tires_) exact_fit_tires(*solo_field_, int(k));
        day_settle();
        day_served_ = true;
        day_->tires = day_tires_;
        LOG_INFO("Race: track day, out on %s tires", short_tire(day_tires_));
    }
    day_menu_ = false;
    paused_ = false;
}

void RaceScreen::day_leave(App& app) {
    day_sync();
    day_->finish();
    LOG_INFO("Race: track day session over, %.0f s, %d laps today, next %d", day_->seconds(), day_->your_laps(), int(day_->next));
    silence(app);
    music_.stop(app.audio());
    ambience_.reset(app.audio().voices());
    paused_ = false;
    app.pop();
}

std::vector<std::string> RaceScreen::day_items() const {
    if (!day_menu_) {
        std::vector<std::string> v{"Resume", day_has_box() ? "Return to the pits" : "Change car or traffic", "Camera"};
        if (race_editor_allowed()) v.push_back("Customise camera");
        if (photo_allowed()) v.push_back("Photo mode");
        v.insert(v.end(), {"Gearbox", "End track day"});
        return v;
    }
    std::vector<std::string> v{"Head back out"};
    if (day_can_choose_tires()) v.push_back("Fit tyres");
    v.insert(v.end(), {"Gearbox", "Stability (ASM)", "Traction (TCS)", "Change car", "Change traffic"});
    if (tod_day_course_) v.push_back("Time of day");
    v.push_back("End track day");
    return v;
}

bool RaceScreen::day_can_choose_tires() const { return player_tire_sets_.size() > 1; }

// A row of the pit menu stepped (Left / Right, or Cross on a value). False: not a row with a value.
bool RaceScreen::day_change(App& app, const std::string& item, int dir) {
    if (item == "Fit tyres") {
        const int n = int(player_tire_sets_.size());
        int at = 0;
        if (!day_has_box()) { // (as they are, or a new set)
            day_fit_ = (day_fit_ + 1 + dir + n + 1) % (n + 1) - 1;
            quick_sounds_.play(app.audio().voices(), "cursor");
            return true;
        }
        for (int k = 0; k < n; ++k)
            if (player_tire_sets_[size_t(k)].stage == day_tires_) at = k;
        day_tires_ = player_tire_sets_[size_t((at + dir + n) % n)].stage;
    } else if (item == "Time of day") {
        const int n = race::TimeOfDay::kTimes;
        day_time_ = day_time_ < 0 ? (dir > 0 ? 0 : n - 1) : day_time_ + dir;
        if (day_time_ >= n) day_time_ = -1; // (as it is)
    } else if (item == "Gearbox" && day_menu_) {
        controls_.config().automatic = !controls_.config().automatic;
    } else if (item == "Stability (ASM)" || item == "Traction (TCS)") { // (there and then, and for the rest of the day)
        bool a = player_asm(), t = player_tcs();
        (item == "Stability (ASM)" ? a : t) ^= true;
        if (!solo_field_ || !exact_set_aids(*solo_field_, a, t)) return false;
        aids_options_apply_ = true, asm_on_ = a, tcs_on_ = t;
        day_->asm_on = a, day_->tcs_on = t;
        LOG_INFO("Race: track day, ASM %s, TCS %s", a ? "on" : "off", t ? "on" : "off");
    } else {
        return false;
    }
    quick_sounds_.play(app.audio().voices(), "cursor");
    return true;
}

// The pause list's and the pit menu's own rows. False: a row every run has.
bool RaceScreen::day_choose(App& app, const std::string& item) {
    using Next = race::TrackDayLog::Next;
    if (item == "Return to the pits") {
        day_to_box(app);
    } else if (item == "Change car or traffic") {
        day_open_pits(app);
    } else if (item == "Head back out") {
        day_head_out(app);
    } else if (item == "Change car" || item == "Change traffic") {
        day_->next = item == "Change car" ? Next::Car : Next::Traffic;
        leave(app);
    } else {
        return day_change(app, item, 1);
    }
    return true;
}

std::string RaceScreen::day_value(const std::string& item) const {
    if (item == "Fit tyres") {
        if (!day_has_box()) return day_fit_ < 0 ? "No change" : std::string("New ") + short_tire(player_tire_sets_[size_t(day_fit_)].stage);
        if (day_->tires == day_tires_) return std::string("New ") + short_tire(day_tires_);
        return std::string(short_tire(day_->tires)) + " \xe2\x80\xba " + short_tire(day_tires_);
    }
    if (item == "Gearbox") return controls_.config().automatic ? "Automatic" : "Manual";
    if (item == "Stability (ASM)") return player_asm() ? "On" : "Off";
    if (item == "Traction (TCS)") return player_tcs() ? "On" : "Off";
    if (item == "Change car") return text::game_text_to_utf8(car_display_name(launch_.request.car), hud_.fonts().jis());
    if (item == "Change traffic") return std::to_string(solo_field_ ? solo_field_->opponents() : 0) + " other cars";
    if (item == "Time of day") {
        if (day_time_ >= 0) return race::TimeOfDay::time_name(day_time_);
        if (!tod_.active()) return race::TimeOfDay::time_name(0);
        const int m = int(tod_.hour(race_time_) * 60) % 1440;
        char b[16];
        std::snprintf(b, sizeof b, "%02d:%02d", m / 60, m % 60);
        return b;
    }
    return "";
}

std::string RaceScreen::day_sub() const {
    std::string course = course_name_.empty() ? "" : text::game_text_to_utf8(course_name_, hud_.fonts().jis()) + " \xc2\xb7 ";
    if (day_menu_) return "Track day \xc2\xb7 " + course + std::to_string(solo_field_ ? solo_field_->opponents() : 0) + " other cars";
    const int min = int(day_->seconds() / 60);
    return "Track day \xc2\xb7 " + course + std::to_string(min) + (min == 1 ? " minute on track" : " minutes on track");
}

std::vector<std::pair<std::string, std::string>> RaceScreen::day_stats(double last_lap) const {
    std::vector<std::pair<std::string, std::string>> out;
    const int line = day_->line_of(0);
    if (line < 0) return out;
    const race::TrackDayLog::Entry& e = day_->entries()[size_t(line)];
    const std::string none = "--'--.---", best = e.best < race::TrackDayLog::kNoTime ? lap_text(e.best) : none;
    if (day_menu_) {
        out.push_back({"Best lap in this car", best});
        out.push_back({"Laps in this car", std::to_string(e.laps)});
        out.push_back({"Laps today", std::to_string(day_->your_laps())});
        return out;
    }
    out.push_back({"Best lap", best});
    out.push_back({"Last lap", last_lap > 0 ? lap_text(u32(std::lround(last_lap * 1000))) : none});
    out.push_back({"Laps", std::to_string(day_->your_laps())});
    if (day_can_choose_tires()) {
        std::string t = short_tire(day_->tires);
        if (const sim::exact::Car* c = day_car(); c && race_tire_wear_ == 1) {
            float grip = 1, floor = 0.7f;
            for (const auto& w : c->w) grip = std::min(grip, w.wear_grip.host());
            for (const race::TireSet& s : player_tire_sets_)
                if (s.stage == day_->tires) floor = std::min(s.floor, 0.99f);
            t += " \xc2\xb7 " + std::to_string(int(std::lround(100 * std::clamp((grip - floor) / (1 - floor), 0.0f, 1.0f)))) + "%";
        }
        out.push_back({"Tyres", t});
    }
    return out;
}

// Today's best laps, at the right over the HUD's lap times (the pause list has the player's own), above the music's card.
void RaceScreen::draw_day_board(Ui& ui, const View& v, float extra) const {
    const std::vector<int> order = day_->board();
    const float W0 = 645, X0 = 1920 + extra - 40 - W0, top = 44, bottom = 690, head = 35, rh = 42;
    const int mine = day_->line_of(0), fits = int((bottom - top - head - 40) / rh);
    const int n = int(order.size()), shown = std::min(n, fits);
    const float H = std::max(head + rh * float(std::max(shown, 1)) + 40, 500.0f);
    ui.fill(v.x(X0), v.y(top), v.s(W0), v.s(H), Color{18, 14, 15, 246});
    ui.fill(v.x(X0), v.y(top), v.s(W0), v.s(head), Color{0, 0, 0, 77});
    ui.text_face(FontFace::Wide, v.s(12), v.x(X0 + 22), v.y(top + 23), "TODAY'S BEST LAPS", kFaint);
    auto right = [&](FontFace f, float em, float x, float y, const std::string& s, Color c) {
        ui.text_face(f, v.s(em), v.x(x) - ui_font::width(f, v.s(em), s), v.y(y), s, c);
    };
    right(FontFace::Wide, 12, X0 + W0 - 22, top + 23, "LAPS", kFaint);
    if (n == 0) ui.text_face(FontFace::Body, v.s(18), v.x(X0 + 22), v.y(top + head + 28), "No timed laps yet.", kDim);
    int at = -1;
    for (int i = 0; i < n; ++i)
        if (order[size_t(i)] == mine) at = i;
    for (int k = 0; k < shown; ++k) {
        const int i = k == shown - 1 && at >= shown ? at : k; // (your own line always shows)
        const race::TrackDayLog::Entry& e = day_->entries()[size_t(order[size_t(i)])];
        const float y = top + head + rh * float(k);
        if (e.you) ui.fill(v.x(X0), v.y(y), v.s(W0), v.s(rh), Color{220, 58, 18, 77});
        ui.fill(v.x(X0), v.y(y + rh - 1), v.s(W0), v.s(1), kLine);
        Style ps;
        ps.em = v.s(24), ps.color = kAmber;
        const std::string place = std::to_string(i + 1);
        label(ui, v.x(X0 + 48) - text_w(ps, place), v.y(y + 30), place, ps);
        Style ns;
        ns.em = v.s(22), ns.color = kCream;
        std::string name = text::game_text_to_utf8(car_display_name(e.label), hud_.fonts().jis());
        const float room = v.s(e.you ? 235 : 285);
        while (name.size() > 4 && text_w(ns, name) > room) name.pop_back();
        label(ui, v.x(X0 + 64), v.y(y + 30), name, ns);
        if (e.you) {
            const float nx = v.x(X0 + 64) + text_w(ns, name) + v.s(10), yw = ui_font::width(FontFace::Wide, v.s(10), "YOU") + v.s(12);
            ui.fill(nx, v.y(y + 12), yw, v.s(18), Color{255, 255, 255});
            ui.text_face(FontFace::Wide, v.s(10), nx + v.s(6), v.y(y + 25), "YOU", kRed);
        }
        if (const game::CarClassEntry* ce = game::race_classes().car(e.label))
            if (const game::RaceClass* c = game::race_classes().find_class(ce->class_id)) {
                std::string cn = c->name;
                if (const size_t p = cn.find(" ("); p != std::string::npos) cn.resize(p);
                float em = 18; // (a long name smaller, whole)
                while (em > 12 && ui_font::width(FontFace::Body, v.s(em), cn) > v.s(130)) em -= 1;
                ui.text_face(FontFace::Body, v.s(em), v.x(X0 + 360), v.y(y + 28), cn, kDim);
            }
        right(FontFace::Body, 19, X0 + 570, y + 28, lap_text(e.best), kInk);
        right(FontFace::Body, 19, X0 + W0 - 22, y + 28, std::to_string(e.laps), kDim);
    }
    ui.text_face(FontFace::Body, v.s(16), v.x(X0 + 22), v.y(top + H - 14), "For fun only. Nobody wins a track day.", kFaint);
}

} // namespace gt3r::race_screen
