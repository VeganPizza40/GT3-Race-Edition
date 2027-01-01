// Quick race: any event of the game with any car, nothing to unlock. The GT Mode
// leagues' races (Beginner, Amateur, Professional, Rally, Endurance), the licence and
// machine tests, the arcade single race classes and the arcade time trials, each
// against its own opponents (the event's entries), with any disc or mod car.
//
// Two pages: the event list (by category, with the course, laps, opponents and the
// event's rules shown as information only - they are not enforced), then the setup
// (car, colour, gearbox; arcade: difficulty and course) and Start. The car page lists the cars
// by maker or, as online, by the arcade's classes (a car in no list by its weight per power;
// a class list's cars race as the arcade's own). The race is the race
// screen as the menus start it (make_menu_race_screen), with GameRequest::practice set:
// races run as the arcade single race does, tests as GT mode runs them, and nothing is
// written to the GT Mode save. Leaving the race comes back here.
//
// Event names are the game's own: the titles the GT Mode menus show for their items
// (game_menu_titles(): "Sunday Cup", "Practical Cornering I"), else made from the course.
// The last choices are kept in config.ini [quickrace].
//
// The list's first item is a custom race, the player's own, on one page: any course, the laps
// and the lineup (app/opponent_grid.h): one to 31 opponents, as many as the course's field holds
// (course_field_size: its grid continued along its racing line), and the player's car and place among them. It runs on the arcade's Normal race (Class S's, on dirt the dirt race's):
// that race's start and tyre wear, and its rubber band if the player turns catch-up on, which
// would otherwise hold fast opponents back. The grid is the lineup's order, or (Grid order: Fastest first) GT Mode's: the
// opponents by weight per power, the best on pole (race::gt_grid_places), the player's place kept. Each opponent's skill is the driver overrides of
// the arcade race of that difficulty; the values are the disc's. Custom races can be saved
// under a name (the same name replaces one) and follow it in the list. The last one is kept in
// [quickrace_custom], saved ones in [quickrace_race<n>], with the same keys.
//
// Pointer input is the online lobby's: "<" ">" buttons step a value at one tap, a row chooses on a
// second tap (a mouse's hover focuses it first), the footer's actions are buttons, the list drags.
// The pages are tapped directly, so they show no on-screen pad.
//
// Scripted runs (tests, screenshots):
//   GT3R_QUICKRACE="event=Gsunday_e_0001,car=r34_gtr_v_99,paint=1,mt=1,start"
// selects the event (its id or race code) and car; `start` starts the race at once,
// `page=setup` / `page=cars` opens that page; `level=0..3` (a Concept disc 0..2) and `course=<label>` set the
// arcade difficulty and course. A custom race: `page=custom` or `race=<saved name>` opens it,
// with `course`, `car`, `paint`, `mt`, `laps=<n>`, `place=<n>` (1 pole), `catchup=1`, `order=1` (fastest first), `wear=1`, `ctire=0` (Controlled tires off), `wmode=0..2` (the wear rate, race::WearMode), `plan=7.-1.3` (the player's tire plan), `oplan=3/5/7` (the opponents'), `qualify=1`,
// `save=<name>`, `start` and `grid=<car>:<paint>:<skill>/...` (skill 0..3 easy .. professional; a Gran Turismo Concept
// disc's levels 0..2 normal .. ace).

#include "gt4/gt4_courses.h"
#include "race/time_of_day.h"
#include "race/track_day.h"
#include "base/edition.h"
#include "game/course_groups.h"
#include "game/quick_championship.h"
#include "game/opponent_mix.h"
#include "game/race_classes.h"
#include "race/tire_strategy.h"
#include "app/app.h"
#include "app/gt_mode_titles.h"
#include "app/menu_data.h"
#include "app/online_pickers.h"
#include "app/opponent_grid.h"
#include "app/screen_race.h"
#include "app/screen_registry.h"
#include "app/sport_look.h"
#include "app/text_keyboard.h"
#include "app/ui.h"
#include "base/config.h"
#include "base/log.h"
#include "formats/course/course_file.h"
#include "formats/course/road.h"
#include "game/concept_game.h"
#include "game/data/car_database.h"
#include "game/gt_mode.h"
#include "game/language_rules.h"
#include "game/net_car.h"
#include "menu/flow/game_hooks.h"
#include "menu/flow/menu_set.h"
#include "race/exact_setup.h"
#include "race/field.h"
#include "race/results.h"
#include "race/race_panels.h"
#include "race/time_text.h"
#include "race/replay.h"
#include "race/replay_library.h"
#include "menu/flow/options.h"
#include "sim/exact/race_inputs.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <numeric>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace gt3r {

namespace {

// Database and menu text may hold non-ASCII bytes; the UI font is ASCII.
std::string ascii(const std::string& s) {
    std::string out;
    for (unsigned char c : s)
        if (c < 0x80) out += char(c);
        else if ((c & 0xC0) == 0xC0) out += '-';
    return out;
}

bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }

enum class Kind { Race, Arcade, License, Machine, TimeAttack, Pod };

struct QuickEvent {
    std::string id;    // [quickrace] event, GT3R_QUICKRACE event=: the race code, "arcade_<class>"
    std::string code;  // event label (arcade: of the Normal level; the difficulty picks the letter)
    std::string name;  // as listed
    Kind kind = Kind::Race;
    std::string arcade_class; // arcade: "C", "B", "A", "S", "D" (dirt)
    std::string test_car;     // licence tests, time trials: the event's own car (menu car id)
};

struct Category {
    std::string title;
    std::vector<int> events; // indices into events_
};

constexpr const char* kCustomSection = "quickrace_custom"; // the last custom race
constexpr const char* kSavedSection = "quickrace_race";    // + a number: a saved one
constexpr const char* kChampSection = "quickrace_champ";   // + a number: a championship (Race Edition)
constexpr int kMaxLaps = 99;

// A custom race as the list shows it (its section of config.ini).
struct CustomSummary {
    std::string section, name, course, car;
    int laps = 3, place = 0;
    std::vector<std::string> opponents;
};

struct Script {
    bool focus_start = false;
    bool have = false, start = false;
    std::string event, car, page, course, race, save;
    int paint = -1, mt = -1, level = -1, laps = -1, place = -1, catchup = -1, order = -1, wear = -1, ctire = -1, wmode = -1, qualify = -1;
    int players = -1, split = -1, paint2 = -1, mt2 = -1; // (Race Edition: split screen: players=1/2, split=0 side by side / 1 top and bottom, car2=)
    std::string car2;
    int ocars = -1; // (ours) Opponents vehicle: 0 any, 1 same class, 2 same theme, 3 both, 4 same model, 5 custom
    std::string ogroups; // (Race Edition: Custom's groups' keys joined by '+'; mixeven=1: shared evenly)
    int mix_even = -1;
    int naming = 0; // (tests) open the name box; 2 on the game's keys
    std::string classes;
    std::string champ; // (Race Edition: a championship by name or section; with start, its next round)
    std::vector<int> plan; // plan=<start>.<stop1>.<stop2>.<stop3> (tests): the player's tire plan
    std::vector<std::vector<int>> oplans; // oplan=<plan>/<plan>/... (tests): the opponents' (in order)
    std::vector<OpponentGrid::Car> grid;
};

// `text`: the home menu's request (make_quick_race_screen), else GT3R_QUICKRACE.
Script read_script(const char* text = nullptr) {
    Script s;
    const char* env = text ? text : SDL_getenv("GT3R_QUICKRACE");
    if (!env) return s;
    s.have = true;
    std::string all = env;
    size_t pos = 0;
    while (pos <= all.size()) {
        size_t end = all.find(',', pos);
        if (end == std::string::npos) end = all.size();
        std::string kv = all.substr(pos, end - pos);
        pos = end + 1;
        size_t eq = kv.find('=');
        std::string k = kv.substr(0, eq), v = eq == std::string::npos ? "" : kv.substr(eq + 1);
        if (k == "event") s.event = v;
        else if (k == "car") s.car = v;
        else if (k == "players") s.players = std::atoi(v.c_str());
        else if (k == "split") s.split = std::atoi(v.c_str());
        else if (k == "car2") s.car2 = v;
        else if (k == "paint2") s.paint2 = std::atoi(v.c_str());
        else if (k == "mt2") s.mt2 = std::atoi(v.c_str());
        else if (k == "paint") s.paint = std::atoi(v.c_str());
        else if (k == "mt") s.mt = std::atoi(v.c_str());
        else if (k == "level") s.level = std::clamp(std::atoi(v.c_str()), 0, 3);
        else if (k == "course") s.course = v;
        else if (k == "page") s.page = v;
        else if (k == "laps") s.laps = std::atoi(v.c_str());
        else if (k == "place") s.place = std::atoi(v.c_str());
        else if (k == "catchup") s.catchup = std::atoi(v.c_str());
        else if (k == "wear") s.wear = std::atoi(v.c_str());
        else if (k == "qualify") s.qualify = std::atoi(v.c_str());
        else if (k == "ctire") s.ctire = std::atoi(v.c_str());
        else if (k == "wmode") s.wmode = std::atoi(v.c_str());
        else if (k == "oplan") // (tests) opponent plans: <plan>/<plan>/..., each as plan=
            for (size_t at = 0; at <= v.size();) {
                size_t slash = std::min(v.find('/', at), v.size());
                std::vector<int> pl;
                for (size_t q = at; q <= slash;) {
                    size_t dot = std::min(v.find('.', q), slash);
                    pl.push_back(std::atoi(v.substr(q, dot - q).c_str()));
                    q = dot + 1;
                }
                s.oplans.push_back(pl);
                at = slash + 1;
            }
        else if (k == "plan")
            for (size_t at = 0; at <= v.size();) {
                size_t dot = std::min(v.find('.', at), v.size());
                s.plan.push_back(std::atoi(v.substr(at, dot - at).c_str()));
                at = dot + 1;
            }
        else if (k == "order") s.order = std::atoi(v.c_str());
        else if (k == "ocars") s.ocars = std::atoi(v.c_str());
        else if (k == "classes") s.classes = v; // (Race Edition: multiclass, the other groups' keys joined by '+' (themes: theme:<id>); "off")
        else if (k == "ogroups") s.ogroups = v;
        else if (k == "mixeven") s.mix_even = std::atoi(v.c_str());
        else if (k == "race") s.race = v;
        else if (k == "champ") s.champ = v;
        else if (k == "save") s.save = v;
        else if (k == "naming") s.naming = std::atoi(v.c_str());
        else if (k == "grid") {
            for (size_t at = 0; at <= v.size() && int(s.grid.size()) < OpponentGrid::kMaxCars;) {
                size_t slash = std::min(v.find('/', at), v.size());
                s.grid.push_back(OpponentGrid::parse(v.substr(at, slash - at)));
                at = slash + 1;
            }
        } else if (k == "start") s.start = true;
        else if (k == "focus") s.focus_start = v == "start"; // (the home menu: the race's page, on Start race)
    }
    return s;
}

// "1'23.456" (or "--" for none).
std::string lap_time(double s) {
    if (s < 0) return "--";
    int ms = int(s * 1000.0 + 0.5);
    char b[32];
    if (ms >= 3600000) std::snprintf(b, sizeof(b), "%d:%02d'%02d.%03d", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60, ms % 1000);
    else if (ms >= 60000) std::snprintf(b, sizeof(b), "%d'%02d.%03d", ms / 60000, ms / 1000 % 60, ms % 1000);
    else std::snprintf(b, sizeof(b), "%d.%03d", ms / 1000, ms % 1000);
    return b;
}

class QuickRaceScreen : public Screen {
public:
    QuickRaceScreen() : script_(read_script()) {}
    // Opened from the home menu on one race or championship (a GT3R_QUICKRACE-style request).
    explicit QuickRaceScreen(const std::string& request) : script_(read_script(request.c_str())), from_home_(true) {}

    void update(App& app, double dt) override {
        app_ = &app;
        frame_dt_ = float(dt);
        if (!init_) init(app), content_ = app.content_revision();
        if (content_ != app.content_revision()) { // (the GT4 disc added on the course page: this page again, with its courses)
            const std::string page = page_ == Page::TrackDay || day_pick_ ? "page=day"
                                   : page_ == Page::TimeTrial || tt_pick_ ? "page=tt"
                                   : champ_at_ >= 0 && (page_ == Page::Champ || page_ == Page::ChampRound || champ_edit_ || champ_pick_)
                                       ? "champ=" + champ_section()
                                   : saved_name_.empty() ? "page=custom" : "race=" + saved_name_;
            app.pop();
            app.push(make_quick_race_screen(page));
            return;
        }
        if (in_race_) { // back from the race
            in_race_ = false;
            app.input().set_seats(std::nullopt); // (two players: the settings' controllers again)
            app.menu().suppress();
            const std::optional<menu::flow::GameResult> res = menu::flow::take_game_result();
            champ_result(app, res);
            took_result(res);
        }
        if (std::exchange(tt_away_, false)) { // back from a time trial run or replay
            app.menu().suppress();
            tt_records_of_.clear(), tt_replays_of_.clear();
        }
        if (std::exchange(day_away_, false)) day_back(app); // back from a track day's session
        sport::menu_music(app, dt); // (the home menu's music plays on through these pages)
        if (script_.have) run_script(app);
        if (naming_) {
            if (name_keyboard_.is_open())
                if (TextKeyboard::Result r = name_keyboard_.update(app.menu(), name_pointer_.take(), name_text_);
                    r != TextKeyboard::Result::None)
                    end_naming(app, r == TextKeyboard::Result::Done);
            return;
        }
        if (page_ == Page::Events || page_ == Page::Setup || page_ == Page::Custom || page_ == Page::Tires || page_ == Page::Classes || page_ == Page::Mix ||
            page_ == Page::Weekend || page_ == Page::Champ || page_ == Page::ChampRound || page_ == Page::TimeTrial || page_ == Page::TrackDay || page_ == Page::Drivers)
            pointer_actions(app);
        if (naming_) return;
        if (page_ == Page::Cars) update_cars(app);
        else if (page_ == Page::Courses) update_courses(app);
        else if (page_ == Page::Custom) update_custom(app);
        else if (page_ == Page::Tires) update_tires(app);
        else if (page_ == Page::Classes) update_classes(app);
        else if (page_ == Page::Mix) update_mix(app);
        else if (page_ == Page::Weekend) update_weekend(app);
        else if (page_ == Page::Champ) update_champ(app);
        else if (page_ == Page::ChampRound) update_champ_round(app);
        else if (page_ == Page::TimeTrial) update_tt(app);
        else if (page_ == Page::TrackDay) update_day(app);
        else if (page_ == Page::Drivers) update_drivers(app);
        else if (page_ == Page::Setup) update_setup(app);
        else update_events(app);
    }

    // (the pages are tapped directly; the pickers keep the pad)
    TouchLayout touch_layout() const override {
        if (name_keyboard_.is_open() || car_picker_.keyboard_open()) return TouchLayout::None; // (its keys are tapped directly)
        return page_ == Page::Cars || page_ == Page::Courses ? TouchLayout::Menu : TouchLayout::None;
    }

    // The custom race fills the window in the home menu's look (its design space); the other pages keep the 640 x 360 one.
    // The pages in Gran Turismo 3: Sport's look (drawn in the window's own units).
    bool sport_page() const {
        return page_ == Page::Custom || page_ == Page::Tires || page_ == Page::Classes || page_ == Page::Mix || page_ == Page::Weekend || page_ == Page::Cars ||
               page_ == Page::Courses || page_ == Page::Champ || page_ == Page::ChampRound || page_ == Page::TimeTrial || page_ == Page::TrackDay || page_ == Page::Drivers;
    }
    bool adaptive_ui() const override { return sport_page() && error_.empty() && !naming_ && !(page_ == Page::Cars && car_picker_.keyboard_open()); }
    bool clickable(float x, float y) const override {
        if (naming_) return name_keyboard_.is_open() && name_keyboard_.clickable(x, y);
        if (page_ == Page::Cars) return car_picker_.clickable(x, y);
        if (page_ == Page::Courses) return course_picker_.clickable(x, y);
        return hits_.at(x, y) != nullptr;
    }

    void on_event(App& app, const SDL_Event& e) override {
        // Which the player last used, a controller or the keyboard and mouse: a name is typed on the game's keys after a
        // controller's press (a pad has no letters).
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) via_pad_ = true;
        else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) via_pad_ = false;
        if (naming_) {
            name_event(app, e);
            return;
        }
        if (page_ == Page::Drivers) drivers_event(app, e);
        if (page_ == Page::Cars) car_picker_.event(app, e); // the pickers' pointer (online_pickers.h)
        else if (page_ == Page::Courses) course_picker_.event(e);
        else pointer_.event(e);
    }

    void render(App& app, Ui& ui) override {
        app_ = &app;
        // The home menu's tab behind the page: Time Trial's, a championship's (its pages, its series settings), else Race.
        sport::g_tab = page_ == Page::TrackDay || day_pick_ || picking_ == kDayCar ? 3
                     : page_ == Page::TimeTrial || tt_pick_ || picking_ == kTtCar ? 2
                     : page_ == Page::Champ || page_ == Page::ChampRound || champ_edit_ || champ_pick_ ? 1 : 0;
        render_page(app, ui);
        course_movie_.end_frame(); // (stopped when the card was not drawn)
        sport::g_tab = 0;
    }
    void render_page(App& app, Ui& ui) {
        // A screen pushed from another's update renders before its own first update.
        if (!init_) init(app), content_ = app.content_revision();
        ui.clear();
        hits_.clear();
        if (!error_.empty()) {
            ui.header("QUICK RACE", "");
            ui.text_center(150, error_, colors::kBad);
            footer_actions(ui, "", {{"{Triangle}: back", kFootBack}}, hits_, kHitFooter, pointer_);
            return;
        }
        if (page_ == Page::Cars) {
            car_picker_.render(app, ui);
            return;
        }
        if (page_ == Page::Courses) {
            course_picker_.render(app, ui, art_);
            return;
        }
        if (sport_page()) {
            sport::g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
            sv_ = sport::fit_view(ui, &sx_, &sy_);
        }
        if (page_ == Page::Custom) render_custom(app, ui);
        else if (page_ == Page::Tires) render_tires(app, ui);
        else if (page_ == Page::Classes) render_classes(app, ui);
        else if (page_ == Page::Mix) render_mix(app, ui);
        else if (page_ == Page::Weekend) render_weekend(app, ui);
        else if (page_ == Page::Champ) render_champ(app, ui);
        else if (page_ == Page::ChampRound) render_champ_round(app, ui);
        else if (page_ == Page::TimeTrial) render_tt(app, ui);
        else if (page_ == Page::TrackDay) render_day(app, ui);
        else if (page_ == Page::Drivers) render_drivers(app, ui);
        else if (page_ == Page::Setup) render_setup(app, ui);
        else render_events(app, ui);
        if (naming_) render_naming(ui);
    }

private:
    enum class Page { Events, Setup, Cars, Courses, Custom, Tires, Classes, Mix, Weekend, Champ, ChampRound, TimeTrial, TrackDay, Drivers };
    int tires_sel_ = 0; // the Tyres page's row
    int classes_sel_ = 0; // the Classes page's row (Race Edition)
    // The Choose opponents page (Race Edition): its tiles, what is ticked (used with Use these), its cursor.
    struct MixTile {
        std::string key, title, section;
        int tone = 0, cars = 0;
        int taken = 0; // (a class's page: the other class that has it, 1 ..; 0 none)
        int row = 0, col = 0;
        float y = 0; // in the list (design units)
    };
    std::vector<MixTile> mix_tiles_;
    int mix_sel_ = 0; // a tile, then the panel's: kMixShare ...
    float mix_scroll_ = 0, mix_wheel_ = 0;
    int mix_slot_ = -1;                          // the page is a multiclass race's class's (its slot); -1 the opponents'
    std::array<std::string, 4> slot_mix_{};      // each slot's mix chosen last: Left / Right come back to it
    int weekend_sel_ = 0; // the Weekend page's row (Race Edition)
    enum class Row { Car, Colour, Gearbox, Level, Course, Start };

    static constexpr float kListY = 26, kRowH = 16, kListW = 318;
    static constexpr int kListRows = 19;
    static constexpr float kSetupX = 12, kSetupR = 318, kSetupY = 234, kSetupH = 18; // the setup rows (under the car)
    // The championship page's layout (the custom race's is custom_layout()).
    static constexpr float kLeftX = 8, kLeftH = 16, kGridR = 632;
    static constexpr float kButtonY = 316, kButtonH = 24;
    static constexpr int kSetupCar = -1, kCustomCar = -2, kGroupCar = -3, kTtCar = -4, kCustomCar2 = -6; // what the car page chooses, or an opponent's (0 ..)
    int group_pick_slot_ = 0;          // kGroupCar: the Classes page's slot whose group the player's car is picked from
    std::optional<std::string> group_pick_undo_; // ... and the slot's group before (the player changed its own: a cancel restores it)
    enum Hit { kHitRow, kHitLeft, kHitRight, kHitButton, kHitFooter };
    enum Foot { kFootChoose, kFootBack };

    // --- pointer ------------------------------------------------------------------------

    // The pages' pointer, as the online lobby's: hover focuses a row; a click on an arrow steps its value, on a row chooses it
    // (a finger's first tap only focuses), on a button acts. A drag or the wheel scrolls the list.
    void pointer_actions(App& app) {
        using K = PointerInput::Action::Kind;
        for (const PointerInput::Action& a : pointer_.take()) {
            const Page page = page_;
            if (a.kind == K::Back) go_back(app);
            else if (a.kind == K::Hover || a.kind == K::Click) pointer_at(app, a);
            else if (page_ == Page::Events) scroll_list(a);
            else if (page_ == Page::Custom) scroll_grid(a);
            else if (page_ == Page::Mix) scroll_mix(app, a);
            else if (page_ == Page::Champ) scroll_standings(a);
            if (page_ != page || naming_) return; // (the rest was for a page no longer on screen)
        }
    }

    void pointer_at(App& app, const PointerInput::Action& a) {
        const bool click = a.kind == PointerInput::Action::Kind::Click;
        const HitArea* h = hits_.at(a.x, a.y);
        if (!h) return;
        if (h->id == kHitFooter) {
            if (click && h->arg == kFootBack) go_back(app);
            else if (click) confirm(app);
            return;
        }
        if (page_ == Page::Classes && h->arg >= kClassMixHit) { // (a class card's own button: its mix)
            classes_sel_ = h->arg - kClassMixHit + 2;
            if (click) open_mix(app, h->arg - kClassMixHit);
            return;
        }
        if (page_ == Page::Drivers) {
            if (click) drivers_click(app, h->arg, h->id == kHitLeft ? -1 : 1);
            return;
        }
        int& sel = page_ == Page::Events ? row_ : page_ == Page::Setup ? setup_sel_ : page_ == Page::Tires ? tires_sel_
                 : page_ == Page::Classes ? classes_sel_ : page_ == Page::Mix ? mix_sel_ : page_ == Page::Weekend ? weekend_sel_ : page_ == Page::Champ ? champ_sel_
                 : page_ == Page::ChampRound ? champ_round_sel_ : page_ == Page::TimeTrial ? (tt_list_ ? tt_rep_sel_ : tt_sel_)
                 : page_ == Page::TrackDay ? day_sel_ : custom_sel_;
        const int row = h->arg, id = h->id;
        const bool focused = sel == row;
        if (!focused) sel = row, delete_armed_ = false;
        if (!click) {
            if (!focused) picker_sound(app, "cursor");
        } else if (id == kHitLeft || id == kHitRight) {
            act(app, row, id == kHitLeft ? -1 : 1, false);
        } else if (id == kHitButton || focused || !a.finger) {
            act(app, row, 0, true);
        } else {
            picker_sound(app, "cursor");
        }
    }

    void act(App& app, int row, int h, bool cross) {
        if (page_ == Page::Events) choose_row(app);
        else if (page_ == Page::Setup) setup_action(app, setup_rows()[size_t(row)], h, cross);
        else if (page_ == Page::Tires) tires_action(app, row, h, cross);
        else if (page_ == Page::Classes) classes_action(app, row, h, cross);
        else if (page_ == Page::Mix) mix_action(app, row, h, cross);
        else if (page_ == Page::Weekend) weekend_action(app, row, h, cross);
        else if (page_ == Page::Champ) champ_action(app, row, h, cross);
        else if (page_ == Page::ChampRound) champ_round_action(app, row, h, cross);
        else if (page_ == Page::TimeTrial) tt_action(app, row, h, cross);
        else if (page_ == Page::TrackDay) day_action(app, row, h, cross);
        else custom_action(app, custom_rows()[size_t(row)], h, cross);
    }

    void confirm(App& app) {
        if (page_ == Page::Events) choose_row(app);
        else act(app, page_ == Page::Setup ? setup_sel_ : page_ == Page::Tires ? tires_sel_ : page_ == Page::Classes ? classes_sel_
                      : page_ == Page::Weekend ? weekend_sel_ : page_ == Page::Champ ? champ_sel_
                      : page_ == Page::ChampRound ? champ_round_sel_ : page_ == Page::TimeTrial ? (tt_list_ ? tt_rep_sel_ : tt_sel_)
                      : page_ == Page::TrackDay ? day_sel_ : custom_sel_, 0, true);
    }

    void go_back(App& app) {
        if (page_ == Page::Events) {
            app.save_config();
            app.pop();
            return;
        }
        picker_sound(app, "cancel");
        if (page_ == Page::TrackDay) { // (a day in progress ends; else back to the home menu)
            save_day(app);
            app.save_config();
            if (day_log_) return day_back(app);
            app.pop();
            return;
        }
        if (page_ == Page::TimeTrial) { // (the replays' list closes; else back to the home menu)
            delete_armed_ = false;
            if (std::exchange(tt_list_, false)) return;
            save_tt(app);
            app.save_config();
            app.pop();
            return;
        }
        if (page_ == Page::Drivers) app.input().set_seats(std::nullopt);
        if (page_ == Page::Mix && mix_slot_ >= 0) { // (a class's: back to the classes)
            page_ = Page::Classes;
            return;
        }
        if (page_ == Page::Tires || page_ == Page::Classes || page_ == Page::Mix || page_ == Page::Weekend || page_ == Page::Drivers) {
            page_ = Page::Custom;
            cur_sel_ = -1; // (the cursor lands on the race's row, not from the page's)
        } else if (page_ == Page::Custom && champ_edit_) { // (the series' settings: back to its page)
            end_series_edit(app);
        } else if (page_ == Page::Custom) {
            leave_custom(app);
        } else if (page_ == Page::ChampRound) {
            page_ = Page::Champ;
        } else if (page_ == Page::Champ) {
            leave_champ(app);
        } else {
            page_ = Page::Events;
            center_row();
        }
        if (from_home_ && page_ == Page::Events) { // (opened from the home menu: back to it, not to the old race list)
            app.save_config();
            app.pop();
        }
    }

    int last_first() const { return std::max(0, int(rows_.size()) - kListRows); }
    void center_row() { list_first_ = std::clamp(row_ - kListRows / 2, 0, last_first()); }

    void scroll_list(const PointerInput::Action& a) {
        using K = PointerInput::Action::Kind;
        if (a.kind == K::DragEnd) {
            list_drag_ = false;
        } else if (a.kind == K::Drag && a.sx < kListW) {
            if (!list_drag_) list_drag_ = true, drag_first_ = list_first_;
            list_first_ = std::clamp(drag_first_ - int(std::lround((a.y - a.sy) / kRowH)), 0, last_first());
        } else if (a.kind == K::Wheel && a.x < kListW) {
            list_first_ = std::clamp(list_first_ - int(std::lround(a.wheel * 3)), 0, last_first());
        }
    }

    // The custom race's lineup (a field bigger than its column): a drag or the wheel over it scrolls it (design units).
    float grid_content() const { return float(std::max(0, grid_.rows() - OpponentGrid::kLineup)) * kCarRowH; }
    void clamp_grid_scroll() { grid_scroll_ = std::clamp(grid_scroll_, 0.0f, std::max(0.0f, grid_content() - (lineup_bottom() - lineup_top()))); }
    void scroll_grid(const PointerInput::Action& a) {
        using K = PointerInput::Action::Kind;
        const float k = sv_.k > 0 ? sv_.k : 1;
        const float x = a.x / k, sx = a.sx / k, sy = a.sy / k; // (design units)
        if (a.kind == K::DragEnd) {
            grid_drag_ = false;
        } else if (a.kind == K::Drag && sx >= col_c_x() && sy >= lineup_top() && sy < lineup_bottom()) {
            if (!grid_drag_) grid_drag_ = true, drag_scroll_ = grid_scroll_;
            grid_scroll_ = drag_scroll_ - (a.y - a.sy) / k;
        } else if (a.kind == K::Wheel && x >= col_c_x()) {
            grid_scroll_ -= a.wheel * 3 * kCarRowH;
        }
        clamp_grid_scroll();
    }
    // Scrolls the lineup so the focused row (a key move) is in view.
    void follow_grid() {
        const std::vector<CustomRow> rows = custom_rows();
        if (custom_sel_ < 0 || size_t(custom_sel_) >= rows.size() || rows[size_t(custom_sel_)].col != 2) return;
        const UiRect& d = rows[size_t(custom_sel_)].d;
        if (d.y < lineup_top()) grid_scroll_ -= lineup_top() - d.y;
        else if (d.y + d.h > lineup_bottom()) grid_scroll_ += d.y + d.h - lineup_bottom();
        clamp_grid_scroll();
    }

    // --- data -------------------------------------------------------------------

    void init(App& app) {
        init_ = true;
        if (!app.vfs()) {
            error_ = "No disc loaded";
            return;
        }
        const struct Timed {
            u64 t0 = SDL_GetTicksNS();
            ~Timed() { LOG_INFO("Quick race: page opened in %.0f ms", double(SDL_GetTicksNS() - t0) / 1e6); }
        } timed;
        if (!db_.load(*app.vfs())) {
            error_ = db_.player_error();
            return;
        }
        car_picker_.set_database(db_);
        const std::shared_ptr<const MenuData> menus = menu_data(app);
        const std::shared_ptr<const game::GtData> data = menus->gt ? menus->gt : std::make_shared<const game::GtData>();
        gt_ = std::make_unique<game::GtMode>(data);
        concept_ = data->game == GameKind::Concept;
        power_hp_ = app.vfs() && language_units(app.vfs()->language()).power_hp;
        if (app.vfs()) units_ = language_units(app.vfs()->language());
        for (const data::Car& c : db_.cars()) {
            std::string model = db_.model_of(c);
            if (model.empty() || !app.vfs()->exists("cars/day/" + model)) continue; // as the race screen lists them
            PickerCar e{c.label, ascii(c.name.empty() ? c.label : c.name), model, -1, db_.mod_car(c.label) != nullptr, c.maker, 0, {}, {}, 0, {}};
            if (e.mod) e.name += mod_car_suffix(db_.mod_car(c.label));
            cars_.push_back(e);
        }
        std::sort(cars_.begin(), cars_.end(), [](const PickerCar& a, const PickerCar& b) { return a.name < b.name; });
        disc_cars_ = int(cars_.size());
        add_arcade_cars(app, db_, *data, cars_);
        facts_.assign(cars_.size(), std::nullopt);
        try {
            build_events(app, *data);
        } catch (const std::exception& e) { // (a disc whose events or menus cannot be read)
            LOG_WARN("Quick race: events: %s", e.what());
            categories_.clear(), events_.clear();
        }
        if (events_.empty()) {
            error_ = "No events found on the disc";
            return;
        }
        if (cars_.empty()) {
            error_ = "No cars found on the disc";
            return;
        }
        for (const data::Course& c : db_.courses())
            if (c.label.rfind("L_", 0) != 0 && has_course(app, c.label))
                courses_.push_back({c.label, ascii(c.name.empty() ? c.label : c.name)});
        grid_.attach(cars_, art_, car_picker_, [this](const std::string& l) { return grid_car(l); });
        // A Gran Turismo Concept disc: its single-race levels for skills, each car's own race (game::concept_car_race).
        grid_.set_concept_levels(concept_);
        const bool custom_race = concept_ ? !game::concept_car_race(gt_->data(), "", "", 0, false).empty()
                                          : db_.event(arcade_code("S", 1)) != nullptr;
        if (custom_race && !courses_.empty()) {
            has_custom_ = true;
            read_custom(app.config(), kCustomSection);
            custom_defaults(app);
            write_custom(app.config(), kCustomSection);
            read_saved(app);
            read_champs(app);
        }
        build_rows();
        // The last choices.
        const IniDocument& cfg = app.config();
        car_picker_.set_page(cfg.get("quickrace", "car_page").value_or("makers"));
        car_ = find_car(cfg.get("quickrace", "car").value_or(""));
        paint_ = std::max(0, std::atoi(cfg.get("quickrace", "paint").value_or("0").c_str()));
        manual_ = cfg.get("quickrace", "gearbox").value_or("at") == "mt";
        level_ = std::clamp(std::atoi(cfg.get("quickrace", "level").value_or("1").c_str()), 0, levels() - 1);
        arcade_course_ = cfg.get("quickrace", "course").value_or("");
        select_event(cfg.get("quickrace", "event").value_or(""));
        center_row();
    }

    // The list: the custom races, then the events by category.
    void build_rows() {
        rows_.clear();
        if (has_custom_) {
            rows_.push_back({-1, -1, -1});
            rows_.push_back({-1, -1, 0});
            for (size_t k = 0; k < saved_.size(); ++k) rows_.push_back({-1, -1, int(k) + 1});
            rows_.push_back({-1, -1, -1, -2}); // (Race Edition: the championships)
            rows_.push_back({-1, -1, -1, 0});
            for (size_t k = 0; k < champs_.size(); ++k) rows_.push_back({-1, -1, -1, int(k) + 1});
        }
        // Race Edition (base/edition.h): the custom races only; the game's own events (GT Mode's leagues,
        // licences, arcade) stay loaded (a custom race starts from one) but are not listed.
        for (const Category& c : categories_) {
            if (has_custom_ && !edition::kGameEvents) break;
            rows_.push_back({&c - categories_.data(), -1, -1});
            for (int e : c.events) rows_.push_back({&c - categories_.data(), e, -1});
        }
    }

    bool selectable(int r) const { return rows_[size_t(r)].event >= 0 || rows_[size_t(r)].custom >= 0 || rows_[size_t(r)].champ >= 0; }

    // Every event, by category: the GT Mode leagues in their menus' order, the licence tests,
    // the machine tests, then arcade mode's single race classes and time trials.
    void build_events(App& app, const game::GtData& data) {
        std::map<std::string, std::string> titles = menu_data(app)->titles;
        add_mod_event_titles(titles, data.catalog, data.db); // (mod events: their own titles)
        const game::Catalog& cat = data.catalog;
        auto playable = [&](const std::string& code) {
            const data::Event* ev = db_.event(code);
            return ev && has_course(app, ev->course);
        };
        auto add = [&](Category& c, QuickEvent e) {
            c.events.push_back(int(events_.size()));
            events_.push_back(std::move(e));
        };
        // GT Mode leagues: the series in the order of their league page (gt_mode.mbl), each
        // race as "<series> - Race n" ("Round n" in a championship).
        const std::vector<const game::RaceSeries*> ordered = ordered_series(*app.vfs(), cat);
        for (const auto& [tier, title] : kLeagues) {
            Category c{title, {}};
            for (const game::RaceSeries* s : ordered) {
                if (s->tier != tier) continue;
                std::string series = titles.count(s->page) ? titles[s->page] : std::string();
                for (size_t i = 0; i < s->races.size(); ++i) {
                    const std::string& code = s->races[i];
                    if (!playable(code)) continue;
                    std::string name = series.empty() ? course_name(db_.event(code)->course) : series;
                    if (s->races.size() > 1)
                        name += (s->championship() ? " - Round " : " - Race ") + std::to_string(i + 1);
                    if (series.empty() && s->races.size() == 1) name = course_name(db_.event(code)->course);
                    add(c, {code, code, name, Kind::Race, {}, {}});
                }
            }
            if (!c.events.empty()) categories_.push_back(std::move(c));
        }
        // Licence tests: "B-1 Practical Cornering I", in the licence order.
        {
            Category c{"Licence Tests", {}};
            for (const char* id : {"b", "a", "ib", "ia", "s", "d"})
                if (const game::LicenseCourse* l = cat.license(id))
                    for (const std::string& code : l->tests) {
                        if (!playable(code)) continue;
                        const data::Event* ev = db_.event(code);
                        std::string name = license_test_label(code);
                        if (titles.count(code)) name += "  " + titles[code];
                        // The test's car in the game's language (gt_mode §21, docs/dev/GT_MODE.md "Language").
                        add(c, {code, code, name, Kind::License, {},
                                ev->entries.empty() ? "" : game::license_car(db_, *ev, db_.language()).entry});
                    }
            if (!c.events.empty()) categories_.push_back(std::move(c));
        }
        // Machine tests (GT Mode's: the player's own car).
        {
            Category c{"Machine Tests", {}};
            static const std::pair<const char*, const char*> kTests[] = {
                {"M400", "0-400 m"}, {"M1000", "0-1000 m"}, {"MMAX", "Top Speed"}};
            for (const auto& [code, name] : kTests)
                if (playable(code)) add(c, {code, code, name, Kind::Machine, {}, {}});
            if (!c.events.empty()) categories_.push_back(std::move(c));
        }
        // Arcade single race: one entry per car class; the difficulty and course are chosen
        // in the setup, as on the arcade pages. Race codes A{E,N,H,P}{C,B,A,S}T0001, dirt A?AD0001.
        // A Gran Turismo Concept disc: its license tests, Single Race on road and dirt courses (each car's own race at the
        // level chosen, game::concept_car_race) and the pod race.
        if (concept_) build_concept_events(app, data, add);
        {
            Category c{"Arcade Single Race", {}};
            static const std::pair<const char*, const char*> kClasses[] = {
                {"C", "Class C"}, {"B", "Class B"}, {"A", "Class A"}, {"S", "Class S"}, {"D", "Dirt"}};
            for (const auto& [cls, name] : kClasses) {
                QuickEvent e{std::string("arcade_") + cls, arcade_code(cls, 1), std::string("Single Race - ") + name,
                             Kind::Arcade, cls, {}};
                if (db_.event(e.code)) add(c, e);
            }
            if (!c.events.empty()) categories_.push_back(std::move(c));
            for (const auto& [game, list] : data.arcade_courses)
                if (game == "SINGLE_RACE")
                    for (const game::GtData::ArcadeCourse& ac : list)
                        if (has_course(app, ac.course)) arcade_courses_.push_back(ac.course);
            if (arcade_courses_.empty())
                for (const data::Course& co : db_.courses())
                    if (!starts(co.label, "L_") && !co.name.empty() && has_course(app, co.label)) arcade_courses_.push_back(co.label);
        }
        // Arcade time trials (compulsory): the course with its fixed car.
        {
            Category c{"Arcade Time Trial", {}};
            std::vector<QuickEvent> tt;
            if (auto it = data.arcade_classes.find("CLASS_COMPULSORY"); it != data.arcade_classes.end())
                for (const game::GtData::ArcadeCar& a : it->second) {
                    if (a.race_code.empty() || !playable(a.race_code)) continue;
                    std::string car = car_name(a.label);
                    tt.push_back({a.race_code, a.race_code,
                                  "Time Trial - " + course_name(db_.event(a.race_code)->course) + (car.empty() ? "" : " (" + car + ")"),
                                  Kind::TimeAttack, {}, a.label});
                }
            std::sort(tt.begin(), tt.end(), [](const QuickEvent& a, const QuickEvent& b) { return a.code < b.code; });
            for (QuickEvent& e : tt) add(c, std::move(e));
            if (!c.events.empty()) categories_.push_back(std::move(c));
        }
        LOG_INFO("Quick race: %zu events in %zu categories, %zu cars", events_.size(), categories_.size(), cars_.size());
    }

    // A Gran Turismo Concept disc's events: its ten license tests (each with its test car), Single Race on road courses
    // and on dirt courses, and the pod race (the pod car on the pod course).
    template <class Add> void build_concept_events(App& app, const game::GtData& data, Add& add) {
        auto playable = [&](const std::string& code) {
            const data::Event* ev = db_.event(code);
            return ev && has_course(app, ev->course);
        };
        if (auto it = data.arcade_classes.find("CLASS_LICENSE"); it != data.arcade_classes.end()) {
            Category c{"License Tests", {}};
            for (size_t i = 0; i < it->second.size(); ++i) {
                const game::GtData::ArcadeCar& a = it->second[i];
                if (a.race_code.empty() || !playable(a.race_code)) continue;
                add(c, {a.race_code, a.race_code, "License " + std::to_string(i + 1) + " - " + course_name(db_.event(a.race_code)->course),
                        Kind::License, {}, a.label});
            }
            if (!c.events.empty()) categories_.push_back(std::move(c));
        }
        {
            Category c{"Single Race", {}};
            for (const auto& [cls, name] : {std::pair<const char*, const char*>{"S", "Single Race"}, {"D", "Single Race - Dirt"}}) {
                const std::string code = game::concept_car_race(data, "", "", 0, std::string(cls) == "D");
                if (!code.empty() && game::concept_dirt_entry(concept_entry_of(data, code)) == (std::string(cls) == "D"))
                    add(c, {std::string("concept_") + cls, code, name, Kind::Arcade, cls, {}});
            }
            if (!c.events.empty()) categories_.push_back(std::move(c));
        }
        const auto pod = data.arcade_classes.find("CLASS_PODRACE");
        if (pod != data.arcade_classes.end() && !pod->second.empty() && playable(pod->second[0].race_code)) {
            Category c{"Pod Race", {}};
            add(c, {pod->second[0].race_code, pod->second[0].race_code, "Pod Race", Kind::Pod, {}, pod->second[0].label});
            categories_.push_back(std::move(c));
        }
    }

    // The class entry whose race a Concept code is (its label; "" = none).
    static std::string concept_entry_of(const game::GtData& data, const std::string& code) {
        for (const auto& [cls, list] : data.arcade_classes)
            for (const game::GtData::ArcadeCar& a : list)
                for (int level = 0; level < game::kConceptLevels; ++level)
                    if (!a.race_code.empty() && game::concept_race_code(a.race_code, level) == code) return a.label;
        return {};
    }

    // "L0B0003" -> "B-3", "LIA0007" -> "IA-7", "L0R0001" -> "R-1".
    static std::string arcade_code(const std::string& cls, int level) {
        static const char kLevel[] = "ENHP";
        std::string code = std::string("A") + kLevel[std::clamp(level, 0, 3)];
        return code + (cls == "D" ? "AD" : cls + "T") + "0001";
    }

    bool has_course(App& app, const std::string& label) { return !course_file_path(*app.vfs(), label).empty(); }

    std::string course_name(const std::string& label) const {
        for (const data::Course& c : db_.courses())
            if (c.label == label && !c.name.empty()) return ascii(c.name);
        return db_.courses().empty() ? label : game::missing_course_name(label);
    }

    // A car id the menus use (base car label, or a variant / arcade car label) -> its base car.
    std::string base_car(const std::string& id) const {
        for (const std::string& l : {id, "_" + id}) {
            if (db_.car(l)) return l;
            if (const data::CarVariant* v = db_.variant(l)) return v->car;
            for (const data::CarVariant& v : db_.arcade_cars())
                if (v.label == l && db_.car(v.car)) return v.car;
        }
        return {};
    }

    std::string car_name(const std::string& id) const {
        const data::Car* c = db_.car(base_car(id));
        return c ? ascii(c->latin_name.empty() ? c->label : c->latin_name) : std::string();
    }

    int find_car(const std::string& label) const {
        for (size_t i = 0; i < cars_.size(); ++i)
            if (car_key(cars_[i]) == label) return int(i);
        return -1;
    }

    // A label's place on the list: the class pages' arcade car or the car itself, else an event entry's car.
    int grid_car(const std::string& label) const {
        const int k = find_car(label);
        return k >= 0 ? k : find_car(base_car(label));
    }

    // The car page's classes for a race on this kind of course.
    const game::CarFacts& car_facts(int i) {
        std::optional<game::CarFacts>& f = facts_[size_t(i)];
        if (!f) {
            const PickerCar& c = cars_[size_t(i)];
            f = game::online_car_facts(db_, &gt_->data(), c.arcade.empty() ? game::online_car_from_db(db_, c.label, 0)
                                                                            : game::online_car_from_arcade(db_, c.arcade, 0));
        }
        return *f;
    }
    void assign_classes(bool dirt) {
        assign_car_classes(cars_, dirt, [this](int i) -> const game::CarFacts& { return car_facts(i); });
    }
    // A car's class on a course's surface (game::car_class: its class list's, else by its figures; the car page leaves a car
    // with an arcade version of its own out of the classes, this does not).
    int car_class_of(int i, bool dirt) { return i >= 0 && size_t(i) < cars_.size() ? game::car_class(car_facts(i), dirt) : -1; }

    const QuickEvent& event() const { return events_[size_t(rows_[size_t(row_)].event)]; }

    // The race code to run (arcade: of the chosen difficulty).
    std::string event_code() const {
        const QuickEvent& e = event();
        if (e.kind != Kind::Arcade) return e.code;
        if (!concept_) return arcade_code(e.arcade_class, level_);
        // A Concept disc: the car's own race at the level, else the first race of the course's kind at that level.
        const bool dirt = e.arcade_class == "D";
        std::string code;
        if (own_car_ && car_ >= 0 && size_t(car_) < cars_.size()) code = concept_race(cars_[size_t(car_)].label, level_, dirt);
        return code.empty() ? game::concept_race_code(e.code, level_) : code;
    }
    // The levels of an arcade race: GT3's four difficulties, a Concept disc's three single-race levels.
    int levels() const { return concept_ ? OpponentGrid::kConceptSkills : OpponentGrid::kSkills; }

    // The courses an arcade class races on: dirt courses for the dirt class, else the others.
    std::vector<std::string> arcade_courses() const {
        std::vector<std::string> out;
        bool dirt = event().arcade_class == "D";
        for (const std::string& l : arcade_courses_)
            if (dirt_course(l) == dirt) out.push_back(l);
        return out.empty() ? arcade_courses_ : out;
    }

    bool dirt_course(const std::string& label) const {
        bool dirt = false;
        for (const data::Course& c : db_.courses())
            if (c.label == label) dirt = c.surface == 2;
        return dirt;
    }

    std::string event_course() const {
        const QuickEvent& e = event();
        if (e.kind == Kind::Arcade) {
            std::vector<std::string> list = arcade_courses();
            if (std::find(list.begin(), list.end(), arcade_course_) != list.end()) return arcade_course_;
            return list.empty() ? std::string() : list.front();
        }
        const data::Event* ev = db_.event(e.code);
        return ev ? ev->course : std::string();
    }

    void select_event(const std::string& id) {
        row_ = -1;
        for (size_t r = 0; r < rows_.size(); ++r)
            if (selectable(int(r)) && row_ < 0) row_ = int(r); // the list's first item by default
        for (size_t r = 0; r < rows_.size(); ++r)
            if (rows_[r].event >= 0 && (events_[size_t(rows_[r].event)].id == id || events_[size_t(rows_[r].event)].code == id))
                row_ = int(r);
    }

    // The car a race starts with when none was chosen yet: the event's first opponent's.
    void default_car() {
        const QuickEvent& e = event();
        own_car_ = e.test_car.empty();
        if (car_ >= 0) return;
        if (const data::Event* ev = db_.event(event_code()); ev && !ev->entries.empty())
            car_ = find_car(base_car(e.kind == Kind::License && !e.test_car.empty() ? e.test_car : ev->entries[0]));
        if (car_ < 0) car_ = find_car("r34_gtr_v_99");
        if (car_ < 0) car_ = 0;
        paint_ = 0;
    }

    // --- event page -------------------------------------------------------------------

    struct ListRow {
        ptrdiff_t category;
        int event;  // -1 = the category's heading, or a custom race
        int custom; // 0 the custom race, n a saved one (saved_[n - 1]), -1 = none
        int champ = -1; // (Race Edition) 0 a new championship, n one (champs_[n - 1]), -2 their heading, -1 none
    };

    void step_row(int d) {
        int r = row_;
        do r += d;
        while (r >= 0 && r < int(rows_.size()) && !selectable(r));
        if (r >= 0 && r < int(rows_.size())) row_ = r;
    }

    void update_events(App& app) {
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle)) {
            go_back(app);
            return;
        }
        if (!error_.empty()) return;
        int before = row_;
        if (int v = m.vertical()) step_row(v > 0 ? 1 : -1);
        int h = m.horizontal();
        if (m.pressed(PadButton::L1)) h = -1;
        if (m.pressed(PadButton::R1)) h = 1;
        if (h) { // the previous / next category
            ptrdiff_t cat = rows_[size_t(row_)].category + (h > 0 ? 1 : -1);
            for (size_t r = 0; r < rows_.size(); ++r)
                if (rows_[r].category == cat && selectable(int(r))) {
                    row_ = int(r);
                    break;
                }
        }
        if (row_ != before) {
            center_row();
            picker_sound(app, "cursor");
        }
        if (m.pressed(PadButton::Cross)) choose_row(app);
    }

    void choose_row(App& app) {
        if (const int c = rows_[size_t(row_)].champ; c >= 0) open_champ(app, c == 0 ? new_champ(app) : champs_[size_t(c - 1)].section);
        else if (rows_[size_t(row_)].custom >= 0) open_custom(app);
        else choose_event(app);
    }

    void choose_event(App& app) {
        picker_sound(app, "ok");
        default_car();
        page_ = Page::Setup;
        setup_sel_ = int(setup_rows().size()) - 1; // on Start
        remember(app);
    }

    void render_events(App& app, Ui& ui) {
        if (!edition::kGameEvents && has_custom_) ui.header("QUICK RACE", "Your races: any car, any course");
        else ui.header("QUICK RACE", concept_ ? "Any event, any car - practice: nothing goes into the game's save"
                                         : "Any event, any car - practice: nothing goes into the GT Mode save");
        for (int i = 0; i < kListRows && list_first_ + i < int(rows_.size()); ++i) {
            const ListRow& r = rows_[size_t(list_first_ + i)];
            float y = kListY + float(i) * kRowH;
            if (!selectable(list_first_ + i)) {
                ui.text(12, y + 4, r.champ == -2 ? "Championships" : r.category < 0 ? "Custom Races" : categories_[size_t(r.category)].title,
                        colors::kAccent);
                continue;
            }
            bool sel = list_first_ + i == row_;
            if (sel) ui.fill_round(8, y, kListW - 8, kRowH - 1, 3, colors::kHighlight);
            hits_.add({8, y, kListW - 8, kRowH}, kHitRow, list_first_ + i);
            const std::string name = r.champ == 0 ? "New championship" : r.champ > 0 ? champ_list_name(champs_[size_t(r.champ - 1)].c)
                                   : r.custom == 0 ? "New custom race" : r.custom > 0 ? saved_[size_t(r.custom - 1)].name : events_[size_t(r.event)].name;
            ui.text(24, y + 4, Ui::clip(name, kListW - 30), sel ? colors::kAccent : colors::kText);
        }
        ui.scrollbar(UiRect{8, kListY, kListW - 6, kListRows * kRowH}, float(rows_.size()) * kRowH, float(list_first_) * kRowH);
        if (const int c = rows_[size_t(row_)].champ; c >= 0) render_champ_info(app, ui, c);
        else if (const int c = rows_[size_t(row_)].custom; c >= 0) render_custom_info(app, ui, c ? saved_[size_t(c - 1)] : last_custom_);
        else render_info(app, ui, true);
        footer_actions(ui, "{Up/Down}: event   {L1}/{R1} or {Left/Right}: category", {{"{Cross}: choose", kFootChoose}, {"{Triangle}: back", kFootBack}},
                       hits_, kHitFooter, pointer_);
    }

    // A course's still with its logo in `still`, framed; its map or name without one.
    void course_art(App& app, Ui& ui, const std::string& course, const SDL_FRect& still) {
        // Licence sections ("L_deepforest1a") show their course's art ("deepforest").
        std::string art = course;
        if (starts(art, "L_")) {
            art = art.substr(2);
            while (!art.empty() && (std::isdigit(u8(art.back())) || (art.size() > 1 && std::isdigit(u8(art[art.size() - 2])))))
                art.pop_back();
        }
        ui.fill_round(still.x - 2, still.y - 2, still.w + 4, still.h + 4, 4, colors::kOutline);
        if (!art_.course_still(app, art, still, true)) {
            ui.fill(still.x, still.y, still.w, still.h, colors::kPanel);
            if (!art_.course_map(app, art, SDL_FRect{still.x + 90, still.y + 10, still.w - 180, still.h - 20}))
                ui.text_center_in(still.x, still.w, still.y + still.h / 2 - 4, course_name(course), colors::kDim);
        } else {
            art_.course_logo(app, art, SDL_FRect{still.x + 4, still.y + still.h - 34, 96, 30});
        }
    }

    // The event at the right: the course's still, the name, course, laps, field, rules and
    // opponents (the setup page shows it without the opponents, its rows below).
    void render_info(App& app, Ui& ui, bool full) {
        const float x = 330, w = 302;
        const QuickEvent& e = event();
        std::string code = event_code(), course = event_course();
        const data::Event* ev = db_.event(code);
        course_art(app, ui, course, SDL_FRect{x, 28, w, 128});
        float y = 162;
        ui.text(x, y, Ui::clip(e.name, w), colors::kAccent);
        y += 14;
        auto line = [&](std::string label, const std::string& value, Color c = colors::kText) {
            for (const std::string& l : Ui::wrap(value, w - 70)) {
                ui.text(x, y, label, colors::kDim);
                ui.text(x + 70, y, l, c);
                y += 11;
                label.clear(); // on the first line only
            }
        };
        std::string lc = course_name(course);
        line("Course", e.kind == Kind::Arcade && full ? lc + "  (chosen in the setup)" : lc);
        if (ev) {
            std::string laps;
            race::EventStart st = race::event_start(*ev);
            if (e.kind == Kind::Machine) laps = code == "MMAX" ? "top speed run" : "standing start to the mark";
            else if (e.kind == Kind::TimeAttack) laps = std::to_string(race::kTimeTrialLaps) + " lap"; // (presentation §B7)
            else if (ev->laps == 0 && st.time_limit_s > 0) laps = std::to_string(int(st.time_limit_s / 60 + 0.5)) + " minutes";
            else if (ev->laps) laps = std::to_string(ev->laps) + (ev->laps == 1 ? " lap" : " laps");
            if (!laps.empty()) line(e.kind == Kind::Race || e.kind == Kind::Arcade || e.kind == Kind::Pod ? "Race" : "Run", laps);
            std::optional<game::EventRules> r = gt_ ? gt_->rules(code) : std::nullopt;
            if (e.kind == Kind::Race || e.kind == Kind::Arcade || e.kind == Kind::Pod)
                line("Field", std::to_string(r && r->cars ? r->cars : int(ev->cars_in_race)) + " cars");
            if (r && e.kind == Kind::License && r->license_ms[0]) {
                std::string t = "gold " + lap_time(r->license_ms[0] / 1000.0);
                if (r->license_ms[1]) t += "  silver " + lap_time(r->license_ms[1] / 1000.0);
                if (r->license_ms[2]) t += "  bronze " + lap_time(r->license_ms[2] / 1000.0);
                line("Targets", t);
            }
            if (!e.test_car.empty()) line("Car", car_name(e.test_car) + " (the test's car, or your own)");
            std::string rules = rules_text(r);
            if (!rules.empty()) line("Rules", rules + " (not enforced)", colors::kDim);
            if (full && (e.kind == Kind::Race || e.kind == Kind::Arcade)) {
                std::vector<std::string> names;
                for (const std::string& v : ev->entries) {
                    std::string n = car_name(v);
                    if (!n.empty() && std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
                }
                std::string all;
                for (size_t i = 0; i < names.size(); ++i) all += (i ? ", " : "") + names[i];
                if (!all.empty()) {
                    // The opponents fill the rest of the panel.
                    std::vector<std::string> lines = Ui::wrap(all, w - 70);
                    for (size_t i = 0; i < lines.size() && y < Ui::kHeight - 40; ++i) {
                        if (i == 0) ui.text(x, y, "Opponents", colors::kDim);
                        ui.text(x + 70, y, y + 11 >= Ui::kHeight - 40 && i + 1 < lines.size() ? Ui::clip(lines[i] + " ...", w - 70) : lines[i],
                                colors::kText);
                        y += 11;
                    }
                }
            }
        }
        if (full && !last_result_.empty()) ui.text(x, Ui::kHeight - 30, Ui::clip(last_result_, w), colors::kGood);
    }

    // The event's entry rules, as GT mode checks them (info only here).
    std::string rules_text(const std::optional<game::EventRules>& r) const {
        if (!r) return {};
        std::vector<std::string> parts;
        static const char* const kLic[] = {"", "B", "A", "IB", "IA", "S", "R"};
        if (r->required_license > 0 && r->required_license < 7) parts.push_back(std::string(kLic[r->required_license]) + " licence");
        static const char* const kDrive[] = {"", "FF", "FR", "4WD", "MR", "RR"};
        if (r->drivetrain > 0 && r->drivetrain < 6) parts.push_back(std::string(kDrive[r->drivetrain]) + " only");
        if (r->aspiration == 1) parts.push_back("NA only");
        if (r->aspiration == 2) parts.push_back("turbo only");
        if (r->car_class == 1) parts.push_back("race cars");
        if (r->car_class == 2) parts.push_back("tuned cars");
        if (r->car_class == 3) parts.push_back("stock production cars");
        if (r->dirt_tires) parts.push_back("dirt tyres");
        if (!r->regulation.empty())
            for (const data::Regulation& g : db_.regulations())
                if (g.label == r->regulation) parts.push_back("listed cars only (" + std::to_string(g.cars.size()) + ")");
        std::string out;
        for (size_t i = 0; i < parts.size(); ++i) out += (i ? ", " : "") + parts[i];
        return out;
    }

    // Why a car could not enter the event in GT mode (stock car; "" = it could).
    std::string car_note(int i) const {
        if (!gt_ || i < 0 || size_t(i) >= cars_.size()) return {};
        const QuickEvent& e = event();
        if (e.kind != Kind::Race) return {};
        std::optional<game::GarageCar> gc = gt_->make_car(cars_[size_t(i)].label);
        if (!gc) return {};
        game::EntryResult r = gt_->check_entry(e.code, *gc);
        std::vector<std::string> why;
        if (r.regulation) why.push_back("not on the event's list");
        if (r.drivetrain) why.push_back("drivetrain");
        if (r.aspiration) why.push_back("aspiration");
        if (r.car_class) why.push_back("car class");
        if (why.empty()) return {};
        std::string out = "GT Mode would refuse it (";
        for (size_t k = 0; k < why.size(); ++k) out += (k ? ", " : "") + why[k];
        return out + ") - allowed here";
    }

    // --- setup page -------------------------------------------------------------------

    std::vector<Row> setup_rows() const {
        std::vector<Row> rows = {Row::Car};
        if (own_car_) rows.push_back(Row::Colour);
        rows.push_back(Row::Gearbox);
        if (event().kind == Kind::Arcade) rows.push_back(Row::Level), rows.push_back(Row::Course);
        rows.push_back(Row::Start);
        return rows;
    }

    int paint_count(App& app) { return std::max(1, int(car_picker_.paints(app, cars_[size_t(car_)]).size())); }

    void update_setup(App& app) {
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle)) {
            go_back(app);
            return;
        }
        std::vector<Row> rows = setup_rows();
        int n = int(rows.size());
        if (int v = m.vertical()) {
            setup_sel_ = (setup_sel_ + v + n) % n;
            picker_sound(app, "cursor");
        }
        setup_sel_ = std::clamp(setup_sel_, 0, n - 1);
        int h = m.horizontal();
        if (m.pressed(PadButton::L1)) h = -10;
        if (m.pressed(PadButton::R1)) h = 10;
        if (h || m.pressed(PadButton::Cross)) setup_action(app, rows[size_t(setup_sel_)], h, m.pressed(PadButton::Cross));
    }

    void setup_action(App& app, Row row, int h, bool cross) {
        const QuickEvent& e = event();
        switch (row) {
        case Row::Car:
            if (cross) {
                picking_ = kSetupCar;
                assign_classes(dirt_course(event_course()));
                car_picker_.set_sport(true, "Quick race \xe2\x80\xba Your car");
                car_picker_.open(app, art_, db_, cars_, car_, own_car_ ? paint_ : 0, [this](int i, int) { return car_note(i); });
                page_ = Page::Cars;
                picker_sound(app, "ok");
                return;
            }
            if (!e.test_car.empty() && ((own_car_ && car_ == 0 && h < 0) || (!own_car_ && h > 0))) {
                own_car_ = !own_car_; // the test's car sits before the first car
            } else if (own_car_) {
                int n = disc_cars_; // (the class pages' arcade cars follow them: the same cars again)
                if (car_ >= n) car_ = std::max(find_car(cars_[size_t(car_)].label), 0);
                car_ = std::clamp(car_ + h, 0, n - 1);
                if (std::abs(h) == 1) car_ = (car_ + n) % n;
                paint_ = 0;
            } else {
                own_car_ = true;
                car_ = h > 0 ? 0 : int(cars_.size()) - 1;
            }
            break;
        case Row::Colour: paint_ = (paint_ + (h < 0 ? -1 : 1) + paint_count(app)) % paint_count(app); break;
        case Row::Gearbox: manual_ = !manual_; break;
        case Row::Level: level_ = (level_ + (h < 0 ? -1 : 1) + levels()) % levels(); break;
        case Row::Course: {
            std::vector<std::string> list = arcade_courses();
            if (list.empty()) break;
            auto it = std::find(list.begin(), list.end(), event_course());
            int i = it == list.end() ? 0 : int(it - list.begin());
            arcade_course_ = list[size_t((i + (h < 0 ? -1 : 1) + int(list.size())) % int(list.size()))];
            break;
        }
        case Row::Start:
            if (cross) start_race(app);
            return;
        }
        picker_sound(app, "cursor");
        remember(app);
    }

    void render_setup(App& app, Ui& ui) {
        const QuickEvent& e = event();
        ui.header("QUICK RACE", e.name);
        render_info(app, ui, false);
        // The car at the left: turning in the arcade showroom, with its paint.
        const PickerCar& c = cars_[size_t(car_)];
        PickerCar shown = c;
        int paint = paint_;
        if (!own_car_) {
            int k = find_car(base_car(e.test_car));
            if (k >= 0) shown = cars_[size_t(k)];
            paint = 0;
        }
        const SDL_FRect stage{8, 28, 310, 170};
        ui.fill_round(stage.x, stage.y, stage.w, stage.h, 6, colors::kPanel);
        turntable_.draw(app, stage, db_, shown, paint, art_);
        ui.text(16, 204, Ui::clip(own_car_ ? c.name : car_name(e.test_car), 300), colors::kText);
        if (own_car_)
            if (std::string note = car_note(car_); !note.empty())
                ui.text(16, 217, Ui::clip(note, 300), colors::kDim);
        // The rows.
        std::vector<Row> rows = setup_rows();
        std::vector<PaintInfo> pal = car_picker_.paints(app, c);
        for (size_t i = 0; i < rows.size(); ++i) {
            const float y = kSetupY + float(i) * kSetupH;
            const bool f = int(i) == setup_sel_;
            const UiRect row{kSetupX - 4, y, kSetupR - kSetupX + 4, kSetupH - 1};
            if (f) ui.fill_round(row.x, row.y, row.w, row.h, 4, colors::kHighlight);
            hits_.add(row, kHitRow, int(i));
            const UiRect arrows{kSetupX + 80, y + 1, kSetupR - kSetupX - 84, kSetupH - 3};
            const float vx = arrows.x + 30; // (where value_arrows puts the value)
            std::string label, value;
            float indent = 0;
            switch (rows[i]) {
            case Row::Car:
                label = "Car";
                if (own_car_) {
                    if (art_.car_icon(app, car_icon_name(c), SDL_FRect{vx, y + 1, 26, 14})) indent = 30;
                    value = c.name;
                } else {
                    value = "The test's car: " + car_name(e.test_car);
                }
                break;
            case Row::Colour: {
                label = "Colour";
                int cur = std::clamp(paint_, 0, std::max(0, int(pal.size()) - 1));
                if (!pal.empty()) draw_paint_chip(ui, vx, y + 4, 18, 9, pal[size_t(cur)].rgb, false), indent = 24;
                std::string pname = pal.empty() ? "" : pal[size_t(cur)].name;
                value = (pname.empty() ? "" : pname + "  ") + std::to_string(cur + 1) + " of " + std::to_string(std::max<size_t>(1, pal.size()));
                break;
            }
            case Row::Gearbox: label = "Transmission"; value = manual_ ? "Manual" : "Automatic"; break;
            case Row::Level: label = concept_ ? "Level" : "Difficulty"; value = OpponentGrid::skill_name(level_, concept_); break;
            case Row::Course: label = "Course"; value = course_name(event_course()); break;
            case Row::Start: label = "Start race"; break;
            }
            ui.text(kSetupX + 4, y + 4, label, f ? colors::kAccent : rows[i] == Row::Start ? colors::kGood : colors::kText);
            if (rows[i] != Row::Start) value_arrows(ui, arrows, value, colors::kText, hits_, kHitLeft, kHitRight, int(i), pointer_, indent);
        }
        if (!last_result_.empty()) ui.text(330, Ui::kHeight - 30, Ui::clip(last_result_, 302), colors::kGood);
        footer_actions(ui, "{Up/Down}: choose   {Left/Right}: change", {{"{Cross}: choose", kFootChoose}, {"{Triangle}: events", kFootBack}}, hits_,
                       kHitFooter, pointer_);
    }

    void update_cars(App& app) {
        CarPicker::Result r = car_picker_.update(app);
        if (r == CarPicker::Result::None) return;
        if (picking_ == kDayCar) { // (the Track Day page's car; from the pits, straight back out in it)
            page_ = Page::TrackDay;
            picking_ = kSetupCar;
            if (r == CarPicker::Result::Chosen) day_.car = car_picker_.car(), day_.paint = car_picker_.paint(), save_day(app);
            if (std::exchange(day_swap_, false)) start_day(app);
            return;
        }
        if (picking_ == kTtCar) { // (the Time Trial page's car)
            page_ = Page::TimeTrial;
            picking_ = kSetupCar;
            if (r == CarPicker::Result::Chosen) tt_car_ = car_picker_.car(), tt_paint_ = car_picker_.paint(), save_tt(app);
            return;
        }
        page_ = picking_ == kSetupCar ? Page::Setup : picking_ == kGroupCar ? Page::Classes : Page::Custom;
        if (picking_ == kGroupCar) { // (the Classes page: the player into a group, with one of its cars)
            car_picker_.lock_filter("");
            if (r == CarPicker::Result::Chosen) {
                custom_.car = car_picker_.car();
                custom_.paint = car_picker_.paint();
                custom_.my_slot = group_pick_slot_;
            } else if (group_pick_undo_) {
                slot_keys()[size_t(group_pick_slot_)] = *group_pick_undo_;
            }
            group_pick_undo_.reset();
            apply_opponent_cars(app);
            if (r == CarPicker::Result::Chosen) place_at_back_of_class(app);
            remember(app);
            picking_ = kSetupCar;
            return;
        }
        if (r == CarPicker::Result::Chosen) {
            if (picking_ == kSetupCar) {
                car_ = car_picker_.car();
                paint_ = car_picker_.paint();
                own_car_ = true;
            } else if (picking_ == kCustomCar) {
                custom_.car = car_picker_.car();
                custom_.paint = car_picker_.paint();
                apply_opponent_cars(app);
            } else if (picking_ == kCustomCar2) {
                custom_.car2 = car_picker_.car();
                custom_.paint2 = car_picker_.paint();
                if (multiclass_on()) apply_opponent_cars(app); // (its class joins the race)
            } else {
                grid_.set_car(picking_, car_picker_.car(), car_picker_.paint());
                // An opponent's own car unlike Opponents vehicle's: Any, the lineup as it now is.
                const int c = car_picker_.car(), mine = custom_.car;
                const bool fits = custom_.opponent_cars == kOcModel ? c == mine : opponent_fits(c, mine);
                if (!fits) custom_.opponent_cars = kOcAny;
            }
            remember(app);
        }
        picking_ = kSetupCar;
    }

    // --- custom race ------------------------------------------------------------------

    void read_custom(const IniDocument& cfg, const std::string& section) {
        custom_ = {};
        origin_ = cfg, stood_ = {}, origin_section_ = section; // (what is missing now is kept: keep_missing)
        custom_.course = cfg.get(section, "course").value_or("");
        custom_.laps = std::clamp(std::atoi(cfg.get(section, "laps").value_or("3").c_str()), 1, kMaxLaps);
        custom_.car = find_car(cfg.get(section, "car").value_or(""));
        custom_.paint = std::max(0, std::atoi(cfg.get(section, "paint").value_or("0").c_str()));
        custom_.manual = cfg.get(section, "gearbox").value_or("at") == "mt";
        custom_.catch_up = cfg.get(section, "catch_up").value_or("off") == "on";
        custom_.fastest_first = cfg.get(section, "grid_order").value_or("listed") == "fastest";
        custom_.tod = race::TimeOfDay::time_index(cfg.get(section, "time_of_day").value_or("track")); // (ours)
        custom_.tod_speed = race::TimeOfDay::speed_index(std::atoi(cfg.get(section, "time_speed").value_or("0").c_str()));
        custom_.tire_wear = cfg.get(section, "tire_wear").value_or("off") == "on";
        custom_.qualifying = cfg.get(section, "qualifying").value_or("off") == "on";
        custom_.controlled_tires = cfg.get(section, "controlled_tires").value_or("on") != "off";
        custom_.wear_mode = wear_mode_index(cfg.get(section, "wear_rate").value_or("realistic"));
        fit_wear_mode();
        const std::string oc = cfg.get(section, "opponent_cars").value_or("any");
        for (int k = 0; k < kOcCount; ++k)
            if (oc == kOpponentCarKeys[k]) custom_.opponent_cars = k;
        custom_.bop = cfg.get(section, "bop").value_or("on") != "off";
        custom_.multiclass = cfg.get(section, "multiclass").value_or("off") == "on";
        custom_.practice_minutes = std::clamp(std::atoi(cfg.get(section, "practice_minutes").value_or("0").c_str()), 0, 120);
        custom_.qualifying_minutes = std::clamp(std::atoi(cfg.get(section, "qualifying_minutes").value_or("0").c_str()), 0, 120);
        // (class1 .. 4, theme1 .. 4; before Race by, class2 .. 4 only: class 1 the player's car's, my_slot 0)
        custom_.by_theme = cfg.get(section, "multi_by").value_or("class") == "theme";
        custom_.my_slot = std::clamp(std::atoi(cfg.get(section, "my_slot").value_or("0").c_str()), 0, 3);
        for (int k = 0; k < 4; ++k) {
            custom_.class_slots[size_t(k)] = cfg.get(section, "class" + std::to_string(k + 1)).value_or("");
            custom_.theme_slots[size_t(k)] = cfg.get(section, "theme" + std::to_string(k + 1)).value_or("");
        }
        // (two players on one screen; a championship has one)
        custom_.players = cfg.get(section, "players").value_or("1") == "2" && section.rfind(kChampSection, 0) != 0 ? 2 : 1;
        custom_.split_top = cfg.get(section, "split").value_or("top") != "side";
        custom_.car2 = find_car(cfg.get(section, "car2").value_or(""));
        custom_.paint2 = std::max(0, std::atoi(cfg.get(section, "paint2").value_or("0").c_str()));
        custom_.manual2 = cfg.get(section, "gearbox2").value_or("at") == "mt";
        for (int p = 0; p < 2; ++p)
            custom_.aids[size_t(p)] = std::clamp(std::atoi(cfg.get(section, "aids" + std::to_string(p + 1)).value_or("-1").c_str()), -1, 2);
        const std::string groups = cfg.get(section, "opponent_groups").value_or(""); // (split's pieces look into it)
        for (const std::string_view g : split(groups, '|')) {
            const std::string_view k = trim(g); // (one with control characters: written by a build that kept freed memory)
            if (!k.empty() && std::none_of(k.begin(), k.end(), [](char c) { return u8(c) < 0x20; })) custom_.mix.groups.emplace_back(k);
        }
        custom_.mix.even = cfg.get(section, "opponent_share").value_or("cars") == "even";
        custom_.mix.seed = u32(std::max(0, std::atoi(cfg.get(section, "opponent_mix").value_or("0").c_str())));
        grid_.set_players(custom_.players);
        grid_.read(cfg, section);
        settle_dropped_groups();
    }

    // A race saved when mod cars had classes in common (GT3, NASCAR ...): the mod its cars are from in such a class's place.
    void settle_dropped_groups() {
        std::vector<std::string> mods;
        auto add = [&](const game::CarClassEntry* e) {
            if (e && !e->pack.empty() && std::find(mods.begin(), mods.end(), e->pack) == mods.end()) mods.push_back(e->pack);
        };
        add(race_entry(custom_.car));
        for (int k = 0; k < OpponentGrid::kMaxCars; ++k) add(race_entry(grid_.car(k).car));
        for (const bool themes : {false, true}) {
            std::array<std::string, 4>& at = themes ? custom_.theme_slots : custom_.class_slots;
            for (std::string& g : at) {
                if (!game::is_dropped_group(g)) continue;
                g.clear();
                for (const std::string& m : mods)
                    if (const std::string key = (themes ? std::string(game::kThemeKey) : "") + m; std::find(at.begin(), at.end(), key) == at.end()) {
                        g = key;
                        break;
                    }
            }
        }
    }

    // Whether the race read last names a car or a course that is not there now (a GT4 disc or a mod taken away).
    bool origin_missing() const {
        auto text = [&](const std::string& key) { return origin_.get(origin_section_, key).value_or(""); };
        const std::string course = text("course"), car = text("car"), car2 = text("car2");
        if (!course.empty() && std::none_of(courses_.begin(), courses_.end(), [&](const PickerCourse& c) { return c.label == course; })) return true;
        if (!car.empty() && find_car(car) < 0) return true;
        if (!car2.empty() && find_car(car2) < 0) return true;
        for (const std::string& l : OpponentGrid::labels(origin_, origin_section_))
            if (!l.empty() && grid_car(l) < 0) return true;
        return false;
    }
    // The race with others in the place of what is missing (custom_defaults): as it stands then. Only what the player
    // changes from it is written over what was saved, so the race is whole again once the disc or the mod is back.
    void keep_missing() {
        stood_ = {};
        if (!origin_missing()) return;
        write_shown(stood_, origin_section_);
        LOG_INFO("Quick race: %s names cars or a course that are not there: others stand in, the saved race is kept", origin_section_.c_str());
    }
    bool stand_ins() const { return !stood_.sections().empty(); }

    void write_custom(IniDocument& cfg, const std::string& section) const {
        if (!stand_ins()) return write_shown(cfg, section);
        IniDocument now;
        write_shown(now, origin_section_);
        for (const IniDocument::Section& sec : now.sections())
            for (const auto& [key, value] : sec.entries) {
                const auto was = origin_.get(origin_section_, key);
                cfg.set(section, key, was && stood_.get(origin_section_, key) == value ? *was : value);
            }
    }
    // The race as the page shows it.
    void write_shown(IniDocument& cfg, const std::string& section) const {
        cfg.set(section, "course", custom_.course);
        cfg.set(section, "laps", std::to_string(custom_.laps));
        cfg.set(section, "car", car_key(cars_[size_t(custom_.car)]));
        cfg.set(section, "paint", std::to_string(custom_.paint));
        cfg.set(section, "gearbox", custom_.manual ? "mt" : "at");
        cfg.set(section, "catch_up", custom_.catch_up ? "on" : "off");
        cfg.set(section, "grid_order", custom_.fastest_first ? "fastest" : "listed");
        cfg.set(section, "time_of_day", race::TimeOfDay::time_key(custom_.tod));
        cfg.set(section, "time_speed", std::to_string(race::TimeOfDay::speed_value(custom_.tod_speed)));
        cfg.set(section, "tire_wear", custom_.tire_wear ? "on" : "off");
        cfg.set(section, "qualifying", custom_.qualifying ? "on" : "off");
        cfg.set(section, "controlled_tires", custom_.controlled_tires ? "on" : "off");
        cfg.set(section, "wear_rate", kWearModeKeys[custom_.wear_mode]);
        cfg.set(section, "opponent_cars", kOpponentCarKeys[std::clamp(custom_.opponent_cars, 0, kOcCount - 1)]);
        std::string groups;
        for (const std::string& g : custom_.mix.groups) groups += (groups.empty() ? "" : "|") + g;
        cfg.set(section, "opponent_groups", groups);
        cfg.set(section, "opponent_share", custom_.mix.even ? "even" : "cars");
        cfg.set(section, "opponent_mix", std::to_string(custom_.mix.seed));
        cfg.set(section, "bop", custom_.bop ? "on" : "off");
        cfg.set(section, "multiclass", custom_.multiclass ? "on" : "off");
        cfg.set(section, "practice_minutes", std::to_string(custom_.practice_minutes));
        cfg.set(section, "qualifying_minutes", std::to_string(custom_.qualifying_minutes));
        cfg.set(section, "multi_by", custom_.by_theme ? "theme" : "class");
        const std::array<std::string, 4> placed = slots();
        const int mine = my_slot_now();
        cfg.set(section, "my_slot", std::to_string(mine >= 0 ? mine : custom_.my_slot));
        for (int k = 0; k < 4; ++k) {
            cfg.set(section, "class" + std::to_string(k + 1), custom_.by_theme ? custom_.class_slots[size_t(k)] : placed[size_t(k)]);
            cfg.set(section, "theme" + std::to_string(k + 1), custom_.by_theme ? placed[size_t(k)] : custom_.theme_slots[size_t(k)]);
        }
        cfg.set(section, "players", section.rfind(kChampSection, 0) == 0 ? "1" : std::to_string(custom_.players));
        cfg.set(section, "split", custom_.split_top ? "top" : "side");
        if (custom_.car2 >= 0) cfg.set(section, "car2", car_key(cars_[size_t(custom_.car2)]));
        cfg.set(section, "paint2", std::to_string(custom_.paint2));
        cfg.set(section, "gearbox2", custom_.manual2 ? "mt" : "at");
        for (int p = 0; p < 2; ++p) cfg.set(section, "aids" + std::to_string(p + 1), std::to_string(custom_.aids[size_t(p)]));
        grid_.write(cfg, section);
    }

    // What the first custom race starts from, and what another disc or removed mods left out.
    void custom_defaults(App& app) {
        auto listed = [&](const std::string& label) {
            return std::any_of(courses_.begin(), courses_.end(), [&](const PickerCourse& c) { return c.label == label; });
        };
        if (!listed(custom_.course)) custom_.course = listed("trialmt") ? "trialmt" : courses_.front().label;
        // The first custom race of all (no car, no lineup saved): cars of the player's car's class, not the arcade event's
        // race cars, which a road car cannot race.
        const bool first = !concept_ && custom_.car < 0 && grid_.car(0).car < 0 && grid_.car(0).label.empty();
        if (custom_.car < 0) {
            custom_.car = std::max(find_car("r34_gtr_v_99"), 0);
            custom_.paint = 0;
        }
        const data::Event* ev = db_.event(custom_event());
        grid_.fill(app, ev ? ev->entries : std::vector<std::string>{}, custom_.car, OpponentGrid::kDefaultCount);
        grid_.set_limit(course_grid_limit(app, custom_.course));
        grid_.set_player(custom_.car, custom_.paint);
        if (first) custom_.opponent_cars = kOcClass, apply_opponent_cars(app);
        else if (custom_.opponent_cars != 0 && !custom_.multiclass && origin_missing()) apply_opponent_cars(app, custom_.opponent_cars == kOcCustom); // (those standing in keep to it)
        if (custom_.players == 2) second_defaults(app);
        keep_missing();
    }

    // Player 2's first car: another of the player's car's class (as an opponent of Same class), else the same in another colour.
    void second_defaults(App& app) {
        if (custom_.car2 >= 0) return;
        const int mine = custom_.car;
        custom_.car2 = mine, custom_.paint2 = grid_.paint_count(app, mine) > 1 ? (custom_.paint + 1) % grid_.paint_count(app, mine) : 0;
        const game::CarClassEntry* b = race_entry(mine);
        for (int k = 0; b && k < grid_.shown(); ++k) {
            const game::CarClassEntry* a = race_entry(grid_.car(k).car);
            if (!a || grid_.car(k).car == mine || a->class_id != b->class_id) continue;
            custom_.car2 = grid_.car(k).car, custom_.paint2 = 0;
            break;
        }
    }

    // The arcade race a custom race runs on; a Concept disc's: the player's car's own single race at Normal (another car's
    // when it has none).
    std::string custom_event() const {
        const bool dirt = dirt_course(custom_.course);
        if (!concept_) return arcade_code(dirt ? "D" : "S", 1);
        std::string code;
        if (custom_.car >= 0 && size_t(custom_.car) < cars_.size()) code = concept_race(cars_[size_t(custom_.car)].label, 0, dirt);
        return code.empty() ? game::concept_car_race(gt_->data(), "", "", 0, dirt) : code;
    }

    // A car's own single race at a Concept level: the car by its label (an arcade car, a database car or an event's entry).
    std::string concept_race(const std::string& label, int level, bool dirt) const {
        std::string car = db_.car(label) ? label : std::string();
        if (car.empty())
            if (const data::CarVariant* v = db_.variant(label)) car = v->car;
        if (car.empty())
            for (const data::CarVariant& v : db_.arcade_cars())
                if (v.label == label) car = v.car;
        return game::concept_car_race(gt_->data(), label, car, level, dirt);
    }

    // The event a skill takes its driver overrides from for a car (`label`, the opponent's); "" = none on this disc. GT3:
    // the arcade race of that difficulty; a Concept disc: the car's own single race at that level.
    std::string skill_event(int skill, const std::string& label) const {
        const bool dirt = dirt_course(custom_.course);
        if (concept_) return concept_race(label, skill, dirt);
        std::string code = OpponentGrid::skill_race(skill, dirt);
        return db_.event(code) ? code : std::string();
    }

    // What a skill sets in a car's driver, in the disc's numbers (the first driveline class's, ai §9.2).
    std::string skill_facts(int skill, const std::string& label) const {
        const data::Event* ev = db_.event(skill_event(skill, label));
        if (!ev || ev->bytes.size() < 0x1F4) return {};
        const sim::exact::DriverOverrides d = sim::exact::driver_overrides(sim::exact::race_config(ev->bytes));
        auto pct = [](u8 v) { return std::to_string(v == 0 || v > 100 ? 100 : int(v)) + "%"; };
        return "Throttle " + pct(d[0]) + ", brake " + pct(d[4]) + ", corner speed " + pct(d[8]);
    }

    // How many opponents a course's start grid holds (the player takes a place).
    int course_grid_limit(App& app, const std::string& course) {
        auto [it, fresh] = grid_limits_.try_emplace(course, OpponentGrid::kMaxCars);
        if (fresh)
            if (const int slots = course_field_size(*app.vfs(), course); slots > 0) it->second = std::clamp(slots - 1, 1, OpponentGrid::kMaxCars);
        return std::max(it->second - (custom_.players - 1), 1); // (player 2 takes one too)
    }

    // A course's own time of day, which the Time of day and Time speed rows cannot change (read once a course).
    bool own_time(const std::string& course) const {
        if (!app_ || !app_->vfs()) return false;
        auto [it, fresh] = own_times_.try_emplace(course, false);
        if (fresh) it->second = course_own_time(*app_->vfs(), course);
        return it->second;
    }
    static constexpr const char* kFixedTime = "Fixed";
    static constexpr Color kFixedOn{255, 196, 180}; // (a greyed row's words on the cursor's red)
    static constexpr const char* kFixedTimeHint = "This course's lighting is fixed: its time of day can't be changed";
    // The custom race's course has its own (a championship's settings are for every round: never fixed there).
    bool custom_own_time() const { return !champ_edit_ && own_time(custom_.course); }
    App* app_ = nullptr; // (the app the page runs in, from its first frame)
    mutable std::map<std::string, bool> own_times_;

    // A course's length in metres from the arcade course lists, or a mod's (GT4's) from its road (0 = unknown).
    u32 course_length(const std::string& label) const {
        if (gt_)
            for (const auto& [game_name, list] : gt_->data().arcade_courses)
                for (const game::GtData::ArcadeCourse& c : list)
                    if (c.course == label && c.length_m) return c.length_m;
        for (const data::ModCourse& c : db_.mod_courses())
            if (c.label == label) return c.length_m;
        return 0;
    }

    void open_custom(App& app) {
        picker_sound(app, "ok");
        const int c = rows_[size_t(row_)].custom;
        saved_section_ = c > 0 ? saved_[size_t(c - 1)].section : std::string();
        saved_name_ = c > 0 ? saved_[size_t(c - 1)].name : std::string();
        read_custom(app.config(), c > 0 ? saved_section_ : kCustomSection);
        custom_defaults(app);
        page_ = Page::Custom;
        custom_sel_ = int(custom_rows().size()) - 1; // on Start
        remember(app);
    }

    void leave_custom(App& app) {
        page_ = Page::Events;
        delete_armed_ = false;
        remember(app);
        const std::string section = std::exchange(saved_section_, std::string());
        saved_name_.clear();
        refresh_list(app, section);
    }

    // The custom races changed: the list again, the cursor on that saved race ("" = on the custom race).
    void refresh_list(App& app, const std::string& section) {
        read_saved(app);
        read_champs(app);
        build_rows();
        select_custom(section);
        center_row();
    }

    void select_custom(const std::string& section) {
        for (size_t r = 0; r < rows_.size(); ++r)
            if (rows_[r].custom == 0 || (rows_[r].custom > 0 && saved_[size_t(rows_[r].custom - 1)].section == section)) row_ = int(r);
    }

    CustomSummary summary(App& app, const std::string& section) const {
        const IniDocument& cfg = app.config();
        CustomSummary r;
        r.section = section;
        r.name = ascii(cfg.get(section, "name").value_or(""));
        r.course = cfg.get(section, "course").value_or("");
        r.car = cfg.get(section, "car").value_or("");
        r.laps = std::clamp(std::atoi(cfg.get(section, "laps").value_or("3").c_str()), 1, kMaxLaps);
        r.opponents = OpponentGrid::labels(cfg, section);
        r.place = std::min(OpponentGrid::place_in(cfg, section), int(r.opponents.size()));
        return r;
    }

    // The last custom race, and the saved races.
    void read_saved(App& app) {
        last_custom_ = summary(app, kCustomSection);
        saved_.clear();
        for (const IniDocument::Section& sec : app.config().sections())
            if (sec.name.rfind(kSavedSection, 0) == 0) {
                CustomSummary r = summary(app, sec.name);
                if (!r.name.empty()) saved_.push_back(std::move(r)); // (its course missing: another stands in, keep_missing)
            }
    }

    // The race as it is now, under this name (a race of that name is replaced).
    void save_race(App& app, const std::string& name) {
        IniDocument& cfg = app.config();
        std::string section;
        int last = 0;
        for (const IniDocument::Section& sec : cfg.sections())
            if (sec.name.rfind(kSavedSection, 0) == 0) {
                last = std::max(last, std::atoi(sec.name.c_str() + std::string(kSavedSection).size()));
                if (cfg.get(sec.name, "name").value_or("") == name) section = sec.name;
            }
        if (section.empty()) section = kSavedSection + std::to_string(last + 1);
        if (section == origin_section_ || section == saved_section_) write_custom(cfg, section);
        else write_shown(cfg, section); // (a new race: the cars it shows, not the missing ones they stand in for)
        cfg.set(section, "name", name);
        app.save_config();
        saved_section_ = section, saved_name_ = name;
        refresh_list(app, section);
        LOG_INFO("Quick race: saved \"%s\" (%s)", name.c_str(), section.c_str());
    }

    void delete_race(App& app) {
        std::erase_if(app.config().sections(), [&](const IniDocument::Section& sec) { return sec.name == saved_section_; });
        app.save_config();
        LOG_INFO("Quick race: deleted \"%s\" (%s)", saved_name_.c_str(), saved_section_.c_str());
        saved_section_.clear(), saved_name_.clear();
        refresh_list(app, "");
    }

    // The saved race on the page under another name (one already used gets a number); the race itself as it was saved.
    void rename_race(App& app, std::string name) {
        IniDocument& cfg = app.config();
        auto used = [&](const std::string& n) {
            return std::any_of(cfg.sections().begin(), cfg.sections().end(), [&](const IniDocument::Section& sec) {
                return sec.name.rfind(kSavedSection, 0) == 0 && sec.name != saved_section_ && cfg.get(sec.name, "name").value_or("") == n;
            });
        };
        const std::string base = name.substr(0, TextKeyboard::kMaxLength - 5);
        for (int k = 2; used(name); ++k) name = base + " (" + std::to_string(k) + ")";
        cfg.set(saved_section_, "name", name);
        app.save_config();
        LOG_INFO("Quick race: \"%s\" is now \"%s\" (%s)", saved_name_.c_str(), name.c_str(), saved_section_.c_str());
        saved_name_ = name;
        const std::string section = saved_section_;
        refresh_list(app, section);
    }

    // What a new saved race is called until the player types a name.
    std::string race_name() const {
        if (!saved_name_.empty()) return saved_name_;
        std::string name = cars_[size_t(custom_.car)].name; // (the player's, not the pole's)
        if (grid_.shown() > 0) name += " +" + std::to_string(grid_.shown());
        return (name + " at " + course_name(custom_.course)).substr(0, TextKeyboard::kMaxLength);
    }

    void begin_naming(App& app, bool rename = false) {
        picker_sound(app, "ok");
        naming_ = true, renaming_ = rename;
        name_text_ = race_name();
        const bool ours = use_game_keyboard(app, via_pad_);
        start_text_input(app.window(), ours);
        if (ours) name_keyboard_.open(rename ? "Rename race" : "Save race as", "Save", false);
    }

    void end_naming(App& app, bool keep) {
        naming_ = false;
        name_keyboard_.close();
        stop_text_input(app.window());
        app.menu().suppress(); // the keys typed are no menu input
        const std::string name(trim(name_text_));
        if (!keep || name.empty()) return;
        if (renaming_) rename_race(app, name);
        else save_race(app, name);
    }

    void name_event(App& app, const SDL_Event& e) {
        const bool keyboard = name_keyboard_.is_open();
        float x = 0, y = 0;
        if (keyboard) {
            name_pointer_.event(e);
            // A real keyboard's letters only type (W is also Cross, Space Circle, ...); the arrows move between the keys.
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key != SDLK_UP && e.key.key != SDLK_DOWN && e.key.key != SDLK_LEFT &&
                e.key.key != SDLK_RIGHT)
                app.menu().suppress();
        } else if (pointer_down(e, x, y)) { // (the box's buttons; a click elsewhere finishes it)
            const TextKeyboard::Result b = name_keyboard_.button_at(x, y);
            end_naming(app, b != TextKeyboard::Result::Cancel);
            return;
        }
        if (const TextKeyboard::Result r = text_field_event(e, name_text_, !keyboard); r != TextKeyboard::Result::None)
            end_naming(app, r == TextKeyboard::Result::Done);
    }

    void render_naming(Ui& ui) {
        // (Gran Turismo 3: Sport's name box)
        name_keyboard_.draw_sport(ui, renaming_ ? "RENAME RACE" : "SAVE RACE",
                                  "Its name in the Custom Race list", name_text_, "Save");
    }

    // A custom race on the list's panel: the course's still, then the facts.
    void render_custom_info(App& app, Ui& ui, const CustomSummary& s) {
        const float x = 330, w = 302;
        course_art(app, ui, s.course, SDL_FRect{x, 28, w, 128});
        float y = 162;
        ui.text(x, y, Ui::clip(s.name.empty() ? "New custom race" : s.name, w), colors::kAccent);
        y += 14;
        auto line = [&](std::string label, const std::string& value) {
            for (const std::string& l : Ui::wrap(value, w - 70)) {
                ui.text(x, y, label, colors::kDim);
                ui.text(x + 70, y, l, colors::kText);
                y += 11;
                label.clear(); // on the first line only
            }
        };
        line("Course", course_name(s.course));
        line("Race", std::to_string(s.laps) + (s.laps == 1 ? " lap" : " laps"));
        line("Car", car_name(s.car));
        line("Field", std::to_string(s.opponents.size() + 1) + " cars");
        line("You start", OpponentGrid::ordinal(s.place + 1));
        std::string all;
        for (const std::string& o : s.opponents) all += (all.empty() ? "" : ", ") + car_name(o);
        line("Opponents", all);
    }

    // The page's rows (Gran Turismo 3: Sport's look, the mockup approved 2026-12-10): the course and your car at the
    // left, the race's settings in the middle (Race, Field, Driving), the lineup at the right (it scrolls), Start under it.
    // Laid out in the home menu's 1920x1080 design space (sport_look.h); `r` is the row in UI units (hits), `d` in design
    // units (drawing). Up/Down walk them in this order, L1/R1 jump between the columns.
    enum class CRow { Course, MyCar, Car2, Players, Screen, Laps, Gearbox, CatchUp, Order, Opponents, Classes, Balance, TimeOfDay, TimeSpeed, Qualifying, Tires,
                      Grid, Save, Delete, Start, Head };
    struct CustomRow {
        CRow kind;
        int grid; // Grid: the grid's row
        UiRect r;
        UiRect d = {};
        int col = 0;          // 0 the course and car, 1 the settings, 2 the lineup, 3 Start
        const char* head = ""; // Head: a section's name (drawn, not a row to stop on; left out of custom_rows())
    };
    static constexpr float kColTop = 226, kSecH = 34, kSetH = 44, kCarRowH = 72, kGridHead = 34, kStartH = 64;
    // A wide window's extra width goes to the columns: a quarter to the left, a third to the lineup, the rest the middle.
    float col_bottom() const { return 984 + sy_; }
    float col_a_w() const { return 520 + sx_ * 0.25f; }
    float col_c_w() const { return 656 + sx_ * 0.35f; }
    float col_b_x() const { return 44 + col_a_w() + 28; }
    float col_c_x() const { return 1876 + sx_ - col_c_w(); }
    float lineup_top() const { return kColTop + kGridHead; }
    float lineup_bottom() const { return col_bottom() - 82; }
    UiRect to_ui(const UiRect& d) const { return {sv_.x(d.x), sv_.y(d.y), sv_.s(d.w), sv_.s(d.h)}; }
    // Every row and section head, in order (heads included: the settings column's layout).
    std::vector<CustomRow> custom_layout() const {
        std::vector<CustomRow> rows;
        auto add = [&](CRow k, int grid, UiRect d, int col, const char* head = "") { rows.push_back({k, grid, to_ui(d), d, col, head}); };
        add(CRow::Course, -1, {44, kColTop, col_a_w(), 300}, 0);
        add(CRow::MyCar, -1, {44, kColTop + 316, col_a_w(), 150}, 0);
        const bool two = custom_.players == 2;
        if (two) add(CRow::Car2, -1, {44, kColTop + 316 + 166, col_a_w(), 150}, 0);
        const float bx = col_b_x(), bw = col_c_x() - 28 - bx;
        float y = kColTop;
        const float sec = champ_edit_ ? kSecH : 28, set = champ_edit_ ? kSetH : 40; // (a section more than a championship's: closer)
        auto head = [&](const char* name) { add(CRow::Head, -1, {bx, y, bw, sec}, 1, name), y += sec; };
        auto row = [&](CRow k, int grid = -1) { add(k, grid, {bx, y, bw, set}, 1), y += set; };
        head("RACE");
        for (CRow k : {CRow::Laps, CRow::Qualifying, CRow::TimeOfDay, CRow::TimeSpeed, CRow::Tires}) row(k);
        if (!champ_edit_) { // (a championship is one player's)
            head("PLAYERS");
            row(CRow::Players);
            if (two) row(CRow::Screen);
        }
        head("FIELD");
        if (grid_.rows() > OpponentGrid::kCountRow) row(CRow::Grid, OpponentGrid::kCountRow);
        if (grid_.rows() > OpponentGrid::kPlaceRow) row(CRow::Grid, OpponentGrid::kPlaceRow);
        for (CRow k : {CRow::Order, CRow::Opponents, CRow::Classes, CRow::Balance}) row(k);
        if (grid_.rows() > OpponentGrid::kSkillRow) row(CRow::Grid, OpponentGrid::kSkillRow);
        head("DRIVING");
        if (!two) row(CRow::Gearbox); // (two players: each on the Who's driving page)
        row(CRow::CatchUp);
        y = lineup_top() - grid_scroll_;
        for (int r = OpponentGrid::kLineup; r < grid_.rows(); ++r, y += kCarRowH) add(CRow::Grid, r, {col_c_x(), y, col_c_w(), kCarRowH}, 2);
        add(CRow::Start, -1, {col_c_x(), col_bottom() - kStartH, col_c_w(), kStartH}, 3);
        return rows;
    }
    std::vector<CustomRow> custom_rows() const {
        std::vector<CustomRow> rows = custom_layout();
        std::erase_if(rows, [](const CustomRow& r) { return r.kind == CRow::Head; });
        return rows;
    }

    // The lineup in the race's grid order: with Fastest first, the race's own figures and ranking (race::exact_grid_figure,
    // race::gt_grid_places), so the page shows the grid the race will have; else as chosen. Worked out again only when a car
    // or the order changes.
    void refresh_grid_order(App& app) {
        const int n = grid_.shown();
        const bool mc = multiclass_on();
        std::string key = std::string(custom_.fastest_first ? "1" : "0") + (mc ? "m" : "");
        for (int k = 0; (custom_.fastest_first || mc) && k < n; ++k) key += "/" + grid_.car(k).label;
        if (key == order_key_) return;
        order_key_ = key;
        grid_.set_order({});
        if (mc) { // (Race Edition: the classes in blocks, the fastest class first; in each the lineup's order or by figure)
            grid_.set_order(multiclass_grid_order(app, n));
            return;
        }
        if (!custom_.fastest_first || !app.vfs()) return;
        const auto data = race::exact_program_data(*app.vfs());
        if (!data) return;
        std::vector<int> figure;
        for (int k = 0; k < n; ++k) {
            const std::optional<sim::exact::Equipment> eq = race::exact_equipment(db_, race::ExactCarSource{grid_.car(k).label});
            if (!eq) return; // (a car the race would leave out: the page keeps the chosen order)
            figure.push_back(race::exact_grid_figure(db_, *data, *eq, power_hp_));
        }
        const std::vector<int> place = race::gt_grid_places(figure);
        std::vector<int> order(static_cast<size_t>(n));
        for (int k = 0; k < n; ++k) order[size_t(place[size_t(k)])] = k;
        grid_.set_order(std::move(order));
    }

    void update_custom(App& app) {
        refresh_grid_order(app);
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle)) {
            go_back(app);
            return;
        }
        const std::vector<CustomRow> rows = custom_rows();
        const int n = int(rows.size());
        custom_sel_ = std::clamp(custom_sel_, 0, n - 1);
        if (m.pressed(PadButton::Start)) { // (from anywhere on the page)
            if (champ_edit_) end_series_edit(app);
            else begin_custom(app);
            return;
        }
        if (m.pressed(PadButton::Circle) && !champ_edit_) { // Save race
            begin_naming(app);
            return;
        }
        if (m.pressed(PadButton::Select) && !saved_section_.empty() && !champ_edit_) { // Rename
            delete_armed_ = false;
            begin_naming(app, true);
            return;
        }
        if (m.pressed(PadButton::Square) && !saved_section_.empty() && !champ_edit_) { // Delete race (twice: it cannot be undone)
            if (delete_armed_) delete_armed_ = false, delete_race(app), picker_sound(app, "ok");
            else delete_armed_ = true, picker_sound(app, "cursor");
            return;
        }
        auto move_to = [&](int to) {
            if (to == custom_sel_) return;
            custom_sel_ = to;
            delete_armed_ = false;
            picker_sound(app, "cursor");
            follow_grid();
        };
        if (int v = m.vertical()) move_to((custom_sel_ + v + n) % n);
        if (int c = m.pressed(PadButton::R1) ? 1 : m.pressed(PadButton::L1) ? -1 : 0) { // the next column's first row
            const int col = rows[size_t(custom_sel_)].col;
            for (int to = col + c; to >= 0 && to <= 3; to += c) {
                auto it = std::find_if(rows.begin(), rows.end(), [&](const CustomRow& r) { return r.col == to; });
                if (it != rows.end()) {
                    if (to == 2) grid_scroll_ = 0; // (the lineup from the top)
                    move_to(int(it - rows.begin()));
                    break;
                }
            }
        }
        const int h = m.horizontal();
        if (h || m.pressed(PadButton::Cross)) custom_action(app, custom_rows()[size_t(custom_sel_)], h, m.pressed(PadButton::Cross));
    }

    void open_car_page(App& app, int who, int car, int paint) {
        picking_ = who;
        assign_classes(dirt_course(custom_.course));
        const std::string race = champ_edit_ && champ_at_ >= 0 ? champ().name : saved_name_.empty() ? "Custom race" : saved_name_;
        car_picker_.set_sport(true, race + " \xe2\x80\xba " + (who >= 0 ? "Opponent " + std::to_string(who + 1) : std::string(who == kCustomCar2 ? "Player 2's car" : custom_.players == 2 ? "Player 1's car" : "Your car")));
        car_picker_.open(app, art_, db_, cars_, car, paint, [](int, int) { return std::string(); });
        page_ = Page::Cars;
        picker_sound(app, "ok");
    }

    // Race Edition's flags of a car on the list (game/race_classes.h; null: none).
    const game::CarClassEntry* race_entry(int i) const {
        return i >= 0 && size_t(i) < cars_.size() ? game::race_classes().car(cars_[size_t(i)].label) : nullptr;
    }
    // Whether Any's mix takes car `i`: every classed car, on dirt the road and rally ones.
    bool any_races(int i) const {
        const game::CarClassEntry* e = race_entry(i);
        if (!e) return concept_;
        const game::RaceClass* c = game::race_classes().find_class(e->class_id);
        return !dirt_course(custom_.course) || (c && (c->group == "road" || c->group == "rally"));
    }
    // Opponents vehicle's rule (class, theme or both) for car `c` against the player's car `mine`.
    bool opponent_fits(int c, int mine) {
        const int oc = custom_.opponent_cars;
        if (oc == kOcAny || oc == kOcCustom) return true; // (Custom: the lineup is its mix, and what the player swaps in it)
        if (oc == kOcModel) return c == mine;
        const game::CarClassEntry* a = race_entry(c);
        const game::CarClassEntry* b = race_entry(mine);
        if (!b) { // the player's car has no Race Edition class: GT3's class letter, or any car for a theme
            if (oc == kOcTheme) return true;
            const bool dirt = dirt_course(custom_.course);
            return car_class_of(c, dirt) == car_class_of(mine, dirt);
        }
        if (!a) return false;
        const bool cls = a->class_id == b->class_id, theme = a->theme_id == b->theme_id;
        return oc == kOcClass ? cls : oc == kOcTheme ? theme : cls && theme;
    }
    // ": Road A" / ": JDM Sports" ... for the hint: what the rule picks for the player's car.
    std::string class_note() const {
        const game::CarClassEntry* e = race_entry(custom_.car);
        if (!e) return "";
        const game::RaceClasses& rc = game::race_classes();
        const game::RaceClass* c = rc.find_class(e->class_id);
        const game::RaceTheme* t = rc.find_theme(e->theme_id);
        const std::string cn = c ? c->name : e->class_id, tn = t ? t->name : c ? c->name : e->theme_id;
        const int oc = custom_.opponent_cars;
        return ": " + (oc == kOcClass ? cn : oc == kOcTheme ? tn : cn + ", " + tn);
    }

    // Opponents vehicle: Any, the lineup as chosen (as it was before another choice); Same class, every opponent on a car of
    // the player's car's class (one already of it kept, the others on the class's other cars in turn, in an order of the
    // player's car); Same model, every opponent on the player's car, each in another colour where it has them.
    // `refill`: a lineup of other cars, a new mix each time (an option chosen, on the race's page or the Classes page).
    // Else the cars that fit the option stay, with those the player put there, but no more often than its cars must repeat.
    void apply_opponent_cars(App& app, bool refill = false) {
        if (refill) mix_seed_ = new_seed();
        if (multiclass_on()) {
            apply_multiclass(app);
            return;
        }
        if (custom_.opponent_cars == kOcCustom) {
            if (refill) apply_mix(app);
            return;
        }
        if (custom_.opponent_cars == kOcAny && !refill) return; // (the lineup as it is)
        const int mine = custom_.car;
        if (mine < 0 || size_t(mine) >= cars_.size()) return;
        if (custom_.opponent_cars == kOcModel) {
            const int paints = grid_.paint_count(app, mine);
            for (int k = 0; k < OpponentGrid::kMaxCars; ++k) grid_.set_car(k, mine, paints > 1 ? (custom_.paint + 1 + int((u32(k) + mix_seed_) % u32(paints - 1))) % paints : 0);
            return;
        }
        // (a list's own cars: the garage's are the player's; an arcade class car is its base car's alike)
        auto in_class = [&](int car) {
            return car >= 0 && size_t(car) < cars_.size() && cars_[size_t(car)].garage < 0 && cars_[size_t(car)].arcade.empty() &&
                   (custom_.opponent_cars == kOcAny ? any_races(car) : opponent_fits(car, mine));
        };
        std::vector<int> pool;
        for (int i = 0; i < int(cars_.size()); ++i)
            if (i != mine && in_class(i)) pool.push_back(i);
        if (pool.empty()) pool.push_back(mine);
        std::mt19937 rng(u32(std::hash<std::string>{}(car_key(cars_[size_t(mine)]))) ^ mix_seed_);
        std::shuffle(pool.begin(), pool.end(), rng);
        const int repeats = (OpponentGrid::kMaxCars + int(pool.size()) - 1) / int(pool.size()); // (how often a car is there at most)
        std::map<int, int> used;
        std::array<bool, OpponentGrid::kMaxCars> stays{};
        for (int k = 0; k < OpponentGrid::kMaxCars && !refill; ++k)
            if (const int car = grid_.car(k).car; in_class(car) && used[car] < repeats) ++used[car], stays[size_t(k)] = true;
        for (int k = 0; k < OpponentGrid::kMaxCars; ++k) {
            if (stays[size_t(k)]) continue;
            const int car = *std::min_element(pool.begin(), pool.end(), [&](int a, int b) { return used[a] < used[b]; }); // (the first of the least used)
            ++used[car];
            grid_.set_car(k, car, k % grid_.paint_count(app, car));
        }
    }

    // --- the Choose opponents page (Race Edition, Opponents' cars: Custom) ------------------------------------------------
    // The race classes and the mods as tick boxes: the lineup is filled from those ticked (game/opponent_mix.h). What is
    // ticked is the race's with Use these; Back leaves the race as it was. A multiclass race's classes have the same page
    // (mix_slot_): what is ticked is one class of the race together (game::mix_key).

    using Mix = game::OpponentMix;
    Mix mix_;                                 // the page's
    std::vector<std::pair<std::string, int>> mix_shares_; // its groups' names and places
    std::string mix_first_;                   // its first cars' names
    static constexpr int kMixShare = 0, kMixShuffle = 1, kMixUse = 2, kMixPanel = 3; // after the tiles

    // A group's cars on the list (no garage or arcade cars), the player's car among them.
    std::vector<int> mix_cars(const std::string& key) const {
        std::vector<int> out;
        for (int i = 0; i < int(cars_.size()); ++i) {
            const PickerCar& c = cars_[size_t(i)];
            if (c.garage >= 0 || !c.arcade.empty()) continue;
            if (const game::CarClassEntry* e = race_entry(i); e && game::in_group(*e, key)) out.push_back(i);
        }
        return out;
    }
    // Its groups with cars now.
    std::vector<std::string> mix_groups(const Mix& m) const {
        std::vector<std::string> out;
        for (const std::string& g : m.groups)
            if (!mix_cars(g).empty() && std::find(out.begin(), out.end(), g) == out.end()) out.push_back(g);
        return out;
    }
    std::string mix_names(const Mix& m) const {
        std::string s;
        const std::vector<std::string> groups = mix_groups(m);
        for (size_t k = 0; k < groups.size() && k < 3; ++k) s += (k ? ", " : "") + short_class_name(groups[k]);
        if (groups.size() > 3) s += " and " + std::to_string(groups.size() - 3) + " more";
        return s.empty() ? "none" : s;
    }
    // The ticks to start with: the race's, else the player's car's class.
    Mix mix_start() const {
        Mix m = custom_.mix;
        if (mix_groups(m).empty())
            if (const game::CarClassEntry* e = race_entry(custom_.car)) m.groups.push_back(e->class_id);
        return m;
    }
    std::vector<game::MixedCar> mix_lineup(const Mix& m) const {
        std::vector<std::vector<int>> pools;
        if (mix_slot_ >= 0 && page_ == Page::Mix) return class_lineup(m, mix_places());
        for (const std::string& g : mix_groups(m)) {
            pools.push_back(mix_cars(g));
            if (pools.back().size() > 1) std::erase(pools.back(), custom_.car); // (the player's own only when there is no other)
        }
        return game::mix_opponents(pools, grid_.shown(), OpponentGrid::kMaxCars, m.even, m.seed);
    }
    // The race's lineup from its groups (none of them there: the lineup as it is).
    void apply_mix(App& app) {
        const std::vector<game::MixedCar> cars = mix_lineup(custom_.mix);
        std::map<int, int> used;
        for (size_t k = 0; k < cars.size(); ++k) {
            const int car = cars[k].car, n = std::max(1, grid_.paint_count(app, car));
            grid_.set_car(int(k), car, int((k + size_t(used[car]++)) % size_t(n)));
        }
        order_key_.clear();
    }
    static u32 new_seed() { return u32(std::random_device{}()) % 1000000; }

    // A mixed class's cars in the order they join the race, its first `racing` in a random order of their own.
    std::vector<game::MixedCar> class_lineup(const Mix& m, int racing) const {
        std::vector<std::vector<int>> pools;
        for (const std::string& g : mix_groups(m)) pools.push_back(mix_cars(g)), std::erase(pools.back(), custom_.car);
        return game::mix_opponents(pools, racing, OpponentGrid::kMaxCars, m.even, m.seed);
    }
    // The opponents the page's class gets (apply_multiclass shares them out in turn, the player's class first).
    int mix_places() const {
        const std::array<std::string, 4> placed = slots();
        const int mine = my_slot_now();
        int classes = 1, at = 0;
        for (int k = 0; k < 4; ++k)
            if (k != mix_slot_ && !placed[size_t(k)].empty()) ++classes, at += mix_slot_ != mine && (k == mine || k < mix_slot_);
        return grid_.shown() / classes + (at < grid_.shown() % classes);
    }
    // The other slot of the race with `key` in it (1 ..), 0 none.
    int taken_by(const std::string& key, int slot, const std::array<std::string, 4>& placed) const {
        const std::vector<std::string> want = game::mix_of(key).groups;
        for (int k = 0; k < 4; ++k)
            if (k != slot)
                for (const std::string& g : game::mix_of(placed[size_t(k)]).groups)
                    if (std::find(want.begin(), want.end(), g) != want.end()) return k + 1;
        return 0;
    }

    void open_mix(App& app, int slot = -1) {
        mix_slot_ = slot;
        const std::array<std::string, 4> placed = slot >= 0 ? slots() : std::array<std::string, 4>{};
        const bool themes = slot >= 0 && custom_.by_theme;
        if (slot >= 0) {
            const game::GroupMix now = game::mix_of(placed[size_t(slot)]);
            mix_ = {};
            mix_.groups = now.groups, mix_.even = now.even;
        } else {
            mix_ = mix_start();
        }
        mix_.seed = new_seed(); // (another mix every time; the race's own stays unless Use these takes it)
        mix_tiles_.clear();
        // The mods, then the race, rally and road classes and the rest.
        // (a race by themes: the themes for the road classes)
        static const char* const kGroups[][2] = {{"mod", "YOUR MODS"}, {"theme", "THEMES"}, {"race", "RACE"}, {"rally", "RALLY"}, {"road", "ROAD"}, {"one-make", "ONE-MAKE"}, {"open", "OPEN"}};
        static const int kTone[] = {5, 0, 1, 2, 0, 3, 4};
        const auto add = [&](const std::string& key, size_t s) {
            if (const int n = int(mix_cars(key).size()))
                mix_tiles_.push_back({key, short_class_name(key), kGroups[s][1], kTone[s], n, slot >= 0 ? taken_by(key, slot, placed) : 0});
        };
        for (size_t s = 0; s < std::size(kGroups); ++s) {
            const size_t first = mix_tiles_.size();
            if (themes && std::string_view(kGroups[s][0]) == "theme")
                for (const game::RaceTheme& t : game::race_classes().themes()) add(std::string(game::kThemeKey) + t.id, s);
            for (const game::RaceClass& c : game::race_classes().classes())
                if (c.group == kGroups[s][0] && !(themes && c.group == "road")) add((themes ? std::string(game::kThemeKey) : "") + c.id, s);
            if (s == 0)
                std::stable_sort(mix_tiles_.begin() + ptrdiff_t(first), mix_tiles_.end(), [](const MixTile& a, const MixTile& b) {
                    return a.cars != b.cars ? a.cars > b.cars : a.title < b.title; // (as the car page lists them)
                });
        }
        int row = 0, col = 0;
        float y = 0;
        for (size_t i = 0; i < mix_tiles_.size(); ++i) {
            MixTile& t = mix_tiles_[i];
            if (i == 0 || t.section != mix_tiles_[i - 1].section) {
                if (col) ++row, col = 0, y += kMixH + kMixGap;
                y += (i ? 10.0f : 0.0f) + kMixHead;
            }
            t.row = row, t.col = col, t.y = y;
            if (++col == kMixCols) ++row, col = 0, y += kMixH + kMixGap;
        }
        mix_sel_ = 0, mix_scroll_ = 0;
        for (size_t i = mix_tiles_.size(); i-- > 0;)
            if (mix_ticked(mix_tiles_[i].key)) mix_sel_ = int(i);
        page_ = Page::Mix;
        settle_mix();
        picker_sound(app, "ok");
    }
    bool mix_ticked(const std::string& key) const { return std::find(mix_.groups.begin(), mix_.groups.end(), key) != mix_.groups.end(); }
    // The panel's figures after a change.
    void settle_mix() {
        const std::vector<std::string> groups = mix_groups(mix_);
        mix_shares_.clear();
        for (const std::string& g : groups) mix_shares_.emplace_back(short_class_name(g), 0);
        const std::vector<game::MixedCar> cars = mix_lineup(mix_);
        mix_first_.clear();
        for (int k = 0, n = mix_slot_ >= 0 ? mix_places() : grid_.shown(); k < n && size_t(k) < cars.size(); ++k) {
            ++mix_shares_[size_t(cars[size_t(k)].group)].second;
            std::string name = cars_[size_t(cars[size_t(k)].car)].name;
            if (name.ends_with(" (mod)")) name.resize(name.size() - 6);
            if (k < 4) mix_first_ += (k ? ", " : "") + name;
        }
    }
    void use_mix(App& app) {
        if (mix_shares_.empty()) {
            picker_sound(app, "cancel");
            return;
        }
        if (mix_slot_ >= 0) return use_class_mix(app);
        custom_.mix = mix_;
        custom_.opponent_cars = kOcCustom;
        apply_opponent_cars(app, true);
        page_ = Page::Custom;
        cur_sel_ = -1;
        picker_sound(app, "ok");
        remember(app);
    }
    // What is ticked is the slot's class. The player's own class without its car: a car of the new one (cancelled: as it was).
    void use_class_mix(App& app) {
        const size_t slot = size_t(mix_slot_);
        const int mine = my_slot_now();
        std::array<std::string, 4> placed = slots();
        const std::string old = placed[slot], key = game::mix_key({mix_.groups, mix_.even});
        placed[slot] = key;
        slot_keys() = placed;
        if (game::is_mix_key(key)) slot_mix_[slot] = key;
        LOG_INFO("Quick race: class %d: %s (%s)", mix_slot_ + 1, class_name(key).c_str(), key.c_str());
        page_ = Page::Classes;
        if (int(slot) == mine && my_class() != key) {
            group_pick_undo_ = old;
            return open_group_pick(app, int(slot));
        }
        mix_seed_ = mix_.seed; // (the cars the page showed)
        apply_opponent_cars(app);
        picker_sound(app, "ok");
        remember(app);
    }
    void mix_action(App& app, int i, int h, bool cross) {
        const int n = int(mix_tiles_.size());
        if (i < n) {
            if (!cross) return;
            const std::string& key = mix_tiles_[size_t(i)].key;
            if (mix_tiles_[size_t(i)].taken) return picker_sound(app, "cancel"); // (in another class of the race)
            if (mix_ticked(key)) std::erase(mix_.groups, key);
            else mix_.groups.push_back(key);
        } else if (i == n + kMixShare) {
            mix_.even = h ? h > 0 : !mix_.even;
        } else if (i == n + kMixShuffle) {
            mix_.seed = (mix_.seed + 1) % 1000000;
        } else {
            return use_mix(app);
        }
        settle_mix();
        picker_sound(app, "cursor");
    }
    // The tile `v` rows below (above) `from`, the nearest in its column.
    int mix_vertical(int from, int v) const {
        const int row = mix_tiles_[size_t(from)].row + v, col = mix_tiles_[size_t(from)].col;
        int best = from, off = 99;
        for (int i = 0; i < int(mix_tiles_.size()); ++i)
            if (const MixTile& t = mix_tiles_[size_t(i)]; t.row == row && std::abs(t.col - col) < off) best = i, off = std::abs(t.col - col);
        return best;
    }
    void scroll_mix(App& app, const PointerInput::Action& a) {
        if (a.kind != PointerInput::Action::Kind::Wheel || mix_tiles_.empty()) return;
        mix_wheel_ += a.wheel;
        const int steps = int(mix_wheel_);
        mix_wheel_ -= float(steps);
        int to = std::min(mix_sel_, int(mix_tiles_.size()) - 1);
        for (int k = 0; k < std::abs(steps); ++k) to = mix_vertical(to, steps > 0 ? -1 : 1);
        if (steps && to != mix_sel_) mix_sel_ = to, picker_sound(app, "cursor");
    }
    void update_mix(App& app) {
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle)) return go_back(app);
        if (m.pressed(PadButton::Start)) return use_mix(app);
        const int n = int(mix_tiles_.size());
        if (m.pressed(PadButton::Circle)) return mix_action(app, n + kMixShuffle, 0, true);
        const int h = m.horizontal(), v = m.vertical();
        int to = mix_sel_;
        if (mix_sel_ < n) {
            const MixTile& t = mix_tiles_[size_t(mix_sel_)];
            if (v) to = mix_vertical(mix_sel_, v);
            else if (h > 0) to = mix_sel_ + 1 < n && mix_tiles_[size_t(mix_sel_ + 1)].row == t.row ? mix_sel_ + 1 : n + kMixShare;
            else if (h < 0 && t.col > 0) to = mix_sel_ - 1;
        } else if (v) {
            to = std::clamp(mix_sel_ + v, n, n + kMixPanel - 1);
        } else if (h && mix_sel_ == n + kMixShare && (h > 0) != mix_.even) {
            return mix_action(app, mix_sel_, h, false);
        } else if (h < 0 && n) { // (back to the tiles: the last one on screen's row, at the right)
            to = 0;
            for (int i = 0; i < n; ++i)
                if (mix_tiles_[size_t(i)].y + kMixH - mix_scroll_ <= kMixBottom + sy_ - kMixTop && mix_tiles_[size_t(i)].y >= mix_scroll_) {
                    to = i;
                    if (i + 1 == n || mix_tiles_[size_t(i + 1)].row != mix_tiles_[size_t(i)].row) break;
                }
        }
        if (h || v) picker_sound(app, to != mix_sel_ ? "cursor" : "disable"), mix_sel_ = to;
        if (m.pressed(PadButton::Cross)) mix_action(app, mix_sel_, 0, true);
    }

    bool themes_page() const { return mix_slot_ >= 0 && custom_.by_theme; }
    static constexpr int kMixCols = 4;
    static constexpr float kMixH = 88, kMixGap = 10, kMixHead = 32, kMixTop = 226, kMixBottom = 996;
    // The torn red bar under what the cursor is on.
    static void mix_bar(SDL_Renderer* r, const sport::View& v, float X, float Y, float W, float H) {
        using namespace sport;
        const SDL_FPoint p[6] = {{X, Y + H * 0.08f}, {X + W * 0.58f, Y}, {X + W, Y + H * 0.06f}, {X + W * 0.98f, Y + H}, {X + W * 0.36f, Y + H * 0.94f}, {X + W * 0.01f, Y + H}};
        const Color c[6] = {kRedHi, kRed, kRed, kRedDeep, kRed, kRed};
        fan(r, p, 6, c);
        poly(r, {{X + W * 0.03f, Y + v.s(3)}, {X + W * 1.01f, Y - v.s(6)}, {X + W, Y - v.s(2)}, {X + W * 0.05f, Y + v.s(4)}}, Color{255, 255, 255});
    }
    static std::string fit_label(const sport::Style& st, std::string s, float w) {
        if (sport::text_w(st, s) <= w) return s;
        while (!s.empty() && sport::text_w(st, s + "...") > w) s.pop_back();
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s + "...";
    }

    void render_mix(App& app, Ui& ui) {
        using namespace sport;
        const View& v = sv_;
        SDL_Renderer* r = ui.renderer();
        if (!draw_backdrop(app, ui, frame_dt_, sport::g_tab))
            quad(r, 0, 0, ui.width(), ui.height(), Color{34, 22, 20}, Color{22, 18, 20}, Color{10, 8, 9}, Color{16, 10, 9});
        ui.fill(0, v.y(100), ui.width(), ui.height() - v.y(100), Color{0, 0, 0, 90});
        const std::string race = champ_edit_ && champ_at_ >= 0 ? champ().name : saved_name_.empty() ? "Custom race" : saved_name_;
        const std::string cls = mix_slot_ >= 0 ? group_word_cap() + " " + std::to_string(mix_slot_ + 1) : std::string();
        if (mix_slot_ >= 0) heading(ui, v, "CUSTOM " + upper(cls), race + " \xe2\x80\xba Classes \xe2\x80\xba " + cls, 1);
        else heading(ui, v, "CHOOSE OPPONENTS", race + " \xe2\x80\xba Opponents\xe2\x80\x99 cars \xe2\x80\xba Custom", 1);
        const Color white{255, 255, 255}, glass{18, 14, 15, 196};
        static constexpr Color kTones[] = {{86, 156, 232}, {226, 74, 64}, {236, 150, 48}, {96, 190, 110}, {170, 120, 220}, {176, 110, 235}};
        const int n = int(mix_tiles_.size());

        // The tiles.
        const float X0 = 44, X1 = 1386 + sx_, top = kMixTop, bottom = kMixBottom + sy_, view_h = bottom - top;
        const float tw = (X1 - X0 - kMixGap * float(kMixCols - 1)) / float(kMixCols);
        const float content = n ? mix_tiles_.back().y + kMixH : 0;
        if (mix_sel_ < n) {
            const float fy = mix_tiles_[size_t(mix_sel_)].y;
            float target = std::clamp(mix_scroll_, fy + kMixH - view_h, std::max(fy + kMixH - view_h, fy - kMixHead));
            target = std::clamp(target, 0.0f, std::max(0.0f, content - view_h));
            mix_scroll_ += (target - mix_scroll_) * 0.3f;
            if (std::abs(target - mix_scroll_) < 0.5f) mix_scroll_ = target;
        }
        const SDL_Rect clip{int(v.x(X0 - 20)), int(v.y(top - 4)), int(std::ceil(v.s(X1 - X0 + 30))), int(std::ceil(v.s(view_h + 4)))};
        SDL_SetRenderClipRect(r, &clip);
        for (int i = 0; i < n; ++i) {
            const MixTile& t = mix_tiles_[size_t(i)];
            const float yy = top + t.y - mix_scroll_;
            if (i == 0 || t.section != mix_tiles_[size_t(i - 1)].section) {
                const float hy = yy - kMixHead, hx = v.x(X0 + 4);
                ui.text_face(FontFace::Wide, v.s(11), hx, v.y(hy + 20), t.section, kDim);
                const float lx = hx + ui_font::width(FontFace::Wide, v.s(11), t.section) + v.s(14);
                ui.fill(lx, v.y(hy + 15), v.x(X1) - lx, std::max(1.0f, v.s(1)), kLine);
            }
            if (yy + kMixH < top || yy > bottom) continue;
            const float X = v.x(X0 + float(t.col) * (tw + kMixGap)), Y = v.y(yy), W = v.s(tw), H = v.s(kMixH);
            const bool foc = i == mix_sel_, on = mix_ticked(t.key);
            ui.fill(X, Y, W, H, glass);
            if (foc) mix_bar(r, v, X, Y, W, H);
            else if (on) {
                ui.fill(X, Y, W, H, with_alpha(kRed, 0.16f));
                const Color edge = with_alpha(kRed, 0.7f);
                const float e = v.s(2);
                ui.fill(X, Y, W, e, edge), ui.fill(X, Y + H - e, W, e, edge), ui.fill(X, Y + e, e, H - 2 * e, edge), ui.fill(X + W - e, Y + e, e, H - 2 * e, edge);
            }
            poly(r, {{X + v.s(18), Y + v.s(16)}, {X + v.s(23), Y + v.s(16)}, {X + v.s(19), Y + H - v.s(16)}, {X + v.s(14), Y + H - v.s(16)}}, foc ? white : kTones[t.tone]);
            Style ns;
            ns.em = v.s(27), ns.color = foc ? white : t.taken ? kFaint : kCream;
            if (const float room = W - v.s(94), w = text_w(ns, t.title); w > room) ns.em *= std::max(0.8f, room / w); // (a long title)
            label(ui, X + v.s(36), Y + v.s(40), fit_label(ns, t.title, W - v.s(94)), ns);
            ui.text_face(FontFace::Wide, v.s(11), X + v.s(36), Y + v.s(66),
                         t.taken ? "IN " + upper(group_word_cap()) + " " + std::to_string(t.taken) : std::to_string(t.cars) + (t.cars == 1 ? " CAR" : " CARS"), foc ? white : kDim);
            // Its tick box.
            const float bx = X + W - v.s(46), by = Y + v.s(29), b = v.s(30);
            if (on) {
                ui.fill_round(bx, by, b, b, v.s(4), foc ? white : kRed);
                const Color c = foc ? kRed : white;
                const float s = b / 30;
                poly(r, {{bx + 5 * s, by + 15 * s}, {bx + 8.5f * s, by + 11.5f * s}, {bx + 15 * s, by + 18 * s}, {bx + 12.8f * s, by + 23.5f * s}}, c);
                poly(r, {{bx + 10.8f * s, by + 21.5f * s}, {bx + 22 * s, by + 6.5f * s}, {bx + 25.8f * s, by + 9.4f * s}, {bx + 12.8f * s, by + 23.5f * s}}, c);
            } else if (!t.taken) {
                const Color c = foc ? white : kFaint;
                const float e = v.s(2);
                ui.fill(bx, by, b, e, c), ui.fill(bx, by + b - e, b, e, c), ui.fill(bx, by + e, e, b - 2 * e, c), ui.fill(bx + b - e, by + e, e, b - 2 * e, c);
            }
            const float y0 = std::max(Y, v.y(top)), y1 = std::min(Y + H, v.y(bottom));
            if (y1 > y0) hits_.add({X, y0, W, y1 - y0}, kHitRow, i);
        }
        SDL_SetRenderClipRect(r, nullptr);
        if (content > view_h) {
            const float bh = view_h * view_h / content, by = top + (view_h - bh) * mix_scroll_ / (content - view_h);
            ui.fill(v.x(X1 + 12), v.y(by), v.s(3), v.s(bh), Color{255, 255, 255, 70});
        }

        // The grid they make.
        const float px = 1424 + sx_, pw = 452, PX = v.x(px), PW = v.s(pw), right = v.x(px + pw - 20), use_y = bottom - 84;
        ui.fill(PX, v.y(top), PW, v.s(use_y - 14 - top), glass);
        ui.text_face(FontFace::Wide, v.s(12), PX + v.s(22), v.y(top + 40), cls.empty() ? "YOUR GRID" : upper(cls), kDim);
        Style big;
        big.em = v.s(46), big.color = kAmber;
        const int opponents = mix_slot_ >= 0 ? mix_places() : grid_.shown();
        const std::string count = std::to_string(opponents);
        label(ui, right - text_w(big, count), v.y(top + 46), count, big);
        text_right(ui, FontFace::Wide, v.s(11), right - text_w(big, count) - v.s(14), v.y(top + 40), opponents == 1 ? "OPPONENT" : "OPPONENTS", kDim);
        const float list = top + 70, share_y = use_y - 292;
        const int fits = int((share_y - list) / 34), all = int(mix_shares_.size()), shown = all > fits ? fits - 1 : all;
        const float rowh = std::min(64.0f, (share_y - list) / float(std::max(1, all > fits ? fits : all)));
        for (int k = 0; k < shown; ++k) {
            const auto& [name, places] = mix_shares_[size_t(k)];
            const float y = list + float(k) * rowh;
            ui.fill(PX, v.y(y), PW, std::max(1.0f, v.s(1)), kLine);
            Style ns;
            ns.em = v.s(25), ns.color = places ? kCream : kFaint;
            label(ui, PX + v.s(22), v.y(y + rowh / 2 + 9), fit_label(ns, name, PW - v.s(130)), ns);
            Style cs;
            cs.em = v.s(30), cs.color = places ? white : kFaint;
            const std::string c = "\xc3\x97 " + std::to_string(places);
            label(ui, right - text_w(cs, c), v.y(y + rowh / 2 + 10), c, cs);
        }
        if (all > shown) ui.text_face(FontFace::Body, v.s(18), PX + v.s(22), v.y(list + float(shown) * rowh + 22), "and " + std::to_string(all - shown) + " more", kDim);
        if (!all) ui.text_face(FontFace::Body, v.s(19), PX + v.s(22), v.y(list + 34), themes_page() ? "Tick at least one theme or mod." : "Tick at least one class or mod.", kInk);
        ui.fill(PX, v.y(share_y), PW, std::max(1.0f, v.s(1)), kLine);
        ui.text_face(FontFace::Wide, v.s(12), PX + v.s(22), v.y(share_y + 34), "SHARE THE GRID", kDim);
        auto frame = [&](float x, float y, float w, float h, int item) { // (the cursor on a panel's button)
            if (mix_sel_ != n + item) return;
            const float e = v.s(3);
            ui.fill(x - e, y - e, w + 2 * e, e, white), ui.fill(x - e, y + h, w + 2 * e, e, white), ui.fill(x - e, y, e, h, white), ui.fill(x + w, y, e, h, white);
        };
        {
            const float X = PX + v.s(20), Y = v.y(share_y + 50), W = PW - v.s(40), H = v.s(46), W1 = W * 0.58f;
            ui.fill(X, Y, W, H, Color{255, 255, 255, 18});
            ui.fill(mix_.even ? X + W1 : X, Y, mix_.even ? W - W1 : W1, H, kRed);
            Style ns;
            ns.em = v.s(23);
            for (int k = 0; k < 2; ++k) {
                const char* const t = k ? "Evenly" : "By number of cars";
                ns.color = (k == 1) == mix_.even ? white : kDim;
                const float x = k ? X + W1 : X, w = k ? W - W1 : W1;
                label(ui, x + w / 2 - text_w(ns, t) / 2, Y + v.s(31), t, ns);
                hits_.add({x, Y, w, H}, k ? kHitRight : kHitLeft, n + kMixShare);
            }
            frame(X, Y, W, H, kMixShare);
        }
        ui.text_face(FontFace::Body, v.s(17), PX + v.s(22), v.y(share_y + 124), mix_.even ? "Every group gets as many places as the others." : "Bigger groups get more places.", kDim);
        ui.text_face(FontFace::Body, v.s(17), PX + v.s(22), v.y(share_y + 147), "No car repeats until its whole group is in.", kDim);
        {
            const float X = PX + v.s(20), Y = v.y(share_y + 170), W = PW - v.s(40), H = v.s(50);
            ui.fill(X, Y, W, H, mix_sel_ == n + kMixShuffle ? kRed : Color{255, 255, 255, 26});
            Style ns;
            ns.em = v.s(26), ns.color = kCream;
            label(ui, X + W / 2 - text_w(ns, "SHUFFLE CARS") / 2, Y + v.s(34), "SHUFFLE CARS", ns);
            frame(X, Y, W, H, kMixShuffle);
            hits_.add({X, Y, W, H}, kHitButton, n + kMixShuffle);
        }
        if (!mix_first_.empty())
            ui.text_face(FontFace::Body, v.s(16), PX + v.s(22), v.y(share_y + 250), fit_text(FontFace::Body, v.s(16), "First: " + mix_first_, PW - v.s(44)), kDim);
        {
            const bool ready = all > 0, foc = mix_sel_ == n + kMixUse;
            const float Y = v.y(use_y), H = v.s(84), k = v.s(14);
            const Color a = ready ? foc ? kRedHi : kRed : Color{60, 54, 54}, c = ready ? foc ? kRed : kRedDeep : Color{44, 40, 40};
            const SDL_FPoint p[4] = {{PX + k, Y + v.s(6)}, {PX + PW, Y}, {PX + PW - k, Y + H - v.s(6)}, {PX, Y + H}};
            const Color cols[4] = {a, a, mix(a, c, 0.5f), mix(a, c, 0.5f)};
            fan(r, p, 4, cols);
            if (foc) poly(r, {{PX + k, Y + v.s(1)}, {PX + PW + v.s(4), Y - v.s(8)}, {PX + PW, Y - v.s(3)}, {PX + k, Y + v.s(4)}}, white);
            Style ns;
            ns.em = v.s(40), ns.color = ready ? white : kFaint;
            label(ui, PX + v.s(36), Y + v.s(56), "USE THESE", ns);
            text_right(ui, FontFace::Wide, v.s(11), PX + PW - v.s(34), Y + v.s(48), std::to_string(all) + (all == 1 ? " GROUP" : " GROUPS"), ready ? Color{255, 225, 210} : kFaint);
            hits_.add({PX, Y, PW, H}, kHitButton, n + kMixUse);
        }
        ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + sy_), "{Cross} Tick    {Circle} Shuffle    {Start} Use these    {Triangle} Back", Color{214, 210, 206});
    }

    void custom_action(App& app, const CustomRow& row, int h, bool cross) {
        switch (row.kind) {
        case CRow::Course: {
            auto it = std::find_if(courses_.begin(), courses_.end(), [&](const PickerCourse& c) { return c.label == custom_.course; });
            const int n = int(courses_.size()), i = it == courses_.end() ? 0 : int(it - courses_.begin());
            if (cross) {
                course_picker_.set_labels("Custom race", "{Triangle}: back");
                course_picker_.set_sport(true, (saved_name_.empty() ? std::string("Custom race") : saved_name_) + " \xe2\x80\xba Course");
                course_picker_.open(courses_, i, [this](const std::string& c) { return course_length(c); });
                page_ = Page::Courses;
                picker_sound(app, "ok");
                return;
            }
            custom_.course = courses_[size_t((i + (h < 0 ? -1 : 1) + n) % n)].label;
            grid_.set_limit(course_grid_limit(app, custom_.course));
            apply_opponent_cars(app); // (a dirt course's classes are its own)
            break;
        }
        case CRow::MyCar: // the car page: your car and its colour
            if (cross) open_car_page(app, kCustomCar, custom_.car, custom_.paint);
            return;
        case CRow::Car2:
            if (cross) open_car_page(app, kCustomCar2, custom_.car2, custom_.paint2);
            return;
        case CRow::Players:
            custom_.players = 3 - custom_.players;
            grid_.set_players(custom_.players);
            grid_.set_limit(course_grid_limit(app, custom_.course));
            if (custom_.players == 2) second_defaults(app);
            for (const std::vector<CustomRow> all = custom_rows(); const CustomRow& r : all) // (the cursor stays on it)
                if (r.kind == CRow::Players) custom_sel_ = int(&r - all.data()), cur_sel_ = custom_sel_;
            break;
        case CRow::Screen: custom_.split_top = !custom_.split_top; break;
        case CRow::Head: return;
        case CRow::Laps:
            custom_.laps = (custom_.laps - 1 + h + kMaxLaps) % kMaxLaps + 1;
            fit_wear_mode();
            break;
        case CRow::Gearbox: custom_.manual = !custom_.manual; break;
        case CRow::CatchUp: custom_.catch_up = !custom_.catch_up; break;
        case CRow::Order: custom_.fastest_first = !custom_.fastest_first; break;
        case CRow::Balance: custom_.bop = !custom_.bop; break;
        case CRow::Classes: // the Classes page
            if (!cross) return;
            page_ = Page::Classes;
            classes_sel_ = 0;
            picker_sound(app, "ok");
            return;
        case CRow::Opponents: {
            if (multiclass_on()) { // (multiclass: each class's own cars)
                picker_sound(app, "cancel");
                return;
            }
            const int to = (custom_.opponent_cars + (h < 0 ? kOcCount - 1 : 1)) % kOcCount;
            if (cross && (custom_.opponent_cars == kOcCustom || to == kOcCustom)) return open_mix(app); // (its page: it is set there)
            custom_.opponent_cars = to;
            if (to == kOcCustom) custom_.mix = mix_start(), custom_.mix.seed = new_seed();
            apply_opponent_cars(app, true);
            break;
        }
        case CRow::TimeOfDay: {
            if (custom_own_time()) return picker_sound(app, "disable");
            const int n = race::TimeOfDay::kTimes, d = h < 0 ? -1 : 1;
            custom_.tod = (custom_.tod + d + n) % n;
            break;
        }
        case CRow::TimeSpeed: {
            if (custom_own_time()) return picker_sound(app, "disable");
            const int n = race::TimeOfDay::kSpeeds, d = h < 0 ? -1 : 1;
            custom_.tod_speed = (custom_.tod_speed + d + n) % n;
            break;
        }
        case CRow::Tires: // the Tyres page
            if (!cross) return;
            page_ = Page::Tires;
            tires_sel_ = 0;
            picker_sound(app, "ok");
            return;
        case CRow::Qualifying: // the Weekend page
            if (custom_.players == 2) { // (one player's sessions)
                picker_sound(app, "cancel");
                return;
            }
            if (!cross) return;
            page_ = Page::Weekend;
            weekend_sel_ = 0;
            picker_sound(app, "ok");
            return;
        case CRow::Grid:
            if (const int who = grid_.action(row.grid, h, cross); who == OpponentGrid::kPlayer) {
                open_car_page(app, kCustomCar, custom_.car, custom_.paint);
                return;
            } else if (who == OpponentGrid::kPlayer2) {
                open_car_page(app, kCustomCar2, custom_.car2, custom_.paint2);
                return;
            } else if (who != OpponentGrid::kNobody) {
                open_car_page(app, who, grid_.car(who).car, grid_.car(who).paint);
                return;
            }
            break;
        case CRow::Save:
            if (cross) begin_naming(app);
            return;
        case CRow::Delete: // (twice: it cannot be undone)
            if (!cross) return;
            if (delete_armed_) {
                delete_armed_ = false;
                delete_race(app);
                picker_sound(app, "ok");
            } else {
                delete_armed_ = true;
                picker_sound(app, "cursor");
            }
            return;
        case CRow::Start:
            if (cross && champ_edit_) end_series_edit(app);
            else if (cross) begin_custom(app);
            return;
        }
        picker_sound(app, "cursor");
        remember(app);
    }

    // Controlled tires and the wear rate are offered with tire wear only (greyed out without it, and on dirt, which has none).
    bool tires_free_choice_allowed() const { return custom_.tire_wear && !dirt_course(custom_.course); }
    std::string tires_summary() const {
        if (dirt_course(custom_.course)) return "Dirt";
        if (!custom_.tire_wear) return "No wear";
        return std::string(custom_.controlled_tires ? "Controlled, " : "Free, ") +
               race::wear_mode_name(race::WearMode(custom_.wear_mode));
    }
    // The wear rates' config keys (race::WearMode order).
    static constexpr const char* kWearModeKeys[race::kWearModes] = {"realistic", "proportionate", "original"};
    static int wear_mode_index(const std::string& key) {
        for (int i = 0; i < race::kWearModes; ++i)
            if (key == kWearModeKeys[i]) return i;
        return 0;
    }
    bool wear_mode_offered(int m) const {
        return race::WearMode(m) != race::WearMode::Proportionate || custom_.laps <= race::kProportionateMaxLaps;
    }
    // Proportionate is for races of at most kProportionateMaxLaps laps: a longer race on it goes Realistic.
    void fit_wear_mode() {
        if (!wear_mode_offered(custom_.wear_mode)) custom_.wear_mode = int(race::WearMode::Realistic);
    }

    // --- the Classes page (Race Edition): a multiclass race, race/multiclass.h ----------------------------------------------
    // Up to four groups in four slots: race classes, or themes (Race by; game::group_key). The player races in its car's
    // group, chosen on the page by picking one of a group's cars; the slot its group takes when no slot has it: my_slot.

    std::array<std::string, 4>& slot_keys() { return custom_.by_theme ? custom_.theme_slots : custom_.class_slots; }
    const std::array<std::string, 4>& slot_keys() const { return custom_.by_theme ? custom_.theme_slots : custom_.class_slots; }
    std::string group_of(int car) const {
        return size_t(car) < cars_.size() ? group_of_label(cars_[size_t(car)].label) : std::string();
    }
    // (a mod's road car: its mod's group when that is in a slot, else its road class's)
    std::string group_of_label(const std::string& label) const {
        return game::group_key_in(label, {slot_keys().begin(), slot_keys().end()}, custom_.by_theme);
    }
    // The player's car's group ("" none: no multiclass).
    std::string my_class() const { return group_of(custom_.car); }
    // The slots as the race has them: each a group with cars (else ""), once; the player's group in its slot.
    std::array<std::string, 4> slots() const {
        std::array<std::string, 4> out{};
        const std::string mine = my_class();
        for (size_t k = 0; k < 4; ++k) {
            const std::string& g = slot_keys()[k];
            if (g.empty() || game::is_theme_key(g) != custom_.by_theme || std::find(out.begin(), out.end(), g) != out.end()) continue;
            if (g == mine || !class_cars(g).empty()) out[k] = g;
        }
        if (!mine.empty() && std::find(out.begin(), out.end(), mine) == out.end()) out[size_t(std::clamp(custom_.my_slot, 0, 3))] = mine;
        return out;
    }
    int my_slot_now() const {
        const std::string mine = my_class();
        if (mine.empty()) return -1;
        const std::array<std::string, 4> placed = slots();
        return int(std::find(placed.begin(), placed.end(), mine) - placed.begin());
    }
    // The race's groups: the player's, then the others in slot order.
    std::vector<std::string> chosen_classes() const {
        std::vector<std::string> out;
        const std::string mine = my_class();
        if (mine.empty()) return out;
        out.push_back(mine);
        for (const std::string& c : slots())
            if (!c.empty() && c != mine) out.push_back(c);
        if (custom_.players == 2 && custom_.multiclass && out.size() < 4) // (player 2's class races too)
            if (const std::string g = group_of(custom_.car2); !g.empty() && std::find(out.begin(), out.end(), g) == out.end()) out.push_back(g);
        return out;
    }
    bool multiclass_on() const { return custom_.multiclass && chosen_classes().size() > 1; }
    // The groups to choose from (with cars): the classes; or the themes, then the race series (a race car's theme).
    std::vector<std::string> group_options() const {
        std::vector<std::string> out;
        const game::RaceClasses& rc = game::race_classes();
        if (custom_.by_theme) {
            for (const game::RaceTheme& t : rc.themes()) out.push_back(std::string(game::kThemeKey) + t.id);
            for (const game::RaceClass& c : rc.classes())
                if (c.group != "road") out.push_back(std::string(game::kThemeKey) + c.id);
        } else {
            for (const game::RaceClass& c : rc.classes()) out.push_back(c.id);
        }
        const std::string mine = my_class();
        std::erase_if(out, [&](const std::string& g) { return g != mine && class_cars(g).empty(); });
        return out;
    }
    const char* group_word() const { return custom_.by_theme ? "theme" : "class"; }
    std::string group_word_cap() const { return custom_.by_theme ? "Theme" : "Class"; }
    static std::string class_name(const std::string& id) { return game::group_name(id); }
    static std::string short_class_name(const std::string& id) {
        std::string n = class_name(id);
        if (size_t p = n.find(" ("); p != std::string::npos) n.resize(p);
        return n;
    }
    std::string classes_summary() const {
        if (!multiclass_on()) return custom_.multiclass ? std::string("Multiclass: add a ") + group_word() : "One class";
        std::string s;
        for (const std::string& c : chosen_classes()) s += (s.empty() ? "" : " vs ") + short_class_name(c);
        return s;
    }
    // A class's cars on the list (no garage or arcade cars), the player's car left out.
    std::vector<int> class_cars(const std::string& id) const {
        std::vector<int> out;
        for (int i = 0; i < int(cars_.size()); ++i) {
            const PickerCar& c = cars_[size_t(i)];
            if (i == custom_.car || c.garage >= 0 || !c.arcade.empty()) continue;
            const game::CarClassEntry* e = race_entry(i);
            if (e && (game::is_mod_key(id) ? game::in_group(*e, id) : group_of(i) == id)) out.push_back(i);
        }
        return out;
    }
    // The lineup shared out between the classes in turn (the player's class first: it gets the odd car), each class's
    // cars picked from its own, a car once while the class has more.
    void apply_multiclass(App& app) {
        const std::vector<std::string> cls = chosen_classes();
        std::vector<std::vector<int>> pools;
        std::mt19937 rng(u32(std::hash<std::string>{}(car_key(cars_[size_t(custom_.car)]) + "/mc")) ^ mix_seed_);
        for (size_t at = 0; at < cls.size(); ++at) {
            const std::string& c = cls[at];
            if (game::is_mix_key(c)) { // (shared between its groups, as its page shows)
                const game::GroupMix g = game::mix_of(c);
                const int places = grid_.shown() / int(cls.size()) + (int(at) < grid_.shown() % int(cls.size()));
                pools.emplace_back();
                for (const game::MixedCar& m : class_lineup({g.groups, g.even, mix_seed_}, places)) pools.back().push_back(m.car);
                if (pools.back().empty()) pools.back().push_back(custom_.car);
                continue;
            }
            pools.push_back(class_cars(c));
            if (pools.back().empty()) pools.back().push_back(custom_.car);
            std::shuffle(pools.back().begin(), pools.back().end(), rng);
        }
        std::vector<size_t> next(cls.size(), 0);
        for (int k = 0; k < OpponentGrid::kMaxCars; ++k) {
            const size_t c = size_t(k) % cls.size();
            const int car = pools[c][next[c]++ % pools[c].size()];
            grid_.set_car(k, car, k % std::max(1, grid_.paint_count(app, car)));
        }
        order_key_.clear();
    }
    // The classes in grid order: the fastest first, by their cars' mean grid figure (kg per power) in the lineup.
    std::vector<std::string> multiclass_order(App& app) {
        std::vector<std::string> cls = chosen_classes();
        std::vector<double> mean(cls.size(), 1e9);
        const auto data = app.vfs() ? race::exact_program_data(*app.vfs()) : nullptr;
        if (data) {
            std::vector<double> sum(cls.size(), 0);
            std::vector<int> n(cls.size(), 0);
            auto add = [&](const std::string& label) {
                const std::string key = group_of_label(label);
                if (key.empty()) return;
                const auto it = std::find(cls.begin(), cls.end(), key);
                if (it == cls.end()) return;
                const std::optional<sim::exact::Equipment> eq = race::exact_equipment(db_, race::ExactCarSource{label});
                if (!eq) return;
                const size_t c = size_t(it - cls.begin());
                sum[c] += race::exact_grid_figure(db_, *data, *eq, power_hp_), ++n[c];
            };
            add(cars_[size_t(custom_.car)].label);
            for (int k = 0; k < grid_.shown(); ++k) add(grid_.car(k).label);
            for (size_t c = 0; c < cls.size(); ++c)
                if (n[c]) mean[c] = sum[c] / n[c];
        }
        std::vector<size_t> idx(cls.size());
        std::iota(idx.begin(), idx.end(), 0);
        std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return mean[a] < mean[b]; });
        std::vector<std::string> out;
        for (size_t i : idx) out.push_back(cls[i]);
        return out;
    }
    // The lineup's grid order with classes: by class (multiclass_order), then by figure with Fastest first, else as listed.
    std::vector<int> multiclass_grid_order(App& app, int n) {
        const std::vector<std::string> order = multiclass_order(app);
        std::vector<int> rank(size_t(n), int(order.size())), fig(size_t(n), 0);
        const auto data = custom_.fastest_first && app.vfs() ? race::exact_program_data(*app.vfs()) : nullptr;
        for (int k = 0; k < n; ++k) {
            const std::string& label = grid_.car(k).label;
            if (auto it = std::find(order.begin(), order.end(), group_of_label(label)); it != order.end()) rank[size_t(k)] = int(it - order.begin());
            if (data)
                if (const auto eq = race::exact_equipment(db_, race::ExactCarSource{label})) fig[size_t(k)] = race::exact_grid_figure(db_, *data, *eq, power_hp_);
        }
        std::vector<int> o(static_cast<size_t>(n));
        std::iota(o.begin(), o.end(), 0);
        std::stable_sort(o.begin(), o.end(), [&](int a, int b) {
            if (rank[size_t(a)] != rank[size_t(b)]) return rank[size_t(a)] < rank[size_t(b)];
            return fig[size_t(a)] < fig[size_t(b)];
        });
        return o;
    }

    static constexpr int kClassMixHit = 20; // (+ a slot: its card's Custom button)
    static constexpr int kClassesRows = 6; // Multiclass, Race by, Class (Theme) 1 .. 4
    UiRect classes_row_rect(int i) const { return {kTiresX, kTiresY + 26 + float(i) * kTiresH, kTiresW, kTiresH}; } // (a round's page)
    bool classes_row_greyed(int i) const {
        if (my_class().empty()) return true;
        return i > 0 && !custom_.multiclass;
    }
    // A second group to race with when there is one group (the next one listed after the player's).
    void fill_second_group() {
        if (chosen_classes().size() >= 2) return;
        std::array<std::string, 4> placed = slots();
        const std::string mine = my_class();
        for (const std::string& g : group_options())
            if (g != mine && !taken_by(g, -1, placed)) {
                for (std::string& at : placed)
                    if (at.empty()) {
                        at = g;
                        break;
                    }
                slot_keys() = placed;
                return;
            }
    }
    // The player at the back of its group's block on the grid (the groups in blocks, the fastest first: multiclass_order).
    void place_at_back_of_class(App& app) {
        if (!multiclass_on()) return;
        const std::vector<std::string> order = multiclass_order(app);
        const auto rank = [&](const std::string& g) { return int(std::find(order.begin(), order.end(), g) - order.begin()); };
        const int mine = rank(my_class());
        int place = 0;
        for (int k = 0; k < grid_.shown(); ++k)
            if (rank(group_of_label(grid_.car(k).label)) <= mine) ++place;
        grid_.set_player_place(place);
    }
    // The car picker on a group's cars only: the player races in the group (slot `slot`) with the car chosen.
    void open_group_pick(App& app, int slot) {
        const std::string g = slot_keys()[size_t(slot)];
        int start = my_class() == g ? custom_.car : -1;
        if (start < 0) {
            const std::vector<int> cars = class_cars(g);
            start = cars.empty() ? custom_.car : cars.front();
        }
        picking_ = kGroupCar;
        group_pick_slot_ = slot;
        assign_classes(dirt_course(custom_.course));
        const std::string race = champ_edit_ && champ_at_ >= 0 ? champ().name : saved_name_.empty() ? "Custom race" : saved_name_;
        car_picker_.set_sport(true, race + " \xe2\x80\xba " + group_word_cap() + " " + std::to_string(slot + 1) + ": " + class_name(g));
        car_picker_.lock_filter(short_class_name(g));
        car_picker_.open(app, art_, db_, cars_, start, start == custom_.car ? custom_.paint : 0, [](int, int) { return std::string(); },
                         [this, g](int i) { return group_of(i) == g; });
        page_ = Page::Cars;
        picker_sound(app, "ok");
    }
    void classes_action(App& app, int i, int h, bool cross) {
        if (!h && !cross) return;
        if (classes_row_greyed(i)) {
            picker_sound(app, "cancel");
            return;
        }
        if (i == 0) {
            custom_.multiclass = !custom_.multiclass;
            if (custom_.multiclass) fill_second_group();
        } else if (i == 1) {
            custom_.by_theme = !custom_.by_theme;
            fill_second_group();
        } else {
            const int slot = i - 2, mine = my_slot_now();
            std::array<std::string, 4> placed = slots();
            if (cross && placed[size_t(slot)].empty()) return open_mix(app, slot);
            if (cross && !placed[size_t(slot)].empty()) { // race in this group: choose one of its cars
                slot_keys() = placed;
                open_group_pick(app, slot);
                return;
            }
            // The groups with cars not in another slot, and None but for the player's slot.
            std::vector<std::string> opts;
            if (slot != mine) opts.push_back("");
            const std::string now = placed[size_t(slot)];
            if (game::is_mix_key(now)) slot_mix_[size_t(slot)] = now;
            slot_keys() = placed;
            if (game::is_mix_key(now)) slot_keys()[size_t(slot)].clear(); // (its groups are to choose from by themselves)
            for (const std::string& g : group_options())
                if (g == now || !taken_by(g, slot, placed)) opts.push_back(g);
            slot_keys() = placed;
            if (const std::string& m = slot_mix_[size_t(slot)]; !m.empty() && game::is_theme_key(m) == custom_.by_theme && !taken_by(m, slot, placed)) opts.push_back(m);
            const auto it = std::find(opts.begin(), opts.end(), placed[size_t(slot)]);
            const int n = int(opts.size()), at = it == opts.end() ? -1 : int(it - opts.begin());
            if (n < 2 && at >= 0) {
                picker_sound(app, "cancel");
                return;
            }
            const std::string old = placed[size_t(slot)];
            placed[size_t(slot)] = opts[size_t(((at < 0 ? 0 : at + (h < 0 ? -1 : 1)) + n) % n)];
            slot_keys() = placed;
            if (slot == mine && my_class() != placed[size_t(slot)]) { // the player's own group changed: a car of the new one (cancelled: as it was)
                group_pick_undo_ = old;
                open_group_pick(app, slot);
                return;
            }
        }
        apply_opponent_cars(app, true);
        picker_sound(app, "cursor");
        remember(app);
    }
    // The sub-pages' buttons: Triangle back to the race, Start starts it (as on its page).
    bool sub_common(App& app) {
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle)) {
            go_back(app);
            return true;
        }
        if (m.pressed(PadButton::Start)) {
            page_ = Page::Custom;
            if (champ_edit_) end_series_edit(app);
            else start_custom(app);
            return true;
        }
        return false;
    }
    void update_classes(App& app) {
        if (sub_common(app)) return;
        const MenuInput& m = app.menu();
        if (int v = m.vertical()) {
            classes_sel_ = (classes_sel_ + v + kClassesRows) % kClassesRows;
            picker_sound(app, "cursor");
        }
        if (m.pressed(PadButton::Circle) && classes_sel_ >= 2) {
            if (classes_row_greyed(classes_sel_)) return picker_sound(app, "cancel");
            return open_mix(app, classes_sel_ - 2);
        }
        if (int h = m.horizontal(); h || m.pressed(PadButton::Cross)) classes_action(app, classes_sel_, h, m.pressed(PadButton::Cross));
    }
    std::string classes_hint(int i) const {
        if (my_class().empty()) return std::string("Your car has no race ") + group_word() + ": one class only";
        if (classes_row_greyed(i)) return "Turn Multiclass on to race classes or themes against each other";
        if (i == 0) return "Up to four groups in one race: your position and the gaps count yours only";
        if (i == 1)
            return custom_.by_theme ? "Groups by theme (Tuner vs American Muscle): Balance levels each theme's cars"
                                    : "Groups by race class (GT500 vs GT300)";
        const int slot = i - 2;
        const std::array<std::string, 4> placed = slots();
        if (slot == my_slot_now()) return std::string("You race in this ") + group_word() + ": {Cross} change car, {Left/Right} pick another, {Circle} mix your own";
        if (placed[size_t(slot)].empty()) return std::string("{Left/Right} a ") + group_word() + " to add, {Cross} mix your own from any " + (custom_.by_theme ? "themes" : "classes") + " and mods";
        return std::string("{Cross} race in this ") + group_word() + ": choose one of its cars, {Circle} mix your own";
    }
    void render_classes(App& app, Ui& ui) {
        std::vector<SubRow> rows;
        const std::array<std::string, 4> placed = slots();
        const int mine_at = custom_.multiclass ? my_slot_now() : -1;
        rows.push_back({"Multiclass", custom_.multiclass ? "On" : "Off", classes_row_greyed(0)});
        rows.push_back({"Race by", custom_.by_theme ? "Themes" : "Classes", classes_row_greyed(1)});
        for (int k = 0; k < 4; ++k) {
            const std::string& g = placed[size_t(k)];
            rows.push_back({group_word_cap() + " " + std::to_string(k + 1), g.empty() ? "None" : short_class_name(g), classes_row_greyed(k + 2), k == mine_at});
        }
        const std::string mine = my_class();
        const std::string sub = mine.empty() ? std::string("Your car has no race ") + group_word() + ": one class only"
                              : custom_.multiclass ? "You race in " + std::string(group_word()) + " " + std::to_string(my_slot_now() + 1) + ": " +
                                                         short_class_name(mine) + " \xc2\xb7 " + cars_[size_t(custom_.car)].name
                                                   : "Your car\xe2\x80\x99s " + std::string(group_word()) + ": " + class_name(mine);
        const UiRect box = render_sub(app, ui, "Classes", sub, rows, classes_sel_, classes_hint(classes_sel_));
        render_classes_card(app, ui, box);
    }

    // --- championships (Race Edition, game/quick_championship.h) ------------------------------------------------------------
    // A series of custom races with one field: the series' settings are a custom race's (the car, the lineup, the classes, the
    // weekend ...) in its [quickrace_champ<n>] section; each round its own course, laps and time of day. Entrant 0 is the
    // player, k + 1 the lineup's car k.

    struct ChampEntry {
        std::string section;
        game::QuickChampionship c;
    };
    IniDocument origin_, stood_;  // the race read last: the settings as they were; as shown, others standing in (keep_missing)
    std::string origin_section_;
    std::vector<ChampEntry> champs_;
    int champ_at_ = -1; // the championship on its page (champs_), -1 none
    int champ_sel_ = 0, champ_round_ = 0, champ_round_sel_ = 0;
    int content_ = 0; // App::content_revision when the lists were read
    bool champ_edit_ = false;      // the custom race page edits the series' settings
    bool champ_pick_ = false;      // the course picker chooses a round's course
    std::string champ_running_;    // the championship whose round is racing
    std::vector<int> champ_entry_; // the round's opponents (the request's order): each one's entrant
    std::string champ_note_;       // the page's last message

    game::QuickChampionship& champ() { return champs_[size_t(champ_at_)].c; }
    const game::QuickChampionship& champ() const { return champs_[size_t(champ_at_)].c; }
    std::string champ_section() const { return champs_[size_t(champ_at_)].section; }

    void read_champs(App& app) {
        const std::string at = champ_at_ >= 0 ? champ_section() : std::string();
        champs_.clear();
        champ_at_ = -1;
        for (const IniDocument::Section& sec : app.config().sections())
            if (sec.name.rfind(kChampSection, 0) == 0) {
                ChampEntry e{sec.name, {}};
                e.c.read(app.config(), sec.name);
                if (e.c.name.empty()) continue;
                if (sec.name == at) champ_at_ = int(champs_.size());
                champs_.push_back(std::move(e));
            }
    }

    void save_champ(App& app) {
        champ().write(app.config(), champ_section());
        app.save_config();
    }

    static std::string champ_list_name(const game::QuickChampionship& c) {
        if (c.finished()) return c.name + "  (finished)";
        return c.name + "  (round " + std::to_string(c.done() + 1) + " of " + std::to_string(c.rounds.size()) + ")";
    }

    // A new championship: the last custom race's settings, its course the first round.
    std::string new_champ(App& app) {
        IniDocument& cfg = app.config();
        int last = 0;
        for (const IniDocument::Section& sec : cfg.sections())
            if (sec.name.rfind(kChampSection, 0) == 0)
                last = std::max(last, std::atoi(sec.name.c_str() + std::string(kChampSection).size()));
        const std::string section = kChampSection + std::to_string(last + 1);
        read_custom(cfg, kCustomSection);
        custom_.players = 1, grid_.set_players(1); // (one player's series)
        custom_defaults(app);
        write_shown(cfg, section);
        game::QuickChampionship c;
        c.name = "Championship " + std::to_string(last + 1);
        c.rounds = {{custom_.course, custom_.laps, -1}};
        c.write(cfg, section);
        app.save_config();
        LOG_INFO("Quick race: new championship (%s)", section.c_str());
        return section;
    }

    void open_champ(App& app, const std::string& section) {
        champ_at_ = -1;
        read_champs(app);
        for (size_t i = 0; i < champs_.size(); ++i)
            if (champs_[i].section == section) champ_at_ = int(i);
        if (champ_at_ < 0) return;
        read_custom(app.config(), section);
        custom_defaults(app);
        page_ = Page::Champ;
        champ_sel_ = int(champ_items().size()) - 1; // on Start
        delete_armed_ = false;
        champ_note_.clear();
        picker_sound(app, "ok");
    }

    void leave_champ(App& app) {
        const std::string section = champ_at_ >= 0 ? champ_section() : std::string();
        remember(app);
        app.save_config();
        champ_at_ = -1;
        read_custom(app.config(), kCustomSection); // (the custom race as it was)
        custom_defaults(app);
        page_ = Page::Events;
        delete_armed_ = false;
        refresh_list(app, "");
        for (size_t r = 0; r < rows_.size(); ++r)
            if (rows_[r].champ > 0 && champs_[size_t(rows_[r].champ - 1)].section == section) row_ = int(r);
        center_row();
    }

    void end_series_edit(App& app) {
        champ_edit_ = false;
        remember(app);
        app.save_config();
        page_ = Page::Champ;
        picker_sound(app, "ok");
    }

    // The lineup's cars in the race (car k: entrant k + 1), and each entrant's class in a multiclass series (else none).
    std::vector<int> champ_entrants() const {
        std::vector<int> e{0};
        for (int at = 0; at < grid_.shown(); ++at)
            e.push_back(grid_.who(grid_.opponent_row(at)) + 1);
        return e;
    }
    std::vector<std::string> entrant_classes() const {
        if (!multiclass_on()) return {};
        std::vector<std::string> cls(size_t(OpponentGrid::kMaxCars) + 1);
        cls[0] = my_class();
        for (int k = 0; k < OpponentGrid::kMaxCars; ++k)
            cls[size_t(k) + 1] = group_of(grid_.car(k).car);
        return cls;
    }
    std::string entrant_name(int e) const {
        return e == 0 ? "You: " + cars_[size_t(custom_.car)].name : cars_[size_t(grid_.car(e - 1).car)].name;
    }

    // The next round: the series' race on the round's course, laps and time.
    void start_champ_round(App& app) {
        game::QuickChampionship& c = champ();
        if (c.finished()) {
            champ_note_ = "The championship is over: Restart to race it again";
            picker_sound(app, "cancel");
            return;
        }
        if (c.rounds.size() < 2) {
            champ_note_ = "A championship has 2 rounds at least: add one";
            picker_sound(app, "cancel");
            return;
        }
        for (size_t i = size_t(c.done()); i < c.rounds.size(); ++i)
            if (std::none_of(courses_.begin(), courses_.end(), [&](const PickerCourse& k) { return k.label == c.rounds[i].course; })) {
                champ_note_ = "Round " + std::to_string(i + 1) + ": " + course_name(c.rounds[i].course) + " is not there now" +
                              (gt4::is_course(c.rounds[i].course) ? ": it needs your GT4 disc" : "") + ". Or change the round's course";
                picker_sound(app, "cancel");
                return;
            }
        for (size_t i = size_t(c.done()); i < c.rounds.size(); ++i)
            if (const int limit = course_grid_limit(app, c.rounds[i].course); limit < grid_.shown()) {
                champ_note_ = "Round " + std::to_string(i + 1) + ": " + course_name(c.rounds[i].course) + "'s grid takes " +
                              std::to_string(limit) + " opponents (the series has " + std::to_string(grid_.shown()) + ")";
                picker_sound(app, "cancel");
                return;
            }
        const game::ChampRound& r = c.rounds[size_t(c.done())];
        custom_.course = r.course, custom_.laps = r.laps;
        if (r.tod >= 0) custom_.tod = r.tod;
        fit_wear_mode();
        champ_running_ = champ_section();
        picker_sound(app, "ok");
        start_custom(app);
    }

    // A round raced: its points (a retirement scores none; a round left from the race menu before START does not count).
    void champ_result(App& app, const std::optional<menu::flow::GameResult>& r) {
        const std::string section = std::exchange(champ_running_, std::string());
        if (section.empty()) return;
        read_custom(app.config(), section); // (the series' own settings again)
        custom_defaults(app);
        if (champ_at_ < 0 || champ_section() != section) return;
        if (!r || !r->started) {
            champ_note_ = "The round was not raced";
            return;
        }
        std::vector<int> order;
        for (int i : r->order) order.push_back(i < 0 ? 0 : size_t(i) < champ_entry_.size() ? champ_entry_[size_t(i)] : -1);
        game::QuickChampionship& c = champ();
        const std::vector<std::string> cls = entrant_classes();
        const int before = c.points_of(0);
        c.score(order, cls, !r->finished || r->abandoned);
        save_champ(app);
        const game::ChampResult& x = c.results.back();
        champ_note_ = "Round " + std::to_string(c.done()) + ": " +
                      (x.player_place ? OpponentGrid::ordinal(x.player_place) + (cls.empty() ? "" : " in class") + ", +" +
                                            std::to_string(c.points_of(0) - before) + " pts"
                                      : std::string("retired, no points"));
        if (c.finished()) {
            const std::vector<int> st = c.standings(OpponentGrid::kMaxCars + 1, cls, cls.empty() ? "" : cls[0]);
            if (!st.empty()) champ_note_ += st[0] == 0 ? "   You are the champion!" : "   Champion: " + entrant_name(st[0]);
        }
        std::string list;
        for (int e : order) list += (list.empty() ? "" : " ") + std::to_string(e);
        LOG_INFO("Quick race: championship \"%s\" round %d scored (order %s%s): %s", c.name.c_str(), c.done(), list.c_str(),
                 !r->finished || r->abandoned ? ", the player retired" : "", champ_note_.c_str());
    }

    // The championship's page: the series, the rounds, the buttons at the left; the standings at the right.
    enum class ChItem { Series, Round, Add, Restart, Delete, Start };
    struct ChampItem {
        ChItem kind;
        int round;
        UiRect r;
        UiRect d = {}; // (design units)
    };
    float champ_scroll_ = 0; // the rounds' scroll (design units)
    sport::Shard ch_cur_;    // the championship pages' cursor
    int ch_cur_sel_ = -1;
    // (design units: the car and the series at the left, the rounds in the middle, the standings and Start at the right)
    static constexpr float kSeriesH = 250, kRoundH = 70, kAddH = 58, kChampBtnH = 52;
    float rounds_top() const { return kColTop + kGridHead; }
    float rounds_bottom() const { return col_bottom() - 44; }
    std::vector<ChampItem> champ_items() const {
        std::vector<ChampItem> v;
        const game::QuickChampionship& c = champ();
        auto add = [&](ChItem k, int round, UiRect d) { v.push_back({k, round, to_ui(d), d}); };
        const float aw = col_a_w(), sy = kColTop + 166;
        add(ChItem::Series, -1, {44, sy, aw, kSeriesH});
        const float by = sy + kSeriesH + 14, bw = (aw - 12) / 2;
        add(ChItem::Restart, -1, {44, by, bw, kChampBtnH});
        add(ChItem::Delete, -1, {44 + bw + 12, by, bw, kChampBtnH});
        const float bx = col_b_x(), bwid = col_c_x() - 28 - bx;
        float y = rounds_top() - champ_scroll_;
        for (size_t i = 0; i < c.rounds.size(); ++i, y += kRoundH) add(ChItem::Round, int(i), {bx, y, bwid, kRoundH});
        if (int(c.rounds.size()) < game::kChampMaxRounds) add(ChItem::Add, -1, {bx, y, bwid, kAddH});
        add(ChItem::Start, -1, {col_c_x(), col_bottom() - kStartH, col_c_w(), kStartH});
        return v;
    }
    // The rounds' scroll: the focused round (or Add) kept in view.
    void follow_round() {
        const game::QuickChampionship& c = champ();
        const float content = float(c.rounds.size()) * kRoundH + (int(c.rounds.size()) < game::kChampMaxRounds ? kAddH : 0);
        const float view = rounds_bottom() - rounds_top();
        const std::vector<ChampItem> items = champ_items();
        const ChampItem& at = items[size_t(std::clamp(champ_sel_, 0, int(items.size()) - 1))];
        if (at.kind == ChItem::Round || at.kind == ChItem::Add) {
            const float top = at.d.y + champ_scroll_ - rounds_top();
            if (top < champ_scroll_) champ_scroll_ = top;
            if (top + at.d.h > champ_scroll_ + view) champ_scroll_ = top + at.d.h - view;
        }
        champ_scroll_ = std::clamp(champ_scroll_, 0.0f, std::max(0.0f, content - view));
    }

    void champ_action(App& app, int i, int h, bool cross) {
        const std::vector<ChampItem> items = champ_items();
        if (i < 0 || i >= int(items.size())) return;
        const ChampItem& it = items[size_t(i)];
        game::QuickChampionship& c = champ();
        auto refuse = [&](const std::string& why) {
            champ_note_ = why;
            picker_sound(app, "cancel");
        };
        auto twice = [&](auto&& then) { // (Restart, Delete: they cannot be undone)
            if (!cross) return;
            if (!std::exchange(delete_armed_, !delete_armed_)) {
                picker_sound(app, "cursor");
                return;
            }
            then();
        };
        switch (it.kind) {
        case ChItem::Series:
            if (!cross) return;
            if (c.started()) return refuse("The car and the field are fixed once the series has started");
            champ_edit_ = true;
            page_ = Page::Custom;
            custom_sel_ = 0;
            picker_sound(app, "ok");
            return;
        case ChItem::Round:
            if (it.round < c.done()) return refuse("Round " + std::to_string(it.round + 1) + " has been raced");
            if (cross) {
                page_ = Page::ChampRound;
                champ_round_ = it.round, champ_round_sel_ = 0;
                delete_armed_ = false;
                picker_sound(app, "ok");
                return;
            }
            if (h) {
                int& laps = c.rounds[size_t(it.round)].laps;
                laps = (laps - 1 + h + kMaxLaps) % kMaxLaps + 1;
                save_champ(app);
                picker_sound(app, "cursor");
            }
            return;
        case ChItem::Add:
            if (!cross) return;
            c.rounds.push_back({c.rounds.empty() ? custom_.course : c.rounds.back().course, c.rounds.empty() ? custom_.laps : c.rounds.back().laps, -1});
            save_champ(app);
            champ_note_ = "Round " + std::to_string(c.rounds.size()) + " added: {Cross} on it to choose its course";
            picker_sound(app, "ok");
            return;
        case ChItem::Restart:
            twice([&] {
                c.restart();
                save_champ(app);
                champ_note_ = "Restarted: every entrant on 0 points";
                picker_sound(app, "ok");
            });
            return;
        case ChItem::Delete:
            twice([&] {
                const std::string section = champ_section();
                std::erase_if(app.config().sections(), [&](const IniDocument::Section& s) { return s.name == section; });
                app.save_config();
                LOG_INFO("Quick race: deleted championship %s", section.c_str());
                champ_at_ = -1;
                read_custom(app.config(), kCustomSection);
                custom_defaults(app);
                page_ = Page::Events;
                refresh_list(app, "");
                picker_sound(app, "ok");
                if (from_home_) app.pop(); // (as go_back: to the home menu, not to the old race list)
            });
            return;
        case ChItem::Start:
            if (cross) start_champ_round(app);
            return;
        }
    }

    void update_champ(App& app) {
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) {
            go_back(app);
            return;
        }
        if (const int d = int(m.pressed(PadButton::R1)) - int(m.pressed(PadButton::L1))) { // the standings
            const int was = stand_top_;
            stand_top_ = std::max(0, stand_top_ + d * stand_page_); // (its end: as it is drawn)
            if (stand_top_ != was) picker_sound(app, "cursor");
        }
        const int n = int(champ_items().size());
        if (int v = m.vertical()) {
            champ_sel_ = (champ_sel_ + v + n) % n;
            delete_armed_ = false;
            picker_sound(app, "cursor");
        }
        if (m.pressed(PadButton::Start)) {
            start_champ_round(app);
            return;
        }
        if (int h = m.horizontal(); h || m.pressed(PadButton::Cross)) champ_action(app, champ_sel_, h, m.pressed(PadButton::Cross));
    }

    std::string round_text(const game::ChampRound& r) const {
        std::string s = course_name(r.course) + ", " + std::to_string(r.laps) + (r.laps == 1 ? " lap" : " laps");
        if (r.tod >= 0 && !own_time(r.course)) s += ", " + std::string(race::TimeOfDay::time_name(r.tod));
        return s;
    }

    void render_champ(App& app, Ui& ui) {
        using namespace sport;
        refresh_grid_order(app);
        const game::QuickChampionship& c = champ();
        SDL_Renderer* r = ui.renderer();
        const View& v = sv_;
        const float dt = std::min(frame_dt_, 1.0f / 20);
        sport_page_back(app, ui);
        const Color kGlass{18, 14, 15, 196}, white{255, 255, 255};
        follow_round();
        const std::vector<ChampItem> items = champ_items();
        const int sel = std::clamp(champ_sel_, 0, int(items.size()) - 1);
        const ChampItem& at = items[size_t(sel)];
        const std::vector<std::string> cls = entrant_classes();
        const int cars = grid_.shown() + 1;

        std::string sum = c.finished() ? "Finished" : "Round " + std::to_string(c.done() + 1) + " of " + std::to_string(c.rounds.size());
        sum += " \xc2\xb7 " + std::to_string(cars) + " cars \xc2\xb7 points to the top 15";
        if (!cls.empty()) sum += " in each class";
        heading(ui, v, upper(c.name), sum, 1);

        // --- your car, the series ---
        sport_car_card(app, ui, {44, kColTop, col_a_w(), 150}, false, cars_[size_t(custom_.car)], custom_.paint, custom_.manual, false, -1);
        for (size_t i = 0; i < items.size(); ++i) {
            const ChampItem& it = items[i];
            const bool on = int(i) == sel;
            const float X = v.x(it.d.x), Y = v.y(it.d.y), W = v.s(it.d.w), H = v.s(it.d.h);
            if (it.kind == ChItem::Series) {
                ui.fill(X, Y, W, H, kGlass);
                if (on) ui.fill(X, Y, W, v.s(2), kRed);
                ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), Y + v.s(30), "THE SERIES", kFaint);
                const std::string go = c.started() ? "FIXED ONCE STARTED" : Ui::expand_prompts("{Cross}") + " SERIES SETTINGS \xe2\x80\xba";
                const float gw = ui_font::width(FontFace::Wide, v.s(11), go);
                ui.text_face(FontFace::Wide, v.s(11), X + W - gw - v.s(22), Y + v.s(30), go, on ? white : kFaint);
                const std::pair<const char*, std::string> lines[] = {
                    {"Field", std::to_string(grid_.shown()) + " opponents \xc2\xb7 " + row_value({CRow::Grid, OpponentGrid::kSkillRow, {}})},
                    {"Classes", cls.empty() ? std::string("One class") : classes_summary()},
                    {"Weekend", weekend_summary()},
                    {"Tyres", tires_summary()},
                    {"Balance (BoP)", custom_.bop ? "On" : "Off"},
                };
                float ly = Y + v.s(52);
                for (size_t k = 0; k < std::size(lines); ++k, ly += v.s(38)) {
                    ui.text_face(FontFace::Body, v.s(16), X + v.s(22), ly + v.s(25), lines[k].first, kDim);
                    std::string val = lines[k].second;
                    while (val.size() > 4 && ui_font::width(FontFace::Body, v.s(16), val) > W - v.s(170)) val.pop_back();
                    const float vw = ui_font::width(FontFace::Body, v.s(16), val);
                    ui.text_face(FontFace::Body, v.s(16), X + W - v.s(22) - vw, ly + v.s(25), val, kInk);
                    if (k + 1 < std::size(lines)) ui.fill(X + v.s(22), ly + v.s(37), W - v.s(44), v.s(1), kLine);
                }
                hits_.add(it.r, kHitRow, int(i));
            } else if (it.kind == ChItem::Restart || it.kind == ChItem::Delete) {
                ui.fill(X, Y, W, H, on ? Color{220, 58, 18, 230} : kGlass);
                std::string name = it.kind == ChItem::Restart ? "RESTART" : "DELETE";
                if (on && delete_armed_) name = "PRESS AGAIN";
                Style ns;
                ns.em = v.s(24), ns.color = on ? white : kCream;
                label(ui, X + W / 2 - text_w(ns, name) / 2, Y + H / 2 + v.s(9), name, ns);
                hits_.add(it.r, kHitButton, int(i));
            }
        }

        // --- the rounds ---
        {
            const float bx = col_b_x(), bw = col_c_x() - 28 - bx;
            ui.fill(v.x(bx), v.y(kColTop), v.s(bw), v.y(col_bottom()) - v.y(kColTop), kGlass);
            ui.fill(v.x(bx), v.y(kColTop), v.s(bw), v.s(kGridHead), Color{0, 0, 0, 64});
            ui.text_face(FontFace::Wide, v.s(11), v.x(bx + 22), v.y(kColTop + kGridHead - 9), "ROUNDS \xc2\xb7 " + std::to_string(c.rounds.size()), kFaint);
            const float fw = ui_font::width(FontFace::Wide, v.s(11), "YOUR FINISH");
            ui.text_face(FontFace::Wide, v.s(11), v.x(bx + bw - 22) - fw, v.y(kColTop + kGridHead - 9), "YOUR FINISH", kFaint);
            const SDL_Rect clip{int(v.x(bx)), int(v.y(rounds_top())), int(std::ceil(v.s(bw))), int(std::ceil(v.y(rounds_bottom()) - v.y(rounds_top())))};
            SDL_SetRenderClipRect(r, &clip);
            if (at.kind == ChItem::Round || at.kind == ChItem::Add) {
                const UiRect& d = at.d;
                if (sel != ch_cur_sel_) ch_cur_.to(d.x + 6, d.y + 3, d.w - 12, d.h - 6, 0, u32(sel * 2654435761u), ch_cur_sel_ >= 0), ch_cur_sel_ = sel;
                else ch_cur_.x.to = d.x + 6, ch_cur_.y.to = d.y + 3, ch_cur_.w.to = d.w - 12, ch_cur_.h.to = d.h - 6;
                ch_cur_.step(dt);
                ch_cur_.draw(r, v, 1);
            } else {
                ch_cur_sel_ = -1, ch_cur_.placed = false;
            }
            for (size_t i = 0; i < items.size(); ++i) {
                const ChampItem& it = items[i];
                if (it.kind != ChItem::Round && it.kind != ChItem::Add) continue;
                if (it.d.y + it.d.h < rounds_top() || it.d.y > rounds_bottom()) continue;
                const bool on = int(i) == sel;
                const float X = v.x(it.d.x), Y = v.y(it.d.y), W = v.s(it.d.w), H = v.s(it.d.h);
                if (it.kind == ChItem::Add) {
                    Style ns;
                    ns.em = v.s(24), ns.color = on ? white : kRedHi;
                    label(ui, X + v.s(22), Y + v.s(37), "+ Add a round", ns);
                    hits_.add(it.r, kHitRow, int(i));
                    continue;
                }
                const int k = it.round;
                const bool done = k < c.done(), next = k == c.done() && !c.finished();
                const game::ChampRound& rd = c.rounds[size_t(k)];
                ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
                Style rs;
                rs.em = v.s(30), rs.color = on ? white : next ? kRedHi : kFaint;
                label(ui, X + v.s(16), Y + v.s(46), "R" + std::to_string(k + 1), rs);
                const SDL_FRect pic{X + v.s(76), Y + v.s(8), v.s(96), v.s(54)};
                if (!art_.course_still(app, rd.course, pic, true, done && !on ? 0.45f : 0.9f)) ui.fill(pic.x, pic.y, pic.w, pic.h, Color{0, 0, 0, 90});
                Style ns;
                ns.em = v.s(23), ns.color = on ? white : done ? kDim : kCream;
                const float nx = X + v.s(188);
                std::string name = course_name(rd.course);
                while (name.size() > 4 && text_w(ns, name) > W - v.s(188 + 150)) name.pop_back();
                label(ui, nx, Y + v.s(32), name, ns);
                if (next) { // the NEXT tag after the name
                    const float tx = nx + text_w(ns, name) + v.s(10), tw = ui_font::width(FontFace::Wide, v.s(10), "NEXT") + v.s(12);
                    ui.fill(tx, Y + v.s(15), tw, v.s(18), on ? white : kRed);
                    ui.text_face(FontFace::Wide, v.s(10), tx + v.s(6), Y + v.s(29), "NEXT", on ? kRed : white);
                }
                std::string meta = std::to_string(rd.laps) + (rd.laps == 1 ? " LAP" : " LAPS");
                if (const int t = rd.tod < 0 ? custom_.tod : rd.tod; t != 0 && !own_time(rd.course)) meta += " \xc2\xb7 " + upper(race::TimeOfDay::time_name(t));
                if (on && !done) {
                    const std::string a = "\xe2\x80\xb9  " + meta + "  \xe2\x80\xba";
                    ui.text_face(FontFace::Wide, v.s(10), nx, Y + v.s(54), a, white);
                    const float aw = ui_font::width(FontFace::Wide, v.s(10), a);
                    hits_.add({nx - v.s(16), Y + v.s(38), v.s(40), v.s(26)}, kHitLeft, int(i));
                    hits_.add({nx + aw - v.s(24), Y + v.s(38), v.s(40), v.s(26)}, kHitRight, int(i));
                } else {
                    ui.text_face(FontFace::Wide, v.s(10), nx, Y + v.s(54), meta, on ? white : kDim);
                }
                if (done) {
                    const game::ChampResult& x = c.results[size_t(k)];
                    const std::string res = x.player_place ? OpponentGrid::ordinal(x.player_place) : std::string("Retired");
                    Style ps;
                    ps.face = FontFace::Title, ps.em = v.s(24), ps.color = on ? white : x.player_place == 1 ? kAmber : kInk;
                    label(ui, X + W - v.s(22) - text_w(ps, res), Y + v.s(44), res, ps);
                }
                hits_.add(it.r, kHitRow, int(i));
            }
            SDL_SetRenderClipRect(r, nullptr);
            const float content = float(c.rounds.size()) * kRoundH + (int(c.rounds.size()) < game::kChampMaxRounds ? kAddH : 0);
            if (const float view = rounds_bottom() - rounds_top(); content > view) { // a thin scrollbar
                const float th = view * view / content, ty = rounds_top() + (view - th) * champ_scroll_ / (content - view);
                ui.fill(v.x(bx + bw - 6), v.y(ty), v.s(3), v.s(th), Color{255, 255, 255, 70});
            }
            // The focused item's help, or the page's last message.
            const std::string hint = !champ_note_.empty()          ? champ_note_
                                   : at.kind == ChItem::Series  ? "{Cross} your car, the opponents, the classes, the weekend"
                                   : at.kind == ChItem::Round   ? (at.round < c.done() ? "Raced: where you finished"
                                                                                       : "{Left}{Right} laps    {Cross} the round's course, laps and time of day")
                                   : at.kind == ChItem::Add     ? "{Cross} one more round (12 at most)"
                                   : at.kind == ChItem::Restart ? "Every entrant back to 0 points, from round 1 (press twice)"
                                   : at.kind == ChItem::Delete  ? "Deletes this championship (press twice)"
                                                                : c.finished() ? "The championship is over: Restart to race it again, or add a round"
                                   : c.rounds.size() < 2 ? "Add a second round first: a championship has 2 at least"
                                                                                : "Race the next round";
            const float hy = v.y(col_bottom()) - v.s(44);
            ui.fill(v.x(bx), hy, v.s(bw), v.s(44), Color{0, 0, 0, 77});
            ui.text_face(FontFace::Body, v.s(17), v.x(bx + 22), hy + v.s(28), Ui::expand_prompts(hint), champ_note_.empty() ? kDim : kAmber);
        }

        // --- the standings ---
        {
            const float cx = col_c_x(), cw = col_c_w(), top = kColTop, bottom = lineup_bottom();
            ui.fill(v.x(cx), v.y(top), v.s(cw), v.y(bottom) - v.y(top), kGlass);
            ui.fill(v.x(cx), v.y(top), v.s(cw), v.s(kGridHead), Color{0, 0, 0, 64});
            const std::string gh = c.started() ? "STANDINGS AFTER ROUND " + std::to_string(c.done()) : "STANDINGS";
            ui.text_face(FontFace::Wide, v.s(11), v.x(cx + 22), v.y(top + kGridHead - 9), gh, kFaint);
            const float pw = ui_font::width(FontFace::Wide, v.s(11), "POINTS");
            ui.text_face(FontFace::Wide, v.s(11), v.x(cx + cw - 22) - pw, v.y(top + kGridHead - 9), "POINTS", kFaint);
            const std::vector<StandRow> rows = stand_rows(cls);
            constexpr float kFoot = 38;
            const float list = top + kGridHead, room = bottom - list - kFoot;
            auto high = [](const StandRow& w) { return w.entrant < 0 ? kStandHead : kStandRow; };
            // The rows from `from` on that fit into `space`: one past the last.
            auto fit_from = [&](int from, float space) {
                int i = from;
                for (; i < int(rows.size()) && space >= high(rows[size_t(i)]); ++i) space -= high(rows[size_t(i)]);
                return i;
            };
            const int count = int(rows.size()), me = int(std::find_if(rows.begin(), rows.end(), [](const StandRow& w) { return w.entrant == 0; }) - rows.begin());
            const bool scrolls = fit_from(0, room) < count;
            // Scrolled to its end, room is kept for the player's row (below the others while it is out of sight).
            int last_top = 0;
            if (scrolls)
                while (last_top < count - 1 && fit_from(last_top, room - kStandRow) < count) ++last_top;
            if (std::exchange(stand_for_, champ_at_) != champ_at_) stand_top_ = 0;
            stand_top_ = std::clamp(stand_top_, 0, last_top);
            int end = fit_from(stand_top_, room);
            const bool pinned = me < count && (me < stand_top_ || me >= end);
            if (pinned) end = fit_from(stand_top_, room - kStandRow);
            stand_page_ = std::max(1, end - stand_top_ - 1);
            float y = list;
            int first_place = 0, last_place = 0; // (the entrants in sight, counted through the classes)
            for (int i = 0; i < end; ++i)
                if (rows[size_t(i)].entrant >= 0) ++last_place, first_place += i < stand_top_;
            for (int i = stand_top_; i < end + (pinned ? 1 : 0); ++i) {
                const StandRow& row = rows[size_t(i < end ? i : me)];
                if (i == end) { // the player's own, out of sight above or below
                    y = bottom - kFoot - kStandRow;
                    ui.fill(v.x(cx), v.y(y) - v.s(2), v.s(cw), v.s(2), kRedHi);
                }
                if (row.entrant < 0) {
                    ui.fill(v.x(cx), v.y(y), v.s(cw), v.s(kStandHead), Color{0, 0, 0, 46});
                    ui.text_face(FontFace::Wide, v.s(11), v.x(cx + 22), v.y(y + 20), upper(short_class_name(row.cls)) + (row.mine ? " \xc2\xb7 YOUR CLASS" : ""), kRedHi);
                    y += kStandHead;
                    continue;
                }
                {
                    constexpr float kRow = kStandRow;
                    const int e = row.entrant, pos = row.place, lead = row.lead;
                    const bool mine = e == 0;
                    const float X = v.x(cx), Y = v.y(y), W = v.s(cw), H = v.s(kRow);
                    if (mine) quad(r, X, Y, W, H, Color{220, 58, 18, 90}, Color{220, 58, 18, 12}, Color{220, 58, 18, 12}, Color{220, 58, 18, 90});
                    ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
                    Style ps;
                    ps.face = FontFace::Title, ps.em = v.s(24), ps.color = mine ? white : kAmber;
                    label(ui, X + v.s(50) - text_w(ps, std::to_string(pos)), Y + v.s(38), std::to_string(pos), ps);
                    const PickerCar* pc = mine ? &cars_[size_t(custom_.car)]
                                        : grid_.car(e - 1).car >= 0 && size_t(grid_.car(e - 1).car) < cars_.size() ? &cars_[size_t(grid_.car(e - 1).car)]
                                                                                                                 : nullptr;
                    if (pc) art_.car_icon(app, car_icon_name(*pc), SDL_FRect{X + v.s(62), Y + v.s(4), v.s(100), v.s(50)});
                    Style ns;
                    ns.em = v.s(21), ns.color = mine ? white : kCream;
                    std::string name = pc ? pc->name : entrant_name(e);
                    while (name.size() > 4 && text_w(ns, name) > W - v.s(176 + 170)) name.pop_back();
                    label(ui, X + v.s(176), Y + v.s(37), name, ns);
                    if (mine) {
                        const float nx = X + v.s(176) + text_w(ns, name) + v.s(10), yw = ui_font::width(FontFace::Wide, v.s(10), "YOU") + v.s(12);
                        ui.fill(nx, Y + v.s(20), yw, v.s(18), white);
                        ui.text_face(FontFace::Wide, v.s(10), nx + v.s(6), Y + v.s(34), "YOU", kRed);
                    }
                    const int pts = c.points_of(e);
                    if (pts < lead) {
                        const std::string gap = "-" + std::to_string(lead - pts);
                        const float gw = ui_font::width(FontFace::Wide, v.s(11), gap);
                        ui.text_face(FontFace::Wide, v.s(11), X + W - v.s(96) - gw, Y + v.s(35), gap, mine ? white : kDim);
                    }
                    Style ts;
                    ts.face = FontFace::Title, ts.em = v.s(24), ts.color = mine ? white : kInk;
                    label(ui, X + W - v.s(22) - text_w(ts, std::to_string(pts)), Y + v.s(38), std::to_string(pts), ts);
                    y += kRow;
                }
            }
            const std::string scale = "25-20-16-13-11-10-9-8-7-6-5-4-3-2-1";
            if (!scrolls) ui.text_face(FontFace::Wide, v.s(10), v.x(cx + 22), v.y(bottom - 14), scale, kFaint);
            else {
                const int all = int(std::count_if(rows.begin(), rows.end(), [](const StandRow& w) { return w.entrant >= 0; }));
                ui.text_face(FontFace::Wide, v.s(11), v.x(cx + 22), v.y(bottom - 13),
                             Ui::expand_prompts(std::to_string(first_place + 1) + "\xe2\x80\x93" + std::to_string(last_place) + " OF " +
                                                std::to_string(all) + "    {L1}{R1} SCROLL"), kDim);
                const float th = room * float(end - stand_top_) / float(count);
                ui.fill(v.x(cx + cw - 5), v.y(list), v.s(5), v.s(room), Color{255, 255, 255, 26});
                ui.fill(v.x(cx + cw - 5), v.y(list + (room - th) * float(stand_top_) / float(std::max(1, last_top))), v.s(5), v.s(th), kCream);
            }
        }

        // --- Start ---
        {
            const int i = int(items.size()) - 1;
            std::string steps;
            if (!c.finished()) {
                const game::ChampRound& rd = c.rounds[size_t(c.done())];
                steps = upper(course_name(rd.course));
                if (steps.size() > 22) steps = steps.substr(0, 22);
                steps += " \xc2\xb7 " + std::to_string(rd.laps) + (rd.laps == 1 ? " LAP" : " LAPS");
            }
            sport_start_button(ui, items.back().d, sel == i, c.finished() ? "FINISHED" : "START ROUND " + std::to_string(c.done() + 1), steps, i);
        }
        ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + sy_),
                     Ui::expand_prompts(std::string("{Cross} Choose    {Triangle} Back") + (c.finished() ? "" : "    {Start} Start round")), Color{214, 210, 206});
    }

    // The standings' rows: every entrant, class by class in multiclass (each class under its name).
    struct StandRow {
        int entrant = -1; // -1: a class's name
        int place = 0, lead = 0;
        std::string cls;
        bool mine = false; // (a class: the player's)
    };
    static constexpr float kStandHead = 30, kStandRow = 58; // (design units)
    int stand_top_ = 0, stand_page_ = 1;                    // the first row shown; the rows a press of L1 / R1 moves by
    int stand_for_ = -1;                                    // the championship these are for
    bool stand_drag_ = false;
    int stand_drag_top_ = 0;
    std::vector<StandRow> stand_rows(const std::vector<std::string>& cls) const {
        const game::QuickChampionship& c = champ();
        const std::vector<int> entrants = champ_entrants();
        std::vector<StandRow> rows;
        for (const std::string& k : cls.empty() ? std::vector<std::string>{""} : chosen_classes()) {
            std::vector<int> order;
            for (int e : c.standings(OpponentGrid::kMaxCars + 1, cls, k))
                if (std::find(entrants.begin(), entrants.end(), e) != entrants.end()) order.push_back(e);
            if (order.empty()) continue;
            if (!cls.empty()) rows.push_back({-1, 0, 0, k, std::find(order.begin(), order.end(), 0) != order.end()});
            for (size_t i = 0; i < order.size(); ++i) rows.push_back({order[i], int(i) + 1, c.points_of(order.front()), k, order[i] == 0});
        }
        return rows;
    }
    // A drag or the wheel over the standings scrolls them (clamped as they are drawn).
    void scroll_standings(const PointerInput::Action& a) {
        using K = PointerInput::Action::Kind;
        const float k = sv_.k > 0 ? sv_.k : 1;
        if (a.kind == K::DragEnd) {
            stand_drag_ = false;
        } else if (a.kind == K::Drag && a.sx / k >= col_c_x() && a.sy / k < lineup_bottom()) {
            if (!stand_drag_) stand_drag_ = true, stand_drag_top_ = stand_top_;
            stand_top_ = stand_drag_top_ - int(std::lround((a.y - a.sy) / k / kStandRow));
        } else if (a.kind == K::Wheel && a.x / k >= col_c_x()) {
            stand_top_ -= int(std::lround(a.wheel * 3));
        }
    }

    // Behind a Sport page: the home scene (or a dark backdrop of its own), dimmed.
    void sport_page_back(App& app, Ui& ui) {
        using namespace sport;
        const View& v = sv_;
        if (!draw_backdrop(app, ui, frame_dt_, sport::g_tab))
            quad(ui.renderer(), 0, 0, ui.width(), ui.height(), Color{34, 22, 20}, Color{22, 18, 20}, Color{10, 8, 9}, Color{16, 10, 9});
        ui.fill(0, v.y(100), ui.width(), ui.height() - v.y(100), Color{0, 0, 0, 60});
    }

    // A championship on the list's panel: its first round's course, the rounds and the leader.
    void render_champ_info(App& app, Ui& ui, int c) {
        const float x = 330, w = 302;
        if (c == 0) {
            ui.text(x, 162, "New championship", colors::kAccent);
            for (float y = 178; const std::string& l : Ui::wrap("A series of races with one field and points to the top 15 ("
                                                                "per class in multiclass). It starts from your last custom race.", w))
                ui.text(x, y, l, colors::kText), y += 11;
            return;
        }
        const game::QuickChampionship& ch = champs_[size_t(c - 1)].c;
        if (!ch.rounds.empty()) course_art(app, ui, ch.rounds[size_t(std::min(ch.done(), int(ch.rounds.size()) - 1))].course, SDL_FRect{x, 28, w, 128});
        float y = 162;
        ui.text(x, y, Ui::clip(ch.name, w), colors::kAccent);
        y += 14;
        for (size_t i = 0; i < ch.rounds.size() && y < 300; ++i, y += 11) {
            const bool done = int(i) < ch.done();
            ui.text(x, y, "R" + std::to_string(i + 1), done ? colors::kDim : colors::kText);
            ui.text(x + 26, y, Ui::clip(round_text(ch.rounds[i]), w - 80), done ? colors::kDim : colors::kText);
            if (done) {
                const int p = ch.results[i].player_place;
                ui.text(x + w - 48, y, p ? OpponentGrid::ordinal(p) : std::string("Ret"), p == 1 ? colors::kGood : colors::kText);
            }
        }
        ui.text(x, y + 4, "Your points: " + std::to_string(ch.points_of(0)), colors::kGood);
    }

    // A round's page: its course, laps and time of day, and Remove.
    static constexpr int kRoundRows = 4;
    void champ_round_action(App& app, int i, int h, bool cross) {
        game::QuickChampionship& c = champ();
        game::ChampRound& r = c.rounds[size_t(champ_round_)];
        const int d = h < 0 ? -1 : 1;
        switch (i) {
        case 0: {
            auto it = std::find_if(courses_.begin(), courses_.end(), [&](const PickerCourse& p) { return p.label == r.course; });
            const int n = int(courses_.size()), at = it == courses_.end() ? 0 : int(it - courses_.begin());
            if (cross) {
                course_picker_.set_labels(c.name + ": round " + std::to_string(champ_round_ + 1), "{Triangle}: back");
                course_picker_.set_sport(true, c.name + " \xe2\x80\xba Round " + std::to_string(champ_round_ + 1));
                course_picker_.open(courses_, at, [this](const std::string& l) { return course_length(l); });
                champ_pick_ = true;
                page_ = Page::Courses;
                picker_sound(app, "ok");
                return;
            }
            if (!h) return;
            r.course = courses_[size_t((at + d + n) % n)].label;
            break;
        }
        case 1:
            if (!h) return;
            r.laps = (r.laps - 1 + d + kMaxLaps) % kMaxLaps + 1;
            break;
        case 2: {
            if (!h) return;
            if (own_time(r.course)) return picker_sound(app, "disable");
            const int n = race::TimeOfDay::kTimes + 1; // (-1: the series')
            r.tod = (r.tod + 1 + d + n) % n - 1;
            break;
        }
        default: // Remove (twice)
            if (!cross) return;
            if (c.rounds.size() < 2) {
                champ_note_ = "A championship keeps one round at least";
                picker_sound(app, "cancel");
                return;
            }
            if (!std::exchange(delete_armed_, !delete_armed_)) {
                picker_sound(app, "cursor");
                return;
            }
            c.rounds.erase(c.rounds.begin() + champ_round_);
            save_champ(app);
            champ_note_ = "Round " + std::to_string(champ_round_ + 1) + " removed";
            page_ = Page::Champ;
            champ_sel_ = std::min(champ_sel_, int(champ_items().size()) - 1);
            picker_sound(app, "ok");
            return;
        }
        save_champ(app);
        picker_sound(app, "cursor");
    }

    void update_champ_round(App& app) {
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) {
            go_back(app);
            return;
        }
        if (int v = m.vertical()) {
            champ_round_sel_ = (champ_round_sel_ + v + kRoundRows) % kRoundRows;
            delete_armed_ = false;
            picker_sound(app, "cursor");
        }
        if (int h = m.horizontal(); h || m.pressed(PadButton::Cross)) champ_round_action(app, champ_round_sel_, h, m.pressed(PadButton::Cross));
    }

    void render_champ_round(App& app, Ui& ui) {
        using namespace sport;
        const game::QuickChampionship& c = champ();
        const game::ChampRound& rd = c.rounds[size_t(champ_round_)];
        SDL_Renderer* r = ui.renderer();
        const View& v = sv_;
        const float dt = std::min(frame_dt_, 1.0f / 20);
        sport_page_back(app, ui);
        const Color kGlass{18, 14, 15, 196}, white{255, 255, 255};
        const int sel = std::clamp(champ_round_sel_, 0, kRoundRows - 1);
        const bool own = own_time(rd.course);
        const std::string tod = own ? std::string(kFixedTime)
                              : rd.tod >= 0 ? std::string(race::TimeOfDay::time_name(rd.tod))
                              : custom_.tod == 0 ? std::string("The series' (the course's own)")
                                                 : "The series' (" + std::string(race::TimeOfDay::time_name(custom_.tod)) + ")";
        const int tod_at = own ? 0 : rd.tod >= 0 ? rd.tod : custom_.tod;
        heading(ui, v, "ROUND " + std::to_string(champ_round_ + 1),
                c.name + " \xc2\xb7 " + course_name(rd.course) + " \xc2\xb7 " + std::to_string(rd.laps) + (rd.laps == 1 ? " lap" : " laps"), 1);
        sport_course_card(app, ui, {44, kColTop, col_a_w(), 300}, sel == 0, rd.course,
                          tod_at ? std::string(race::TimeOfDay::time_name(tod_at)) : std::string(), 0);
        // The round's settings.
        const float bx = col_b_x(), bw = col_c_x() - 28 - bx;
        const float H0 = kSecH + 3 * kSetH;
        ui.fill(v.x(bx), v.y(kColTop), v.s(bw), v.s(H0 + 44), kGlass);
        ui.fill(v.x(bx), v.y(kColTop), v.s(bw), v.s(kSecH), Color{0, 0, 0, 64});
        ui.text_face(FontFace::Wide, v.s(11), v.x(bx + 22), v.y(kColTop + kSecH - 9), "THE ROUND", kFaint);
        if (sel >= 1) {
            const UiRect d{bx, kColTop + kSecH + float(sel - 1) * kSetH, bw, kSetH};
            if (sel != ch_cur_sel_) ch_cur_.to(d.x + 6, d.y + 3, d.w - 12, d.h - 6, 0, u32(sel * 2654435761u), ch_cur_sel_ >= 0), ch_cur_sel_ = sel;
            ch_cur_.step(dt);
            ch_cur_.draw(r, v, 1);
        } else {
            ch_cur_sel_ = -1, ch_cur_.placed = false;
        }
        static const char* const kNames[] = {"Laps", "Time of day", "Remove this round"};
        for (int i = 1; i < kRoundRows; ++i) {
            const UiRect d{bx, kColTop + kSecH + float(i - 1) * kSetH, bw, kSetH};
            const bool on = i == sel;
            const float X = v.x(d.x), Y = v.y(d.y), W = v.s(d.w), H = v.s(d.h);
            ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
            Style ns;
            ns.em = v.s(24), ns.color = i == 2 && own ? on ? kFixedOn : kFaint : on ? white : i == 3 && c.rounds.size() < 2 ? kFaint : kCream, ns.scale = on ? 1.12f : 1;
            label(ui, X + v.s(22), Y + v.s(31), i == 3 && on && delete_armed_ ? "Press again to remove" : kNames[i - 1], ns);
            const std::string val = i == 1 ? std::to_string(rd.laps) : i == 2 ? tod : "";
            const float vw = v.s(250), vx = X + std::min(W - v.s(270), v.s(420));
            const float tw = ui_font::width(FontFace::Body, v.s(19), val);
            ui.text_face(FontFace::Body, v.s(19), vx + vw / 2 - tw / 2, Y + v.s(29), val, i == 2 && own ? on ? kFixedOn : kFaint : on ? white : kInk);
            if (on && i < 3 && !(i == 2 && own)) {
                ui.text_face(FontFace::Body, v.s(22), vx, Y + v.s(30), "\xe2\x80\xb9", white);
                ui.text_face(FontFace::Body, v.s(22), vx + vw - v.s(10), Y + v.s(30), "\xe2\x80\xba", white);
                hits_.add({vx - v.s(10), Y, v.s(44), H}, kHitLeft, i);
                hits_.add({vx + vw - v.s(34), Y, v.s(44), H}, kHitRight, i);
            }
            hits_.add(to_ui(d), i == 3 ? kHitButton : kHitRow, i);
        }
        const std::string hint = !champ_note_.empty() ? champ_note_
                               : sel == 0             ? "{Cross} choose from every course    {Left}{Right} the next"
                               : sel == 2 && own ? kFixedTimeHint
                               : sel == 3             ? "Takes the round out of the series (press twice)"
                                                      : "{Left}{Right} change";
        const float hy = v.y(kColTop + H0);
        ui.fill(v.x(bx), hy, v.s(bw), v.s(44), Color{0, 0, 0, 77});
        ui.text_face(FontFace::Body, v.s(17), v.x(bx + 22), hy + v.s(28), Ui::expand_prompts(hint), champ_note_.empty() ? kDim : kAmber);
        // The round in the series.
        {
            const float cx = col_c_x(), cw = col_c_w();
            const float X = v.x(cx), Y = v.y(kColTop), W = v.s(cw);
            ui.fill(X, Y, W, v.s(170), kGlass);
            ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), Y + v.s(34),
                         "ROUND " + std::to_string(champ_round_ + 1) + " OF " + std::to_string(c.rounds.size()), kFaint);
            Style ts;
            ts.em = v.s(36), ts.color = kCream;
            std::string t = course_name(rd.course) + " \xc2\xb7 " + std::to_string(rd.laps) + (rd.laps == 1 ? " lap" : " laps");
            while (t.size() > 4 && text_w(ts, t) > W - v.s(44)) t.pop_back();
            label(ui, X + v.s(22), Y + v.s(86), t, ts);
            const std::string note = std::to_string(grid_.shown() + 1) + " cars \xc2\xb7 points 25-20-16-13-11 \xe2\x80\xa6 to the top 15" +
                                     (entrant_classes().empty() ? "" : ", in each class");
            ui.text_face(FontFace::Body, v.s(16), X + v.s(22), Y + v.s(128), note, kDim);
        }
        ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + sy_),
                     Ui::expand_prompts("{Cross} Choose    {Left}{Right} Change    {Triangle} Back to the championship"), Color{214, 210, 206});
    }

    // --- the Weekend page (Race Edition): practice and qualifying before the race (screen_race_weekend.cpp) --------------

    // (the weekend's practice session was removed 2026-12-20, the user's call: qualifying, then the race)
    static constexpr int kQualifyingMinutes[] = {-1, 0, 5, 10, 15, 20, 30}; // (-1 off, 0 untimed)
    static constexpr int kWeekendRows = 1;
    std::string weekend_summary() const {
        if (dirt_course(custom_.course)) return "Race only (dirt)";
        if (!custom_.qualifying) return "Race only";
        return (custom_.qualifying_minutes ? "Q " + std::to_string(custom_.qualifying_minutes) + "'" : std::string("Q")) + " + Race";
    }
    std::string weekend_value(int) const {
        if (!custom_.qualifying) return "Off";
        return custom_.qualifying_minutes ? std::to_string(custom_.qualifying_minutes) + " minutes" : "Untimed (GT3's)";
    }
    void weekend_action(App& app, int i, int h, bool cross) {
        if (!h && !cross) return;
        if (dirt_course(custom_.course)) {
            picker_sound(app, "cancel");
            return;
        }
        const int d = h < 0 ? -1 : 1;
        (void)i;
        {
            const int n = int(std::size(kQualifyingMinutes)), cur = custom_.qualifying ? custom_.qualifying_minutes : -1;
            int at = 0;
            for (int k = 0; k < n; ++k)
                if (kQualifyingMinutes[k] == cur) at = k;
            const int v = kQualifyingMinutes[(at + d + n) % n];
            custom_.qualifying = v >= 0, custom_.qualifying_minutes = std::max(v, 0);
        }
        picker_sound(app, "cursor");
        remember(app);
    }
    void update_weekend(App& app) {
        if (sub_common(app)) return;
        const MenuInput& m = app.menu();
        if (int v = m.vertical()) {
            weekend_sel_ = (weekend_sel_ + v + kWeekendRows) % kWeekendRows;
            picker_sound(app, "cursor");
        }
        if (int h = m.horizontal(); h || m.pressed(PadButton::Cross)) weekend_action(app, weekend_sel_, h, m.pressed(PadButton::Cross));
    }
    void render_weekend(App& app, Ui& ui) {
        const bool dirt = dirt_course(custom_.course);
        std::vector<SubRow> rows = {{"Qualifying", dirt ? "Off" : weekend_value(0), dirt}};
        const std::string hint = dirt ? "GT3 has no qualifying on dirt: race only"
                                      : "Sets the grid by best laps. Untimed: as GT3\xe2\x80\x99s QUALIFY, until you leave it";
        weekend_sel_ = 0;
        const UiRect box = render_sub(app, ui, "Weekend", dirt ? "GT3 has no qualifying on dirt: race only" : "The session before the race", rows,
                                      weekend_sel_, hint);
        render_weekend_card(ui, box);
    }

    // --- the Tyres page (ours): tire wear, controlled tires, the wear rate -------------------------------------------------

    static constexpr int kTiresRows = 3;
    static constexpr float kTiresX = 120, kTiresW = 400, kTiresY = 70, kTiresH = 26;
    UiRect tires_row_rect(int i) const { return {kTiresX, kTiresY + float(i) * kTiresH, kTiresW, kTiresH}; }
    bool tires_row_greyed(int i) const {
        return (i == 0 && dirt_course(custom_.course)) || (i >= 1 && !tires_free_choice_allowed());
    }

    void tires_action(App& app, int i, int h, bool cross) {
        if (!h && !cross) return;
        if (tires_row_greyed(i)) {
            picker_sound(app, "cancel");
            return;
        }
        if (i == 0) custom_.tire_wear = !custom_.tire_wear;
        else if (i == 1) custom_.controlled_tires = !custom_.controlled_tires;
        else {
            const int n = race::kWearModes, d = h < 0 ? -1 : 1;
            do custom_.wear_mode = (custom_.wear_mode + d + n) % n;
            while (!wear_mode_offered(custom_.wear_mode));
        }
        picker_sound(app, "cursor");
        remember(app);
    }

    void update_tires(App& app) {
        if (sub_common(app)) return;
        const MenuInput& m = app.menu();
        if (int v = m.vertical()) {
            tires_sel_ = (tires_sel_ + v + kTiresRows) % kTiresRows;
            picker_sound(app, "cursor");
        }
        if (int h = m.horizontal(); h || m.pressed(PadButton::Cross)) tires_action(app, tires_sel_, h, m.pressed(PadButton::Cross));
    }

    std::string tires_hint(int i) const {
        if (i == 0)
            return dirt_course(custom_.course) ? "GT3 races on dirt have no tyre wear"
                 : custom_.tire_wear ? "Tyres wear as in an endurance race: grip falls off, pit to change them"
                                     : "No wear: every car on its arcade tyres (road or racing, as the car is)";
        if (i == 1)
            return !tires_free_choice_allowed() ? "With tyre wear only"
                   : custom_.controlled_tires ? "Every car on its arcade tyres: road or racing, as the car is"
                                              : "Choose your tyres and pit stops with SETTING on the race menu";
        if (!tires_free_choice_allowed()) return "With tyre wear only";
        switch (race::WearMode(custom_.wear_mode)) {
        case race::WearMode::Realistic: return custom_.controlled_tires ? "A set lasts about 175 km: longer than hards, with grip between softs and mediums"
                                                                                 : "Softs last about 50 km, mediums 90 km, hards 140 km";
        case race::WearMode::Proportionate:
            return custom_.controlled_tires ? "One set for the whole race, worn out over its last tenth (races of up to 30 laps)"
                                            : "Softs worn at half the race, mediums at 70%, hards at 90% (races of up to 30 laps)";
        default: return "GT3's own wear rates";
        }
    }

    void render_tires(App& app, Ui& ui) {
        std::vector<SubRow> rows = {
            {"Tyre wear", dirt_course(custom_.course) ? "Off (dirt)" : custom_.tire_wear ? "On" : "Off", tires_row_greyed(0)},
            {"Controlled tyres", custom_.controlled_tires ? "On" : "Off", tires_row_greyed(1)},
            {"Wear rate", race::wear_mode_name(race::WearMode(custom_.wear_mode)), tires_row_greyed(2)}};
        const UiRect box = render_sub(app, ui, "Tyres", "", rows, tires_sel_, tires_hint(tires_sel_));
        render_tires_card(app, ui, box);
    }

    // --- the Tyres, Classes and Weekend pages, in Gran Turismo 3: Sport's look (the mockup approved 2026-12-10) ---------
    // Each over the home menu like the custom race: its settings at the left (the shard on the focused one, its help under
    // them), a picture of what they do at the right.
    struct SubRow {
        std::string name, value;
        bool greyed = false;
        bool you = false; // (the Classes page: the player's group, tagged YOU)
    };
    static constexpr float kSubRowH = 56, kSubHead = 44, kSubHelp = 50;
    float sub_set_w() const { return 720 + sx_ * 0.25f; }

    // The frame; returns the picture's card (design units).
    UiRect render_sub(App& app, Ui& ui, const std::string& page, const std::string& sub, const std::vector<SubRow>& rows, int sel,
                      const std::string& help) {
        using namespace sport;
        SDL_Renderer* r = ui.renderer();
        const View& v = sv_;
        const float dt = std::min(frame_dt_, 1.0f / 20);
        if (!draw_backdrop(app, ui, frame_dt_, sport::g_tab))
            quad(r, 0, 0, ui.width(), ui.height(), Color{34, 22, 20}, Color{22, 18, 20}, Color{10, 8, 9}, Color{16, 10, 9});
        ui.fill(0, v.y(100), ui.width(), ui.height() - v.y(100), Color{0, 0, 0, 60});
        const std::string race = champ_edit_ && champ_at_ >= 0 ? champ().name : saved_name_.empty() ? "Custom race" : saved_name_;
        const std::string sum = race + " \xe2\x80\xba " + page + " \xc2\xb7 " + course_name(custom_.course) + " \xc2\xb7 " +
                                std::to_string(custom_.laps) + (custom_.laps == 1 ? " lap" : " laps") + " \xc2\xb7 " +
                                std::to_string(grid_.shown() + 1) + " cars";
        heading(ui, v, upper(page), sum, 1);

        const float X0 = 44, W0 = sub_set_w(), head = sub.empty() ? 0 : kSubHead;
        const float H0 = head + float(rows.size()) * kSubRowH + kSubHelp;
        ui.fill(v.x(X0), v.y(kColTop), v.s(W0), v.s(H0), Color{18, 14, 15, 196});
        if (!sub.empty()) {
            ui.fill(v.x(X0), v.y(kColTop), v.s(W0), v.s(head), Color{0, 0, 0, 64});
            ui.text_face(FontFace::Body, v.s(17), v.x(X0 + 22), v.y(kColTop + 29), sub, kDim);
        }
        const float top = kColTop + head;
        sel = std::clamp(sel, 0, int(rows.size()) - 1);
        const int key = 1000 + int(page_) * 16 + sel; // (the custom race's rows are below 1000)
        const float ry = top + float(sel) * kSubRowH;
        if (key != cur_sel_) cur_.to(X0 + 6, ry + 3, W0 - 12, kSubRowH - 6, 0, u32(key) * 2654435761u, cur_sel_ >= 1000), cur_sel_ = key;
        cur_.step(dt);
        cur_.draw(r, v, 1);
        for (int i = 0; i < int(rows.size()); ++i) {
            const SubRow& row = rows[size_t(i)];
            const bool on = i == sel;
            const float X = v.x(X0), Y = v.y(top + float(i) * kSubRowH), W = v.s(W0), H = v.s(kSubRowH);
            ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
            Style ns;
            ns.em = v.s(28), ns.scale = on ? 1.12f : 1;
            ns.color = row.greyed ? (on ? Color{255, 255, 255, 150} : kFaint) : on ? Color{255, 255, 255} : kCream;
            label(ui, X + v.s(22), Y + v.s(38), row.name, ns);
            if (row.you) {
                const float nx = X + v.s(22) + text_w(ns, row.name) + v.s(12);
                const float yw = ui_font::width(FontFace::Wide, v.s(10), "YOU") + v.s(12);
                ui.fill(nx, Y + v.s(19), yw, v.s(18), on ? Color{255, 255, 255} : kRed);
                ui.text_face(FontFace::Wide, v.s(10), nx + v.s(6), Y + v.s(33), "YOU", on ? kRed : Color{255, 255, 255});
            }
            const float vw = v.s(300), vx = X + W - v.s(22) - vw;
            const Color vc = row.greyed ? (on ? Color{255, 255, 255, 150} : kFaint) : on ? Color{255, 255, 255} : kInk;
            const float tw = ui_font::width(FontFace::Body, v.s(20), row.value);
            ui.text_face(FontFace::Body, v.s(20), vx + vw / 2 - tw / 2, Y + v.s(36), row.value, vc);
            if (on && !row.greyed) {
                ui.text_face(FontFace::Body, v.s(24), vx, Y + v.s(37), "\xe2\x80\xb9", vc);
                ui.text_face(FontFace::Body, v.s(24), vx + vw - v.s(10), Y + v.s(37), "\xe2\x80\xba", vc);
                hits_.add({vx - v.s(10), Y, v.s(44), H}, kHitLeft, i);
                hits_.add({vx + vw - v.s(34), Y, v.s(44), H}, kHitRight, i);
            }
            hits_.add({X, Y, W, H}, kHitRow, i);
        }
        const float hy = v.y(top + float(rows.size()) * kSubRowH);
        ui.fill(v.x(X0), hy, v.s(W0), v.s(kSubHelp), Color{0, 0, 0, 77});
        ui.text_face(FontFace::Body, v.s(17), v.x(X0 + 22), hy + v.s(31), help, kDim);

        const std::string prompts = std::string("{Cross} Change    {Triangle} Back to ") + (champ_edit_ ? "the championship's race" : "custom race") +
                                    (champ_edit_ ? "    {Start} Done" : "    {Start} Start race");
        ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + sy_), prompts, Color{214, 210, 206});

        const float bx = X0 + W0 + 28;
        const UiRect box{bx, kColTop, 1876 + sx_ - bx, col_bottom() - kColTop};
        ui.fill(v.x(box.x), v.y(box.y), v.s(box.w), v.y(box.bottom()) - v.y(box.y), Color{18, 14, 15, 196});
        return box;
    }
    // A card's small spaced caption, its big title and a line under it (design units); returns the y under them.
    float sub_titles(Ui& ui, const UiRect& b, const std::string& cap, const std::string& big, const std::string& note, bool dim) {
        using namespace sport;
        const View& v = sv_;
        ui.text_face(FontFace::Wide, v.s(11), v.x(b.x + 30), v.y(b.y + 40), upper(cap), kFaint);
        Style bs;
        bs.em = v.s(42), bs.color = dim ? kFaint : kCream;
        if (const float w = text_w(bs, big), room = v.s(b.w - 60); w > room) bs.em *= room / w; // (a long "A vs B vs C vs D")
        label(ui, v.x(b.x + 30), v.y(b.y + 92), big, bs);
        ui.text_face(FontFace::Body, v.s(17), v.x(b.x + 30), v.y(b.y + 124), note, kDim);
        return b.y + 150;
    }
    // `s` cut to `w` with "..." when wider.
    static std::string fit_text(FontFace f, float em, std::string s, float w) {
        if (ui_font::width(f, em, s) <= w) return s;
        while (!s.empty() && ui_font::width(f, em, s + "...") > w) s.pop_back();
        return s + "...";
    }
    // Right-aligned text.
    static void text_right(Ui& ui, FontFace f, float em, float right, float baseline, const std::string& s, Color c) {
        ui.text_face(f, em, right - ui_font::width(f, em, s), baseline, s, c);
    }
    // A filled disc (a ring: `hole` of its radius cut out, in `inner`).
    static void disc(Ui& ui, float cx, float cy, float rad, Color c) { ui.fill_round(cx - rad, cy - rad, 2 * rad, 2 * rad, rad, c); }

    // Tyres: how long each set the cars race on lasts in this race, and the stops that makes.
    void render_tires_card(App& app, Ui& ui, const UiRect& b) {
        using namespace sport;
        const View& v = sv_;
        const bool dirt = dirt_course(custom_.course), on = custom_.tire_wear && !dirt;
        const u32 len = course_length(custom_.course);
        const float lap_m = len > 0 ? float(len) : 4000.0f;
        const int laps = std::max(1, custom_.laps);
        const std::string car = car_key(cars_[size_t(custom_.car)]);
        const race::RaceSpec spec{race::WearMode(custom_.wear_mode), laps, lap_m, custom_.course};
        std::vector<race::TireSet> sets;
        if (!on || custom_.controlled_tires) {
            if (race::TireSet s = race::tire_set(db_, car, 10, spec); s.stage >= 0) sets.push_back(s);
        } else {
            sets = race::race_tire_sets(db_, car, spec);
            std::reverse(sets.begin(), sets.end()); // (the softest first)
        }
        char km[16];
        std::snprintf(km, sizeof km, "%.1f", double(lap_m) / 1000);
        const std::string cap = "How long a set lasts \xc2\xb7 " + std::to_string(laps) + (laps == 1 ? " lap of " : " laps of ") + km + " km";
        const std::string big = dirt ? "No tyre wear on dirt" : !on ? "No tyre wear"
                              : custom_.controlled_tires ? "Every car on its own tyres" : "Your choice of tyres";
        const std::string note = dirt ? "GT3 races on dirt have no tyre wear."
                               : !on ? "The tyres never go off and nobody pits."
                               : custom_.controlled_tires ? "Controlled: every car keeps its arcade tyres (road or racing). The bar is how long they last."
                                                          : "Pick a set and your stops with SETTING on the race menu. The AI picks its own.";
        float y = sub_titles(ui, b, cap, big, note, !on);
        if (sets.empty()) return;

        float span = float(laps);
        for (const race::TireSet& s : sets)
            if (on && s.life_m > 0) span = std::max(span, s.life_m / lap_m);
        span = std::min(span, float(laps) * 3) * 1.08f;
        int tick = 1;
        for (int t : {1, 2, 5, 10, 20, 50, 100})
            if (span / float(t) <= 12) {
                tick = t;
                break;
            }
        const float rowh = std::min(118.0f, (b.bottom() - y - 70) / float(sets.size()));
        const float bar_x = b.x + 30 + 120 + 22, bar_r = b.right() - 30 - 190 - 22, bar_w = bar_r - bar_x;
        const float fade = on ? 1 : 0.35f;
        for (const race::TireSet& s : sets) {
            const Color c = s.stage == 7 ? Color{255, 74, 58} : s.stage == 5 ? Color{244, 194, 28} : s.stage == 3 ? Color{244, 241, 238}
                          : s.stage == 1 ? Color{111, 183, 232} : s.stage == 0 ? Color{170, 170, 166} : kAmber;
            const float cy = y + rowh / 2, rad = std::min(42.0f, rowh / 2 - 8);
            disc(ui, v.x(b.x + 30 + rad), v.y(cy), v.s(rad), with_alpha(Color{42, 37, 35}, fade));
            disc(ui, v.x(b.x + 30 + rad), v.y(cy), v.s(rad * 0.62f), with_alpha(c, fade));
            disc(ui, v.x(b.x + 30 + rad), v.y(cy), v.s(rad * 0.52f), Color{26, 23, 22, 255});
            const std::string code = race::tire_code(db_, car, s.stage);
            Style cs;
            cs.em = v.s(rad * 0.62f), cs.color = with_alpha(c, fade);
            label(ui, v.x(b.x + 30 + rad) - text_w(cs, code) / 2, v.y(cy + rad * 0.22f), code, cs);
            const std::string name = s.stage == 10 ? (code == "AC" ? "Racing (arcade)" : "Road (arcade)") : race::tire_choice_name(s.stage);
            Style ns;
            ns.em = v.s(26), ns.color = with_alpha(kCream, on ? 1 : 0.5f);
            label(ui, v.x(bar_x), v.y(cy - 8), name, ns);
            // The bar: the laps it lasts against the race's (the white line), a mark each `tick` laps.
            const float by = cy + 4, bh = 16;
            ui.fill(v.x(bar_x), v.y(by), v.s(bar_w), v.s(bh), Color{255, 255, 255, 18});
            const float life = s.life_m > 0 ? s.life_m / lap_m : 0;
            const float fill = on ? (s.life_m > 0 ? std::min(1.0f, life / span) : 1.0f) : 1.0f;
            quad(ui.renderer(), v.x(bar_x), v.y(by), v.s(bar_w * fill), v.s(bh), with_alpha(c, on ? 1 : 0.25f), with_alpha(mix(c, Color{0, 0, 0}, 0.45f), on ? 1 : 0.25f),
                 with_alpha(mix(c, Color{0, 0, 0}, 0.45f), on ? 1 : 0.25f), with_alpha(c, on ? 1 : 0.25f));
            for (int t = tick; float(t) < span; t += tick)
                ui.fill(v.x(bar_x + bar_w * float(t) / span), v.y(by - 6), std::max(1.0f, v.s(1)), v.s(bh + 12), Color{255, 255, 255, 70});
            ui.fill(v.x(bar_x + bar_w * float(laps) / span) - v.s(1), v.y(by - 10), v.s(2), v.s(bh + 20), Color{255, 255, 255, u8(on ? 255 : 90)});
            // Its laps and stops.
            const float rx = v.x(b.right() - 30);
            if (!on) {
                text_right(ui, FontFace::Wide, v.s(10), rx, v.y(cy + 4), "NO WEAR", kDim);
            } else if (s.life_m <= 0) {
                text_right(ui, FontFace::Wide, v.s(10), rx, v.y(cy + 4), "NEVER WEARS", kDim);
            } else {
                char n[16];
                std::snprintf(n, sizeof n, "%.1f", double(life));
                Style ls;
                ls.em = v.s(28), ls.color = kAmber;
                const float lw = ui_font::width(FontFace::Wide, v.s(10), " LAPS");
                ui.text_face(FontFace::Wide, v.s(10), rx - lw, v.y(cy - 4), " LAPS", kDim);
                label(ui, rx - lw - text_w(ls, n), v.y(cy - 4), n, ls);
                const int stops = std::max(0, int(std::ceil(float(laps) / life - 1e-4f)) - 1);
                const std::string st = (stops == 0 ? std::string("NO STOP") : std::to_string(stops) + (stops == 1 ? " STOP" : " STOPS")) +
                                       " IN " + std::to_string(laps) + (laps == 1 ? " LAP" : " LAPS");
                text_right(ui, FontFace::Wide, v.s(10), rx, v.y(cy + 20), st, kDim);
            }
            ui.fill(v.x(b.x), v.y(y + rowh) - v.s(1), v.s(b.w), v.s(1), kLine);
            y += rowh;
        }
        // The laps under the bars, and the white line's meaning.
        for (int t = 0; float(t) < span; t += tick) {
            const std::string n = std::to_string(t);
            const float w = ui_font::width(FontFace::Wide, v.s(10), n);
            ui.text_face(FontFace::Wide, v.s(10), v.x(bar_x + bar_w * float(t) / span) - w / 2, v.y(y + 22), n, kFaint);
        }
        ui.text_face(FontFace::Body, v.s(15), v.x(bar_x), v.y(y + 48),
                     "Laps. White line: the race\xe2\x80\x99s end (lap " + std::to_string(laps) + ")", kDim);
    }

    // Classes: the grid split by class (fastest class first), and each class's card.
    void render_classes_card(App& app, Ui& ui, const UiRect& b) {
        using namespace sport;
        const View& v = sv_;
        const std::string mine = my_class();
        const std::string word = group_word();
        if (mine.empty()) {
            sub_titles(ui, b, "The grid by " + word, "One class",
                       "Your car has no race " + word + ", so it races one class: choose another car for a multiclass race.", true);
            return;
        }
        const bool multi = multiclass_on();
        const std::vector<std::string> order = multi ? multiclass_order(app) : std::vector<std::string>{mine};
        std::vector<int> count(order.size(), 0);
        std::vector<const PickerCar*> pic(order.size(), nullptr);
        for (size_t c = 0; c < order.size(); ++c)
            if (order[c] == mine) count[c] = 1, pic[c] = &cars_[size_t(custom_.car)];
        for (int k = 0; k < grid_.shown(); ++k) {
            const auto& g = grid_.car(k);
            const size_t c = multi ? size_t(std::find(order.begin(), order.end(), group_of_label(g.label)) - order.begin()) : 0;
            if (c >= order.size()) continue;
            ++count[c];
            if (!pic[c] && g.car >= 0 && size_t(g.car) < cars_.size()) pic[c] = &cars_[size_t(g.car)];
        }
        const int total = grid_.shown() + 1;
        static const Color kClassCol[4] = {{244, 168, 28}, {255, 86, 38}, {243, 233, 204}, {111, 183, 232}};
        auto col_of = [&](const std::string& id) {
            const auto it = std::find(order.begin(), order.end(), id);
            return it == order.end() ? kFaint : kClassCol[size_t(it - order.begin()) % 4];
        };
        std::string big = "One class";
        if (order.size() > 1) {
            big.clear();
            for (const std::string& g : order) big += (big.empty() ? "" : " vs ") + short_class_name(g);
        }
        const std::string note = order.size() == 1 ? "Multiclass off: the whole field races for one set of positions."
                                 : !custom_.by_theme ? "Each class races for its own positions; Balance (BoP) evens out cars within a class."
                                 : custom_.bop ? "Each theme races for its own positions. A theme mixes classes, so Balance (BoP) brings its cars level."
                                               : "Each theme races for its own positions. Balance is off: a theme's quickest class has the edge.";
        float y = sub_titles(ui, b, "The grid by " + word + " \xc2\xb7 fastest first", big, note, false) + 6;
        // The grid, pole at the left.
        const float sx = b.x + 30, sw = b.w - 60, gap = 4;
        float x = sx;
        for (size_t c = 0; c < order.size(); ++c) {
            const float w = (sw - gap * float(order.size() - 1)) * float(count[c]) / float(std::max(1, total));
            const float X = v.x(x), Y = v.y(y), W = v.s(w), H = v.s(46), k = v.s(8);
            poly(ui.renderer(), {{X + k, Y}, {X + W, Y}, {X + W - k, Y + H}, {X, Y + H}}, col_of(order[c]));
            Style cs;
            cs.em = v.s(20), cs.color = Color{17, 17, 17}, cs.shadow = false;
            const std::string n = std::to_string(count[c]);
            if (w > 30) label(ui, X + W / 2 - text_w(cs, n) / 2, Y + v.s(31), n, cs);
            x += w + gap;
        }
        y += 46 + 20;
        ui.text_face(FontFace::Wide, v.s(10), v.x(sx), v.y(y), "POLE", kFaint);
        text_right(ui, FontFace::Wide, v.s(10), v.x(sx + sw), v.y(y), "BACK OF THE GRID", kFaint);
        y += 22;
        // Each slot's group (or "not in this race"); the focused slot outlined, with what Cross does there.
        static const char* const kGroup[4] = {"1ST", "2ND", "3RD", "4TH"};
        const float rowh = std::min(96.0f, (b.bottom() - y - 8) / 4);
        const std::array<std::string, 4> placed = slots();
        const int mine_at = my_slot_now();
        for (int k = 0; k < 4; ++k) {
            const std::string id = custom_.multiclass || k == mine_at ? placed[size_t(k)] : std::string();
            const auto it = std::find(order.begin(), order.end(), id);
            const bool in = !id.empty() && it != order.end();
            const float Y = y + float(k) * rowh, cy = Y + rowh / 2;
            ui.fill(v.x(b.x), v.y(Y + rowh) - v.s(1), v.s(b.w), v.s(1), kLine);
            const bool foc = custom_.multiclass && classes_sel_ == k + 2;
            if (foc) {
                const float X = v.x(b.x + 4), YY = v.y(Y + 2), W = v.s(b.w - 8), H = v.s(rowh - 4), t = v.s(2);
                ui.fill(X, YY, W, t, kRed), ui.fill(X, YY + H - t, W, t, kRed), ui.fill(X, YY, t, H, kRed), ui.fill(X + W - t, YY, t, H, kRed);
            }
            if (custom_.multiclass) hits_.add({v.x(b.x), v.y(Y), v.s(b.w), v.s(rowh)}, kHitRow, k + 2);
            const float sk = 6;
            const Color sc = in ? col_of(id) : Color{255, 255, 255, 50};
            poly(ui.renderer(), {{v.x(b.x + 30 + sk), v.y(cy - 30)}, {v.x(b.x + 44 + sk), v.y(cy - 30)}, {v.x(b.x + 44 - sk), v.y(cy + 30)},
                                 {v.x(b.x + 30 - sk), v.y(cy + 30)}},
                 sc);
            const float tx = b.x + 30 + 14 + 22 + 150 + 22;
            Style ns;
            ns.em = v.s(26), ns.color = in ? kCream : kFaint;
            if (!in) {
                label(ui, v.x(tx), v.y(cy - 2), group_word_cap() + " " + std::to_string(k + 1), ns);
                ui.text_face(FontFace::Wide, v.s(10), v.x(tx), v.y(cy + 20), "NOT IN THIS RACE", kFaint);
                if (foc) ui.text_face(FontFace::Wide, v.s(10), v.x(tx), v.y(cy + 36), "{Cross} MIX YOUR OWN \xe2\x80\xba", Color{255, 255, 255});
                continue;
            }
            const size_t at = size_t(it - order.begin());
            if (pic[at]) art_.car_icon(app, car_icon_name(*pic[at]), SDL_FRect{v.x(b.x + 66), v.y(cy - 38), v.s(150), v.s(76)});
            const std::string name = class_name(id);
            label(ui, v.x(tx), v.y(cy - 2), name, ns);
            if (k == mine_at) {
                const float nx = v.x(tx) + text_w(ns, name) + v.s(10);
                const float yw = ui_font::width(FontFace::Wide, v.s(10), "YOU") + v.s(12);
                ui.fill(nx, v.y(cy - 20), yw, v.s(18), Color{255, 255, 255});
                ui.text_face(FontFace::Wide, v.s(10), nx + v.s(6), v.y(cy - 6), "YOU", kRed);
            }
            std::string facts = k == mine_at ? "YOUR CAR: " + upper(cars_[size_t(custom_.car)].name)
                                             : std::to_string(class_cars(id).size()) + " CARS TO CHOOSE FROM";
            if (order.size() > 1) facts += std::string(" \xc2\xb7 STARTS IN THE ") + kGroup[at] + " GROUP";
            ui.text_face(FontFace::Wide, v.s(10), v.x(tx), v.y(cy + 20), fit_text(FontFace::Wide, v.s(10), facts, v.x(b.right() - 150) - v.x(tx)), kDim);
            if (foc) {
                const std::string act = k == mine_at ? "{Cross} CHANGE CAR \xe2\x80\xba" : "{Cross} RACE IN THIS " + upper(std::string(word)) + " \xe2\x80\xba";
                ui.text_face(FontFace::Wide, v.s(10), v.x(tx), v.y(cy + 36), act, Color{255, 255, 255});
                const std::string own = "{Circle} MIX YOUR OWN \xe2\x80\xba";
                const float ox = v.x(tx) + ui_font::width(FontFace::Wide, v.s(10), Ui::expand_prompts(act)) + v.s(26);
                ui.text_face(FontFace::Wide, v.s(10), ox, v.y(cy + 36), own, Color{255, 255, 255});
                hits_.add({ox - v.s(8), v.y(cy + 22), ui_font::width(FontFace::Wide, v.s(10), Ui::expand_prompts(own)) + v.s(16), v.s(22)}, kHitButton, kClassMixHit + k);
            }
            Style cs;
            cs.em = v.s(30), cs.color = kAmber;
            const std::string n = std::to_string(count[at]);
            label(ui, v.x(b.right() - 30) - text_w(cs, n), v.y(cy + 2), n, cs);
            text_right(ui, FontFace::Wide, v.s(10), v.x(b.right() - 30), v.y(cy + 22), "ON THE GRID", kDim);
        }
    }

    // Weekend: the sessions in order, and how the weekend runs.
    void render_weekend_card(Ui& ui, const UiRect& b) {
        using namespace sport;
        const View& v = sv_;
        const bool dirt = dirt_course(custom_.course);
        const bool qual = !dirt && custom_.qualifying;
        std::string big = dirt ? "Race only (dirt)" : qual ? "Qualifying \xc2\xb7 Race" : "Race only";
        float y = sub_titles(ui, b, "The weekend, in order", big, dirt ? "GT3 has no qualifying on dirt." : "", false);
        // Two arrows: qualifying, the race; a skipped one dim, its name struck out.
        const float x0 = b.x + 30, w = b.w - 60, ov = 22, aw = (w + ov) / 2, h = 150, tip = 30;
        auto session = [&](int k, const std::string& cap, const std::string& name, const std::string& line, int kind) { // 0 skipped, 1 on, 2 race
            const float X = x0 + float(k) * (aw - ov), Y = y;
            const float l = X, rgt = X + aw, mid = Y + h / 2, notch = k == 0 ? 0 : tip;
            const Color top = kind == 1 ? kRedHi : kind == 2 ? Color{58, 52, 49, 255} : Color{255, 255, 255, 14};
            const Color low = kind == 1 ? kRedDeep : kind == 2 ? Color{34, 29, 28, 255} : Color{255, 255, 255, 10};
            SDL_Renderer* r = ui.renderer();
            const SDL_FPoint a[4] = {{v.x(l), v.y(Y)}, {v.x(rgt - tip), v.y(Y)}, {v.x(rgt), v.y(mid)}, {v.x(l + notch), v.y(mid)}};
            const SDL_FPoint c[4] = {{v.x(l + notch), v.y(mid)}, {v.x(rgt), v.y(mid)}, {v.x(rgt - tip), v.y(Y + h)}, {v.x(l), v.y(Y + h)}};
            const Color ca[4] = {top, top, mix(top, low, 0.5f), mix(top, low, 0.5f)}, cc[4] = {mix(top, low, 0.5f), mix(top, low, 0.5f), low, low};
            fan(r, a, 4, ca);
            fan(r, c, 4, cc);
            const float tx = l + notch + 22;
            ui.text_face(FontFace::Wide, v.s(11), v.x(tx), v.y(Y + 38), cap, kind == 1 ? Color{255, 255, 255, 220} : kDim);
            Style ns;
            ns.em = v.s(40), ns.color = kind == 0 ? kFaint : kind == 1 ? Color{255, 255, 255} : kCream;
            label(ui, v.x(tx), v.y(Y + 88), name, ns);
            if (kind == 0) ui.fill(v.x(tx), v.y(Y + 74), text_w(ns, name), v.s(3), kDim);
            ui.text_face(FontFace::Body, v.s(16), v.x(tx), v.y(Y + 120), line, kind == 1 ? Color{255, 255, 255, 220} : kDim);
        };
        auto mins = [](int m) { return std::to_string(m) + " min"; };
        int n = 0;
        if (!dirt) {
            session(0, "SESSION 1", "Qualifying",
                    !qual ? "Skipped" : custom_.qualifying_minutes ? mins(custom_.qualifying_minutes) + " \xc2\xb7 sets the grid" : "Untimed \xc2\xb7 sets the grid",
                    qual ? 1 : 0);
            n = 1;
        }
        session(n, "SESSION " + std::to_string(n + 1), "Race",
                std::to_string(custom_.laps) + (custom_.laps == 1 ? " lap" : " laps") + (qual ? " \xc2\xb7 grid from qualifying" : " \xc2\xb7 grid from the setup"), 2);
        y += h + 40;
        // How it runs.
        std::vector<std::string> steps;
        if (qual) steps.push_back("QUALIFY on the race menu: the grid by best laps (once).");
        if (qual && custom_.qualifying_minutes)
            steps.push_back("A timed session ends at its flag: finish the lap you are on.");
        steps.push_back(qual ? "Then START: the race." : "START on the race menu: the race.");
        for (size_t k = 0; k < steps.size(); ++k) {
            Style ks;
            ks.em = v.s(26), ks.color = kAmber;
            label(ui, v.x(b.x + 30), v.y(y + 22), std::to_string(k + 1), ks);
            ui.text_face(FontFace::Body, v.s(18), v.x(b.x + 74), v.y(y + 20), steps[k], kDim);
            y += 42;
        }
    }

    // What the row under the cursor does, for the footer.
    std::string custom_hint(const CustomRow& row) const {
        if (row.kind == CRow::Course) return "The course: {Left/Right} to step through them, {Cross} for the full list";
        if (row.kind == CRow::Car2) return "{Cross}: player 2's car, then its colour";
        if (row.kind == CRow::Players)
            return custom_.players == 2 ? "Two players on one screen, each with their own controls" : "One player, or two on a split screen";
        if (row.kind == CRow::Screen)
            return custom_.split_top ? "Player 1's view above player 2's" : "Side by side: smaller views, black bars above and below";
        if (row.kind == CRow::Qualifying && custom_.players == 2) return "Two players: the race only";
        if (row.kind == CRow::MyCar) return "{Cross}: your car (race classes, themes, makers), then its colour";
        if (row.kind == CRow::Start) return champ_edit_ ? "Back to the championship" : custom_.players == 2 ? "Next: who drives with what" : "Starts the race weekend";
        if (row.kind == CRow::CatchUp) return "Catch-up: cars far ahead of you slow down, cars far behind you speed up";
        if (row.kind == CRow::TimeOfDay || row.kind == CRow::TimeSpeed)
            if (custom_own_time()) return kFixedTimeHint;
        if (row.kind == CRow::TimeOfDay)
            return "The hour the race starts at (Track: the course's own). Day courses only";
        if (row.kind == CRow::TimeSpeed) return "How fast the clock runs in the race: day turns to dusk and night";
        if (row.kind == CRow::Tires) return "{Cross}: tire wear and the tires the cars race on";
        if (row.kind == CRow::Qualifying)
            return dirt_course(custom_.course) ? "GT3 has no practice on dirt"
                                               : "{Cross}: practice and qualifying before the race. Courses with pits only";
        if (row.kind == CRow::Opponents)
            return custom_.opponent_cars == kOcAny          ? std::string("Opponents race any cars, a new mix each time you choose it")
                   : custom_.opponent_cars == kOcClass      ? "Every opponent races a car of your car's class" + class_note()
                   : custom_.opponent_cars == kOcTheme      ? "Every opponent races a car of your car's theme" + class_note()
                   : custom_.opponent_cars == kOcClassTheme ? "Every opponent races a car of your car's class and theme" + class_note()
                   : custom_.opponent_cars == kOcModel      ? std::string("Every opponent races your car's model")
                                                            : "{Cross}: the classes and mods to race against. Now: " + mix_names(custom_.mix);
        if (row.kind == CRow::Classes)
            return multiclass_on() ? "A multiclass race: your position and gaps count your class only"
                                   : "One class, or up to four in one race ({Cross})";
        if (row.kind == CRow::Opponents && multiclass_on()) return "Multiclass: each class's opponents are cars of that class";
        if (row.kind == CRow::Balance)
            return custom_.bop ? "Ballast and power limits bring each class's cars level"
                               : "Every car as built: no ballast or power limits";
        if (row.kind == CRow::Order)
            return custom_.fastest_first ? "Opponents start by weight per " + power_unit() + ", the best on pole, as in GT Mode"
                                         : "Opponents start in the lineup's order";
        if (row.kind != CRow::Grid) return "{Up/Down}: choose   {Left/Right}: change";
        if (row.grid == OpponentGrid::kSkillRow) return "Sets every opponent's skill at once";
        if (row.grid == OpponentGrid::kPlaceRow) return custom_.players == 2 ? "Where the two of you start, player 1 in front" : "Where you start, 1st on pole";
        if (row.grid == OpponentGrid::kCountRow && custom_.players == 2)
            return "This course's grid has room for the two of you and " + std::to_string(grid_.limit()) + " opponents";
        if (row.grid == OpponentGrid::kCountRow)
            return grid_.limit() < OpponentGrid::kMaxCars ? "This course's grid has room for " + std::to_string(grid_.limit()) + " opponents"
                                                          : "{Up/Down}: choose   {Left/Right}: change";
        const int who = grid_.who(row.grid);
        if (who == OpponentGrid::kPlayer) return "{Cross}: your car and colour";
        if (who == OpponentGrid::kPlayer2) return "{Cross}: player 2's car and colour";
        const int skill = grid_.car(who).skill;
        return std::string(OpponentGrid::skill_name(skill, concept_)) + ": " + skill_facts(skill, grid_.car(who).label);
    }

    // --- the custom race, in Gran Turismo 3: Sport's look ---
    // The class a car races in (race_classes), "" for none.
    static std::string class_of(const std::string& label) {
        if (const game::CarClassEntry* ce = game::race_classes().car(label))
            if (const game::RaceClass* k = game::race_classes().find_class(ce->class_id)) return k->name;
        return {};
    }
    // "GT2 / GTS · FR · 602 PS · 1,438 kg"-style facts: its class, then (`full`) drive and weight.
    std::string car_facts(const std::string& label, bool full) const {
        std::string s = class_of(label);
        auto add = [&](const std::string& t) {
            if (!t.empty()) s += (s.empty() ? "" : " \xc2\xb7 ") + t;
        };
        if (const data::Car* c = db_.car(label)) {
            const data::CarDatabase::Summary sm = db_.summarize(*c);
            if (full) add(sm.drive);
            if (sm.power_ps) add(std::to_string(game::display_power(float(sm.power_ps), units_)) + " " + game::power_unit(units_));
            if (full && sm.weight_kg) add(std::to_string(sm.weight_kg) + " kg");
        }
        return s;
    }
    static std::string upper(std::string s) {
        for (char& c : s) c = char(std::toupper(u8(c)));
        return s;
    }
    // The text in the value's place, and whether it steps (arrows) or opens a page.
    std::string row_value(const CustomRow& r) const {
        switch (r.kind) {
        case CRow::Laps: return std::to_string(custom_.laps);
        case CRow::Gearbox: return custom_.manual ? "Manual" : "Automatic";
        case CRow::Order: return custom_.fastest_first ? "Fastest first" : "As listed";
        case CRow::Opponents:
            if (!multiclass_on() && custom_.opponent_cars == kOcCustom) {
                const size_t n = mix_groups(custom_.mix).size();
                return "Custom: " + std::to_string(n) + (n == 1 ? " group" : " groups");
            }
            return multiclass_on() ? "By class" : kOpponentCarNames[std::clamp(custom_.opponent_cars, 0, kOcCount - 1)];
        case CRow::Balance: return custom_.bop ? "On" : "Off";
        case CRow::Classes: return classes_summary();
        case CRow::TimeOfDay:
            if (custom_own_time()) return kFixedTime;
            return custom_.tod == 0 && custom_.tod_speed > 0 ? "Midday" : race::TimeOfDay::time_name(custom_.tod);
        case CRow::TimeSpeed: return race::TimeOfDay::speed_name(custom_own_time() ? 0 : custom_.tod_speed);
        case CRow::Tires: return tires_summary();
        case CRow::Players: return custom_.players == 2 ? "2, split screen" : "1";
        case CRow::Screen: return custom_.split_top ? "Top and bottom" : "Side by side";
        case CRow::Qualifying: return custom_.players == 2 ? std::string("Race only") : weekend_summary();
        case CRow::CatchUp: return custom_.catch_up ? "On" : "Off";
        case CRow::Grid:
            if (r.grid == OpponentGrid::kCountRow) return std::to_string(grid_.shown());
            if (r.grid == OpponentGrid::kPlaceRow) {
                if (custom_.players == 2) return OpponentGrid::ordinal(grid_.player_place() + 1) + " and " + OpponentGrid::ordinal(grid_.player_place() + 2);
                return OpponentGrid::ordinal(grid_.player_place() + 1) + " of " + std::to_string(grid_.shown() + 1);
            }
            if (r.grid == OpponentGrid::kSkillRow) {
                const int n = grid_.shown();
                bool same = n > 0;
                for (int k = 1; k < n; ++k) same = same && grid_.car(k).skill == grid_.car(0).skill;
                return same ? OpponentGrid::skill_name(grid_.car(0).skill, concept_) : "Mixed";
            }
            return {};
        default: return {};
        }
    }
    const char* row_name(const CustomRow& r) const {
        switch (r.kind) {
        case CRow::Laps: return "Laps";
        case CRow::Gearbox: return "Transmission";
        case CRow::Order: return "Grid order";
        case CRow::Opponents: return "Opponents\xe2\x80\x99 cars";
        case CRow::Balance: return "Balance (BoP)";
        case CRow::Classes: return "Classes";
        case CRow::TimeOfDay: return "Time of day";
        case CRow::TimeSpeed: return "Time speed";
        case CRow::Tires: return "Tyres";
        case CRow::Players: return "Players";
        case CRow::Screen: return "Screen";
        case CRow::Qualifying: return "Weekend";
        case CRow::CatchUp: return "Catch-up";
        case CRow::Grid:
            return r.grid == OpponentGrid::kCountRow ? "Opponents" : r.grid == OpponentGrid::kPlaceRow ? custom_.players == 2 ? "Your places" : "Your place" : "Skill for all";
        default: return "";
        }
    }
    static bool opens_page(CRow k) { return k == CRow::Tires || k == CRow::Classes || k == CRow::Qualifying; }

    void render_custom(App& app, Ui& ui) {
        using namespace sport;
        refresh_grid_order(app);
        clamp_grid_scroll(); // (the lineup may have shrunk)
        grid_.set_player(custom_.car, custom_.paint);
        SDL_Renderer* r = ui.renderer();
        const View& v = sv_;
        const float dt = std::min(frame_dt_, 1.0f / 20);
        if (!draw_backdrop(app, ui, frame_dt_, sport::g_tab)) { // (no home menu behind: a dark backdrop of its own)
            quad(r, 0, 0, ui.width(), ui.height(), Color{34, 22, 20}, Color{22, 18, 20}, Color{10, 8, 9}, Color{16, 10, 9});
        }
        // (darker than a home panel: the scene behind is not blurred yet, and this page is busier)
        ui.fill(0, v.y(100), ui.width(), ui.height() - v.y(100), Color{0, 0, 0, 60});
        const Color kGlass{18, 14, 15, 196};
        const std::vector<CustomRow> layout = custom_layout();
        const std::vector<CustomRow> rows = custom_rows();
        const int sel = std::clamp(custom_sel_, 0, int(rows.size()) - 1);
        const CustomRow& at = rows[size_t(sel)];
        auto index_of = [&](const CustomRow& x) { // its index among the rows (hits)
            for (size_t k = 0; k < rows.size(); ++k)
                if (rows[k].kind == x.kind && rows[k].grid == x.grid) return int(k);
            return -1;
        };

        // The heading: the race's name, tilted over GT3's slash, the race in a line beside it.
        const std::string title = champ_edit_ && champ_at_ >= 0 ? champ().name : saved_name_.empty() ? "Custom race" : saved_name_;
        const std::string sum = course_name(custom_.course) + " \xc2\xb7 " + std::to_string(custom_.laps) + (custom_.laps == 1 ? " lap" : " laps") +
                                " \xc2\xb7 " + std::to_string(grid_.shown() + custom_.players) + " cars" + (custom_.players == 2 ? " \xc2\xb7 2 players" : "");
        heading(ui, v, upper(title), sum, 1);

        // The cursor: the home menu's torn shard on the focused setting or car (springs between them, follows the scroll).
        if (at.col == 1 || at.col == 2) {
            const UiRect& d = at.d;
            if (sel != cur_sel_) cur_.to(d.x + 6, d.y + 3, d.w - 12, d.h - 6, 0, u32(sel * 2654435761u), cur_sel_ >= 0), cur_sel_ = sel;
            else cur_.x.to = d.x + 6, cur_.y.to = d.y + 3, cur_.w.to = d.w - 12, cur_.h.to = d.h - 6;
        } else {
            cur_sel_ = -1, cur_.placed = false;
        }
        cur_.step(dt);

        // --- the course ---
        sport_course_card(app, ui, rows[0].d, sel == 0, custom_.course,
                          !custom_own_time() && (custom_.tod != 0 || custom_.tod_speed > 0) ? row_value({CRow::TimeOfDay, -1, {}}) : std::string(), 0);

        // --- your car ---
        sport_car_card(app, ui, rows[1].d, sel == 1, cars_[size_t(custom_.car)], custom_.paint, custom_.manual, true, 1,
                       custom_.players == 2 ? 1 : 0);
        if (custom_.players == 2 && custom_.car2 >= 0)
            sport_car_card(app, ui, rows[2].d, sel == 2, cars_[size_t(custom_.car2)], custom_.paint2, custom_.manual2, true, 2, 2);

        // --- the settings ---
        {
            const float bx = col_b_x(), bw = col_c_x() - 28 - bx;
            ui.fill(v.x(bx), v.y(kColTop), v.s(bw), v.y(col_bottom()) - v.y(kColTop), kGlass);
            if (at.col == 1) cur_.draw(r, v, 1);
            for (const CustomRow& row : layout) {
                if (row.col != 1) continue;
                const float X = v.x(row.d.x), Y = v.y(row.d.y), W = v.s(row.d.w), H = v.s(row.d.h);
                if (row.kind == CRow::Head) {
                    ui.fill(X, Y, W, H, Color{0, 0, 0, 64});
                    ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), Y + H - v.s(9), row.head, kFaint);
                    continue;
                }
                const int i = index_of(row);
                const bool on = i == sel;
                ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
                Style ns;
                const bool fixed = (row.kind == CRow::TimeOfDay || row.kind == CRow::TimeSpeed) && custom_own_time();
                const bool off = fixed || (row.kind == CRow::Qualifying && custom_.players == 2);
                const float up = v.s((kSetH - row.d.h) / 2); // (closer rows: their words stay in the middle)
                ns.em = v.s(24), ns.color = off ? on ? kFixedOn : kFaint : on ? Color{255, 255, 255} : kCream, ns.scale = on ? 1.12f : 1;
                label(ui, X + v.s(22), Y + v.s(31) - up, row_name(row), ns);
                const std::string val = row_value(row);
                const float vw = v.s(250), vx = X + std::min(W - v.s(270), v.s(420));
                const Color vc = off ? on ? kFixedOn : kFaint : on ? Color{255, 255, 255} : kInk;
                const float tw = ui_font::width(FontFace::Body, v.s(19), val);
                ui.text_face(FontFace::Body, v.s(19), vx + vw / 2 - tw / 2, Y + v.s(29) - up, val, vc);
                if (on && !fixed && !opens_page(row.kind)) {
                    ui.text_face(FontFace::Body, v.s(22), vx, Y + v.s(30) - up, "\xe2\x80\xb9", vc);
                    ui.text_face(FontFace::Body, v.s(22), vx + vw - v.s(10), Y + v.s(30) - up, "\xe2\x80\xba", vc);
                    hits_.add({vx - v.s(10), Y, v.s(44), H}, kHitLeft, i);
                    hits_.add({vx + vw - v.s(34), Y, v.s(44), H}, kHitRight, i);
                }
                hits_.add(row.r, kHitRow, i);
            }
            // The focused row's help along the bottom.
            const float hy = v.y(col_bottom()) - v.s(44);
            ui.fill(v.x(bx), hy, v.s(bw), v.s(44), Color{0, 0, 0, 77});
            std::string help = custom_hint(at);
            ui.text_face(FontFace::Body, v.s(17), v.x(bx + 22), hy + v.s(28), help, kDim);
        }

        // --- the lineup ---
        {
            const float cx = col_c_x(), cw = col_c_w(), top = kColTop, bottom = lineup_bottom();
            ui.fill(v.x(cx), v.y(top), v.s(cw), v.y(bottom) - v.y(top), kGlass);
            ui.fill(v.x(cx), v.y(top), v.s(cw), v.s(kGridHead), Color{0, 0, 0, 64});
            const std::string gh = "GRID \xc2\xb7 " + std::to_string(grid_.shown() + custom_.players) + " CARS";
            ui.text_face(FontFace::Wide, v.s(11), v.x(cx + 22), v.y(top + kGridHead - 9), gh, kFaint);
            const float sw = ui_font::width(FontFace::Wide, v.s(11), "SKILL");
            ui.text_face(FontFace::Wide, v.s(11), v.x(cx + cw - 22) - sw, v.y(top + kGridHead - 9), "SKILL", kFaint);
            const SDL_Rect clip{int(v.x(cx)), int(v.y(lineup_top())), int(std::ceil(v.s(cw))), int(std::ceil(v.y(bottom) - v.y(lineup_top())))};
            SDL_SetRenderClipRect(r, &clip);
            if (at.col == 2) cur_.draw(r, v, 1);
            for (const CustomRow& row : layout) {
                if (row.col != 2 || row.d.y + row.d.h < lineup_top() || row.d.y > bottom) continue;
                const int i = index_of(row);
                const bool on = i == sel;
                const int who = grid_.who(row.grid);
                const bool second = who == OpponentGrid::kPlayer2, me = who == OpponentGrid::kPlayer || second;
                const Color c = second ? kBlue : kRed;
                const float X = v.x(row.d.x), Y = v.y(row.d.y), W = v.s(row.d.w), H = v.s(row.d.h);
                if (me && !on) {
                    const Color a{c.r, c.g, c.b, u8(second ? 120 : 90)}, b{c.r, c.g, c.b, u8(second ? 20 : 12)};
                    quad(r, X, Y, W, H, a, b, b, a);
                }
                ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
                const Color white{255, 255, 255};
                Style ps;
                ps.em = v.s(30), ps.color = on || me ? white : kAmber;
                const std::string pos = std::to_string(row.grid - OpponentGrid::kLineup + 1);
                label(ui, X + v.s(58) - text_w(ps, pos), Y + v.s(46), pos, ps);
                const PickerCar* pc = nullptr;
                std::string lbl;
                if (second && custom_.car2 >= 0) pc = &cars_[size_t(custom_.car2)], lbl = car_key(*pc);
                else if (me) pc = &cars_[size_t(custom_.car)], lbl = car_key(*pc);
                else if (who >= 0 && grid_.car(who).car >= 0 && size_t(grid_.car(who).car) < cars_.size())
                    pc = &cars_[size_t(grid_.car(who).car)], lbl = car_key(*pc);
                if (pc) art_.car_icon(app, car_icon_name(*pc), SDL_FRect{X + v.s(72), Y + v.s(5), v.s(124), v.s(62)});
                Style ns;
                ns.em = v.s(24), ns.color = on || me ? white : kCream;
                const std::string name = pc ? pc->name : who >= 0 && !me ? grid_.car(who).label : "";
                label(ui, X + v.s(212), Y + v.s(34), name, ns);
                if (me && custom_.players == 2) { // whose, at the right
                    const char* const pn = second ? "PLAYER 2" : "PLAYER 1";
                    const float pw = ui_font::width(FontFace::Wide, v.s(11), pn) + v.s(18), nx = X + W - pw - v.s(22);
                    poly(r, {{nx + v.s(5), Y + v.s(24)}, {nx + pw + v.s(5), Y + v.s(23)}, {nx + pw - v.s(5), Y + v.s(47)}, {nx - v.s(5), Y + v.s(48)}}, on ? white : c);
                    ui.text_face(FontFace::Wide, v.s(11), nx + v.s(9), Y + v.s(40), pn, on ? c : white);
                } else if (me) { // the YOU tag after the name
                    const float nx = X + v.s(212) + text_w(ns, name) + v.s(10);
                    const float yw = ui_font::width(FontFace::Wide, v.s(10), "YOU") + v.s(12);
                    ui.fill(nx, Y + v.s(16), yw, v.s(18), white);
                    ui.text_face(FontFace::Wide, v.s(10), nx + v.s(6), Y + v.s(30), "YOU", kRed);
                }
                ui.text_face(FontFace::Wide, v.s(10), X + v.s(212), Y + v.s(54), fit_text(FontFace::Wide, v.s(10), upper(car_facts(lbl, false)), v.s(290)), on ? white : kDim);
                if (on) {
                    const std::string go = Ui::expand_prompts("{Cross}") + " CHANGE CAR \xe2\x80\xba";
                    ui.text_face(FontFace::Wide, v.s(10), X + v.s(212), Y + v.s(68), go, white);
                }
                if (!me && who >= 0) { // its skill, arrows on focus
                    const std::string sk = OpponentGrid::skill_name(grid_.car(who).skill, concept_);
                    const float sx = X + W - v.s(172), skw = v.s(150);
                    const float tw = ui_font::width(FontFace::Body, v.s(17), sk);
                    ui.text_face(FontFace::Body, v.s(17), sx + skw / 2 - tw / 2, Y + v.s(42), sk, on ? white : kDim);
                    if (on) {
                        ui.text_face(FontFace::Body, v.s(20), sx, Y + v.s(43), "\xe2\x80\xb9", white);
                        ui.text_face(FontFace::Body, v.s(20), sx + skw - v.s(8), Y + v.s(43), "\xe2\x80\xba", white);
                        hits_.add({sx - v.s(10), Y, v.s(40), H}, kHitLeft, i);
                        hits_.add({sx + skw - v.s(30), Y, v.s(40), H}, kHitRight, i);
                    }
                }
                hits_.add(row.r, kHitRow, i);
            }
            SDL_SetRenderClipRect(r, nullptr);
            if (const float content = grid_content(), view = bottom - lineup_top(); content > view) { // a thin scrollbar
                const float th = view * view / content, ty = lineup_top() + (view - th) * grid_scroll_ / (content - view);
                ui.fill(v.x(cx + cw - 6), v.y(ty), v.s(3), v.s(th), Color{255, 255, 255, 70});
            }
        }

        // --- Start ---
        {
            std::string steps;
            if (!champ_edit_) {
                if (custom_.qualifying && custom_.players == 1 && !dirt_course(custom_.course)) steps += "QUALIFY \xc2\xb7 ";
                steps += custom_.players == 2 ? "2 PLAYERS" : "RACE";
            }
            sport_start_button(ui, rows.back().d, sel == int(rows.size()) - 1, champ_edit_ ? "DONE" : "START RACE", steps, int(rows.size()) - 1);
        }

        // --- the prompts ---
        {
            std::string left = "{Cross} Change    ";
            if (!champ_edit_) left += "{Circle} Save race    ";
            if (!saved_section_.empty() && !champ_edit_) left += "{Select} Rename    ";
            if (!saved_section_.empty() && !champ_edit_) left += delete_armed_ ? "{Square} Press again to delete    " : "{Square} Delete race    ";
            left += "{Triangle} Back    {L1} {R1} Column    ";
            left += champ_edit_ ? "{Start} Done" : "{Start} Start race";
            ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + sy_), left, Color{214, 210, 206});
        }
        if (!last_result_.empty())
            ui.text_face(FontFace::Body, v.s(17), v.x(44), v.y(kColTop + (custom_.players == 2 ? 656 : 490)), last_result_, Color{120, 220, 120});
    }
    // The Sport pages' cards (design units): a course with its still, a car, the red Start button.
    void sport_course_card(App& app, Ui& ui, const UiRect& d, bool on, const std::string& course, const std::string& tod, int row) {
        using namespace sport;
        SDL_Renderer* r = ui.renderer();
        const View& v = sv_;
        const Color kGlass{18, 14, 15, 196};
        const float X = v.x(d.x), Y = v.y(d.y), W = v.s(d.w), PH = v.s(210), cut = v.s(26);
        std::string art = course;
        // (a GT4 course: its video from the GT4 disc where GT3's courses have their still)
        if (art_.course_still(app, art, SDL_FRect{X, Y, W, PH}, true) || course_movie_.draw(app, art, SDL_FRect{X, Y, W, PH}, 1))
            art_.course_logo(app, art, SDL_FRect{X + v.s(14), Y + PH - v.s(64), v.s(190), v.s(56)});
        else ui.fill(X, Y, W, PH, Color{0, 0, 0, 120});
        poly(r, {{X + W - cut, Y - 1}, {X + W + 1, Y - 1}, {X + W + 1, Y + cut}}, Color{0, 0, 0, 255}); // (the cut corner)
        ui.fill(X, Y + PH, W, v.s(d.h) - PH, with_alpha(kGlass, 1));
        if (on) ui.fill(X, Y, W, v.s(2), kRed);
        Style ns;
        ns.em = v.s(32), ns.color = kCream;
        const std::string name = course_name(course);
        label(ui, X + W / 2 - text_w(ns, name) / 2, Y + PH + v.s(44), name, ns);
        if (on) {
            Style as = plain(FontFace::Body, v.s(26), Color{255, 255, 255});
            ui.text_face(as.face, as.em, X + v.s(20), Y + PH + v.s(42), "\xe2\x80\xb9", as.color);
            ui.text_face(as.face, as.em, X + W - v.s(32), Y + PH + v.s(42), "\xe2\x80\xba", as.color);
            hits_.add({X, Y + PH, v.s(80), v.s(d.h) - PH}, kHitLeft, row);
            hits_.add({X + W - v.s(80), Y + PH, v.s(80), v.s(d.h) - PH}, kHitRight, row);
            const std::string go = Ui::expand_prompts("{Cross}") + " ALL COURSES \xe2\x80\xba";
            const float gw = ui_font::width(FontFace::Wide, v.s(11), go);
            ui.fill(X + W - gw - v.s(42), Y + v.s(12), gw + v.s(16), v.s(24), Color{0, 0, 0, 140});
            ui.text_face(FontFace::Wide, v.s(11), X + W - gw - v.s(34), Y + v.s(29), go, Color{255, 255, 255});
        }
        std::string meta = "TRACK";
        if (const u32 m = course_length(course)) {
            char km[16];
            std::snprintf(km, sizeof km, "%.1f KM", double(m) / 1000);
            meta += std::string(" \xc2\xb7 ") + km;
        }
        if (!tod.empty()) meta += " \xc2\xb7 " + upper(tod);
        const float mw = ui_font::width(FontFace::Wide, v.s(12), meta);
        ui.text_face(FontFace::Wide, v.s(12), X + W / 2 - mw / 2, Y + PH + v.s(72), meta, kDim);
        hits_.add(to_ui(d), kHitRow, row);
    }
    void sport_car_card(App& app, Ui& ui, const UiRect& d, bool on, const PickerCar& pc, int paint_at, bool manual, bool change, int row,
                        int player = 0) { // (`player`: 1, 2 of two on one screen)
        using namespace sport;
        const View& v = sv_;
        const Color kGlass{18, 14, 15, 196};
        const float X = v.x(d.x), Y = v.y(d.y), W = v.s(d.w), H = v.s(d.h);
        ui.fill(X, Y, W, H, kGlass);
        const Color own = player == 2 ? kBlue : kRed;
        if (on) ui.fill(X, Y, W, v.s(2), own);
        sport_tag(ui, d.x + 22, d.y + 16, player == 2 ? "PLAYER 2" : player == 1 ? "PLAYER 1" : "YOUR CAR", own);
        if (change) {
            const std::string go = Ui::expand_prompts("{Cross}") + " CHANGE CAR \xe2\x80\xba";
            const float gw = ui_font::width(FontFace::Wide, v.s(11), go);
            ui.text_face(FontFace::Wide, v.s(11), X + W - gw - v.s(22), Y + v.s(31), go, on ? Color{255, 255, 255} : kFaint);
        }
        Style ns;
        ns.em = v.s(30), ns.color = kCream;
        const float room = W - v.s(22 + 190);
        std::string name = pc.name;
        while (name.size() > 4 && text_w(ns, name) > room) name.pop_back();
        label(ui, X + v.s(22), Y + v.s(82), name, ns);
        const std::string facts = upper(car_facts(car_key(pc), true)); // (a long class name: smaller, clear of the picture)
        float fem = v.s(12);
        if (const float w = ui_font::width(FontFace::Wide, fem, facts), fit = W - v.s(22 + 182 + 12); w > fit) fem *= fit / w;
        ui.text_face(FontFace::Wide, fem, X + v.s(22), Y + v.s(106), facts, kAmber);
        art_.car_icon(app, car_icon_name(pc), SDL_FRect{X + W - v.s(182), Y + v.s(44), v.s(160), v.s(90)});
        // Its colour and gearbox.
        std::string paint = "Colour " + std::to_string(paint_at + 1);
        const std::vector<PaintInfo> pal = car_picker_.paints(app, pc);
        float px = X + v.s(22);
        if (paint_at >= 0 && size_t(paint_at) < pal.size()) {
            const u32 rgb = pal[size_t(paint_at)].rgb;
            ui.fill(px, Y + v.s(119), v.s(16), v.s(16), Color{255, 255, 255, 130});
            ui.fill(px + v.s(1), Y + v.s(120), v.s(14), v.s(14), Color{u8(rgb), u8(rgb >> 8), u8(rgb >> 16), 255});
            px += v.s(24);
            paint += " of " + std::to_string(pal.size());
        }
        const std::string opts = paint + "     " + (manual ? "Manual" : "Automatic");
        ui.text_face(FontFace::Body, v.s(17), px, Y + v.s(133), opts, kDim);
        if (row >= 0) hits_.add(to_ui(d), kHitRow, row);
    }
    void sport_start_button(Ui& ui, const UiRect& d, bool on, const std::string& title, const std::string& steps, int row) {
        using namespace sport;
        const View& v = sv_;
        const float X = v.x(d.x), Y = v.y(d.y), W = v.s(d.w), H = v.s(d.h);
        const Color top = on ? kRedHi : kRed, low = on ? kRed : Color{176, 44, 12};
        const float rad = -1 * 3.14159265f / 180, cs = std::cos(rad), sn = std::sin(rad);
        const float cx = X + W / 2, cy = Y + H / 2;
        auto P = [&](float px, float py) -> SDL_FPoint { const float lx = px - cx, ly = py - cy; return {cx + lx * cs - ly * sn, cy + lx * sn + ly * cs}; };
        SDL_FPoint p[6] = {P(X + v.s(18), Y + v.s(6)), P(X + W * 0.6f, Y), P(X + W, Y + v.s(2)), P(X + W - v.s(18), Y + H), P(X + W * 0.4f, Y + H * 0.94f), P(X, Y + H)};
        const Color cols[6] = {top, top, top, low, low, low};
        fan(ui.renderer(), p, 6, cols);
        Style bs;
        bs.em = v.s(38), bs.color = Color{255, 255, 255}, bs.rot = -1;
        label(ui, X + v.s(34), Y + v.s(46), title, bs);
        const float sw = ui_font::width(FontFace::Wide, v.s(11), steps);
        ui.text_face(FontFace::Wide, v.s(11), X + W - sw - v.s(34), Y + v.s(38), steps, Color{255, 255, 255});
        hits_.add(to_ui(d), kHitButton, row);
    }
    // --- the Track Day page (Race Edition, docs/race-edition/TRACK_DAY.md): an open session with traffic ---------------

    struct DaySetup {
        std::string course = "trialmt";
        int car = 0, paint = 0, others = 15, kinds = 0, drivers = 0, tod = 0, speed = 0, wear = 1;
        bool manual = false, traffic = true, on_track = false;
        u32 seed = 1;
    } day_;
    struct DayOther {
        int car = 0, paint = 0, skill = 1;
    };
    std::vector<DayOther> day_cars_;                // the others, day_.others of them shown
    std::string day_cars_of_;                       // what they were drawn for
    std::shared_ptr<race::TrackDayLog> day_log_;    // the day in progress (null: none yet)
    int day_sel_ = 11, day_cur_sel_ = -1;
    bool day_pick_ = false, day_away_ = false, day_swap_ = false; // the course picker is this page's; on track; the car picker opened from the pits
    std::string day_last_;                          // the last day, in a line
    static constexpr int kDayRows = 12; // course, car, others, kinds, drivers, traffic, time, speed, wear, gearbox, start, Head out
    static constexpr int kDayCar = -5;  // (picking_)
    static constexpr int kDayKinds = 5, kDayDrivers = 4;
    static constexpr const char* kDayKindNames[] = {"Mixed classes", "Your car's class", "Road cars", "Race cars", "Rally cars"};
    static constexpr const char* kDayDriverNames[] = {"Mixed skill", "Beginner", "Steady", "Quick"};
    static constexpr const char* kDayWearNames[] = {"Off", "Realistic", "GT3 original"};

    void open_day(App& app) {
        const IniDocument& cfg = app.config();
        auto num = [&](const char* k, int d, int lo, int hi) {
            const auto s = cfg.get("quickrace", k);
            return std::clamp(s ? std::atoi(s->c_str()) : d, lo, hi);
        };
        day_ = {};
        day_.course = cfg.get("quickrace", "day_course").value_or("trialmt");
        if (std::none_of(courses_.begin(), courses_.end(), [&](const PickerCourse& c) { return c.label == day_.course; }) && !courses_.empty())
            day_.course = has_course(app, "trialmt") ? "trialmt" : courses_[0].label;
        const int car = find_car(cfg.get("quickrace", "day_car").value_or("r34_gtr_v_99"));
        day_.car = car >= 0 ? car : std::max(0, find_car("r34_gtr_v_99"));
        day_.paint = num("day_paint", 0, 0, 9999);
        day_.others = num("day_others", 15, 0, OpponentGrid::kMaxCars);
        day_.kinds = num("day_kinds", 0, 0, kDayKinds - 1);
        day_.drivers = num("day_drivers", 0, 0, kDayDrivers - 1);
        day_.traffic = num("day_traffic", 1, 0, 1) != 0;
        day_.tod = num("day_time", 0, 0, race::TimeOfDay::kTimes - 1);
        day_.speed = num("day_time_speed", 0, 0, race::TimeOfDay::kSpeeds - 1);
        day_.wear = num("day_wear", 1, 0, 2);
        day_.manual = num("day_manual", 0, 0, 1) != 0;
        day_.on_track = num("day_on_track", 0, 0, 1) != 0;
        day_.seed = u32(num("day_seed", 1, 1, 1 << 30));
        day_log_.reset(), day_cars_of_.clear();
        day_sel_ = kDayRows - 1;
        page_ = Page::TrackDay;
    }
    void save_day(App& app) {
        IniDocument& cfg = app.config();
        cfg.set("quickrace", "day_course", day_.course);
        if (size_t(day_.car) < cars_.size()) cfg.set("quickrace", "day_car", car_key(cars_[size_t(day_.car)]));
        const std::pair<const char*, int> v[] = {{"day_paint", day_.paint}, {"day_others", day_.others}, {"day_kinds", day_.kinds},
            {"day_drivers", day_.drivers}, {"day_traffic", day_.traffic}, {"day_time", day_.tod}, {"day_time_speed", day_.speed},
            {"day_wear", day_.wear}, {"day_manual", day_.manual}, {"day_on_track", day_.on_track}, {"day_seed", int(day_.seed)}};
        for (const auto& [k, n] : v) cfg.set("quickrace", k, std::to_string(n));
    }

    // The cars here today: drawn from the class list by the page's choices and its shuffle (the same choices, the same cars).
    void day_draw_cars(App& app) {
        const std::string key = std::to_string(day_.kinds) + ":" + std::to_string(day_.drivers) + ":" + std::to_string(day_.seed) + ":" +
                                (day_.kinds == 1 ? std::to_string(day_.car) : "") + (dirt_course(day_.course) ? ":dirt" : "");
        if (key == day_cars_of_) return;
        day_cars_of_ = key;
        day_cars_.clear();
        const game::RaceClasses& rc = game::race_classes();
        const game::CarClassEntry* mine = race_entry(day_.car);
        const bool dirt = dirt_course(day_.course);
        std::map<std::string, std::vector<int>> by; // by class, so a big class does not fill the track
        for (int i = 0; i < disc_cars_; ++i) {
            const game::CarClassEntry* e = race_entry(i);
            const game::RaceClass* c = e ? rc.find_class(e->class_id) : nullptr;
            if (!c || c->group == "open") continue;
            const std::string& g = c->group;
            const bool fits = day_.kinds == 1   ? mine && e->class_id == mine->class_id
                              : day_.kinds == 2 ? g == "road"
                              : day_.kinds == 3 ? g == "race"
                              : day_.kinds == 4 ? g == "rally"
                              : dirt            ? g == "road" || g == "rally"
                                                : g != "one-make";
            if (fits) by[e->class_id].push_back(i);
        }
        if (by.empty()) by["own"].push_back(day_.car); // (a car without a class: the same car)
        std::vector<std::vector<int>*> classes;
        for (auto& [k, v] : by) classes.push_back(&v);
        u32 x = day_.seed * 2654435761u | 1u;
        auto random = [&](size_t n) {
            x ^= x << 13, x ^= x >> 17, x ^= x << 5;
            return size_t(x) % std::max<size_t>(n, 1);
        };
        std::vector<int> used;
        for (int k = 0; k < OpponentGrid::kMaxCars; ++k) {
            DayOther o;
            for (int tries = 0; tries < 24; ++tries) { // (a car not here yet, when there is one)
                const std::vector<int>& c = *classes[random(classes.size())];
                o.car = c[random(c.size())];
                if (std::find(used.begin(), used.end(), o.car) == used.end()) break;
            }
            used.push_back(o.car);
            o.paint = int(random(size_t(std::max(1, grid_.paint_count(app, o.car)))));
            const size_t s = random(10);
            o.skill = day_.drivers > 0 ? day_.drivers - 1 : s < 3 ? 0 : s < 7 ? 1 : 2;
            day_cars_.push_back(o);
        }
    }
    bool day_boxes(App& app) { // the course has pit boxes (its stop line; read once a course)
        auto [it, fresh] = day_boxes_.try_emplace(day_.course, false);
        if (fresh) it->second = !dirt_course(day_.course) && course_has_pit_box(*app.vfs(), day_.course);
        return it->second;
    }
    std::map<std::string, bool> day_boxes_;

    std::string day_row_value(App& app, int row) {
        switch (row) {
        case 2: return day_.others == 0 ? "None" : std::to_string(day_.others);
        case 3: return kDayKindNames[day_.kinds];
        case 4: return kDayDriverNames[day_.drivers];
        case 5: return !day_boxes(app) ? "No pits here" : day_.traffic ? "On" : "Off";
        case 6: {
            const bool own = own_time(day_.course);
            return own ? kFixedTime : race::TimeOfDay::time_name(day_.tod);
        }
        case 7: return race::TimeOfDay::speed_name(own_time(day_.course) ? 0 : day_.speed);
        case 8: return dirt_course(day_.course) ? "Off on dirt" : kDayWearNames[day_.wear];
        case 9: return day_.manual ? "Manual" : "Automatic";
        case 10: return !day_boxes(app) ? "On track (no pits here)" : day_.on_track ? "On track" : "Pit lane";
        default: return "";
        }
    }
    std::string day_hint(App& app, int row) {
        if (row == 6 || row == 7)
            if (own_time(day_.course)) return kFixedTimeHint;
        switch (row) {
        case 0: return day_log_ ? "The day goes on at this course" : "{Cross} choose from every course    {Left}{Right} the next";
        case 1: return "{Cross} choose from every car, and its colour";
        case 2: return "How many other cars are out with you, up to 31";
        case 3: return "What the other drivers have brought. {Square} shuffles them";
        case 4: return "How good the other drivers are";
        case 5: return day_boxes(app) ? "The others pit and head back out, so the traffic keeps changing" : "This course has no pit boxes: the others stay out";
        case 6: return "The time of day as you head out";
        case 7: return "How fast the clock runs";
        case 8: return "Fresh tyres are always waiting in the pits";
        case 9: return "Also in the pause menu";
        case 10: return day_boxes(app) ? "From your pit box, or already rolling on track" : "The pit menu is in the pause menu here";
        default: return "Drive as long as you like. Stop in your pit box for tyres, another car or other traffic";
        }
    }

    void day_shuffle(App& app) {
        day_.seed = (day_.seed * 1103515245u + 12345u + u32(SDL_GetTicks())) & 0x3FFFFFFFu;
        if (day_.seed == 0) day_.seed = 1;
        save_day(app);
        picker_sound(app, "ok");
    }

    void day_open_car(App& app) {
        picking_ = kDayCar;
        car_picker_.set_sport(true, "Track day \xe2\x80\xba Your car");
        car_picker_.open(app, art_, db_, cars_, day_.car, day_.paint, [](int, int) { return std::string(); });
        page_ = Page::Cars;
    }

    void start_day(App& app) {
        if (cars_.empty() || courses_.empty()) return;
        day_draw_cars(app);
        const bool dirt = dirt_course(day_.course), again = day_log_ != nullptr;
        if (!day_log_) day_log_ = std::make_shared<race::TrackDayLog>(), day_log_->manual = day_.manual;
        menu::flow::GameRequest rq;
        rq.kind = menu::flow::GameRequest::Kind::StartRace;
        rq.practice = true;
        rq.page = "quickrace";
        rq.mode = "single_race";
        rq.event = rq.race_code = concept_ ? custom_event() : arcade_code(dirt ? "D" : "S", 1);
        rq.course = day_.course;
        rq.difficulty = 1;
        rq.car = car_key(cars_[size_t(day_.car)]);
        rq.car_color = day_.paint;
        rq.transmission = day_.manual ? 1 : 0;
        rq.no_rubber_band = true;
        rq.big_field = true;
        const bool own = own_time(day_.course); // (the course's own: nothing to set)
        rq.time_of_day = own ? -1.0f : race::TimeOfDay::time_hour(day_.tod);
        rq.time_speed = own ? 0.0f : float(race::TimeOfDay::speed_value(day_.speed));
        if (!own && again && day_log_->hour >= 0 && day_log_->time_pick < 0) rq.time_of_day = day_log_->hour; // (the clock goes on)
        rq.tire_wear = dirt ? -1 : day_.wear > 0 ? 1 : 0;
        rq.wear_mode = int(day_.wear == 2 ? race::WearMode::Original : race::WearMode::Realistic);
        rq.lap_m = float(course_length(day_.course)) > 0 ? float(course_length(day_.course)) : 4000.0f;
        rq.laps = 500; // (what the tyres' plans are made for: nobody nurses worn tyres to a finish)
        if (!dirt) {
            const race::RaceSpec spec{race::WearMode(rq.wear_mode), rq.laps, rq.lap_m, day_.course};
            rq.tire_stage = day_log_->tires;
            const std::vector<race::TireSet> sets = race::race_tire_sets(db_, rq.car, spec);
            if (std::none_of(sets.begin(), sets.end(), [&](const race::TireSet& t) { return t.stage == rq.tire_stage; }))
                rq.tire_stage = sets.empty() ? 10 : sets.front().stage;
            day_log_->tires = rq.tire_stage;
            if (!sets.empty()) rq.stop_stages = race::kChoiceStages; // (the sets in the box: exact_fit_tires)
        }
        for (int k = 0; k < std::min({day_.others, int(day_cars_.size()), course_grid_limit(app, day_.course)}); ++k) {
            const DayOther& o = day_cars_[size_t(k)];
            const std::string label = car_key(cars_[size_t(o.car)]);
            rq.opponents.push_back(label);
            rq.opponent_paints.push_back(o.paint);
            rq.opponent_skills.push_back(OpponentGrid::skill_race(o.skill, dirt));
            rq.opponent_levels.push_back(o.skill);
            rq.opponent_tire_stages.push_back(dirt ? -1 : 5);
        }
        rq.track_day = day_log_;
        rq.day_on_track = day_.on_track || !day_boxes(app);
        rq.day_traffic = day_.traffic;
        day_log_->time_pick = -1;
        LOG_INFO("Quick race: track day at %s with %s, %d others%s", day_.course.c_str(), rq.car.c_str(), day_.others, again ? " (the day goes on)" : "");
        save_day(app);
        app.save_config();
        (void)menu::flow::take_game_result();
        last_result_.clear(), day_last_.clear();
        day_away_ = true;
        course_movie_.stop(); // (the session runs over this page: no video under it)
        app.push(make_menu_race_screen(rq));
    }

    // Back from the track: the day over, or another car, other traffic, another time of day and out again.
    void day_back(App& app) {
        app.menu().suppress();
        page_ = Page::TrackDay;
        if (!day_log_) return;
        using Next = race::TrackDayLog::Next;
        const Next next = std::exchange(day_log_->next, Next::End);
        day_.manual = day_log_->manual;
        if (next == Next::Car) {
            day_swap_ = true;
            day_open_car(app);
        } else if (next == Next::Traffic) {
            day_sel_ = 2;
        } else if (next == Next::Again) {
            if (day_log_->time_pick >= 0) day_.tod = day_log_->time_pick;
            start_day(app);
        } else {
            const int laps = day_log_->your_laps(), min = int(day_log_->seconds() / 60 + 0.5);
            u32 best = race::TrackDayLog::kNoTime;
            for (const race::TrackDayLog::Entry& e : day_log_->entries())
                if (e.you) best = std::min(best, e.best);
            day_last_ = "Last day: " + std::to_string(laps) + (laps == 1 ? " lap in " : " laps in ") + std::to_string(min) + (min == 1 ? " minute" : " minutes");
            if (best < race::TrackDayLog::kNoTime) day_last_ += ", best " + lap_time(double(best) / 1000.0);
            day_log_.reset();
            day_sel_ = kDayRows - 1;
        }
        save_day(app);
    }

    void day_action(App& app, int row, int h, bool cross) {
        auto step = [&](int& v, int n) { v = (v + (h ? h : 1) + n) % n; };
        switch (row) {
        case 0: {
            if (day_log_) return picker_sound(app, "disable");
            auto it = std::find_if(courses_.begin(), courses_.end(), [&](const PickerCourse& p) { return p.label == day_.course; });
            const int n = int(courses_.size()), at = it == courses_.end() ? 0 : int(it - courses_.begin());
            if (cross) {
                course_picker_.set_labels("Track day", "{Triangle}: back");
                course_picker_.set_sport(true, "Track day \xe2\x80\xba Course");
                course_picker_.open(courses_, at, [this](const std::string& l) { return course_length(l); });
                day_pick_ = true;
                page_ = Page::Courses;
                return picker_sound(app, "ok");
            }
            if (!h || !n) return;
            day_.course = courses_[size_t((at + h + n) % n)].label;
            break;
        }
        case 1:
            if (!cross) return;
            day_open_car(app);
            return picker_sound(app, "ok");
        case 2: step(day_.others, OpponentGrid::kMaxCars + 1); break;
        case 3: step(day_.kinds, kDayKinds); break;
        case 4: step(day_.drivers, kDayDrivers); break;
        case 5:
            if (!day_boxes(app)) return picker_sound(app, "disable");
            day_.traffic = !day_.traffic;
            break;
        case 6:
            if (own_time(day_.course)) return picker_sound(app, "disable");
            step(day_.tod, race::TimeOfDay::kTimes);
            if (day_log_) day_log_->hour = -1; // (the time chosen, not the day's clock)
            break;
        case 7:
            if (own_time(day_.course)) return picker_sound(app, "disable");
            step(day_.speed, race::TimeOfDay::kSpeeds); break;
        case 8:
            if (dirt_course(day_.course)) return picker_sound(app, "disable");
            step(day_.wear, 3);
            break;
        case 9: day_.manual = !day_.manual; break;
        case 10:
            if (!day_boxes(app)) return picker_sound(app, "disable");
            day_.on_track = !day_.on_track;
            break;
        default:
            if (!cross) return;
            picker_sound(app, "ok");
            start_day(app);
            return;
        }
        save_day(app);
        picker_sound(app, "cursor");
    }

    void update_day(App& app) {
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) return go_back(app);
        if (m.pressed(PadButton::Start)) return day_action(app, kDayRows - 1, 0, true);
        if (m.pressed(PadButton::Square)) return day_shuffle(app);
        if (m.pressed(PadButton::L1) || m.pressed(PadButton::R1)) { // the columns: the cards, the settings, Head out
            const int col = day_sel_ < 2 ? 0 : day_sel_ < kDayRows - 1 ? 1 : 2;
            const int to = (col + (m.pressed(PadButton::R1) ? 1 : 2)) % 3;
            day_sel_ = to == 0 ? 0 : to == 1 ? 2 : kDayRows - 1;
            picker_sound(app, "cursor");
        }
        if (int v = m.vertical()) {
            day_sel_ = (day_sel_ + v + kDayRows) % kDayRows;
            picker_sound(app, "cursor");
        }
        if (int h = m.horizontal(); h || m.pressed(PadButton::Cross)) day_action(app, day_sel_, h, m.pressed(PadButton::Cross));
    }

    void render_day(App& app, Ui& ui) {
        using namespace sport;
        if (cars_.empty() || courses_.empty()) return;
        day_draw_cars(app);
        SDL_Renderer* r = ui.renderer();
        const View& v = sv_;
        const float dt = std::min(frame_dt_, 1.0f / 20);
        sport_page_back(app, ui);
        const Color kGlass{18, 14, 15, 196}, white{255, 255, 255};
        const int sel = std::clamp(day_sel_, 0, kDayRows - 1);
        const std::string others = day_.others == 0 ? "the track to yourself" : std::to_string(day_.others) + (day_.others == 1 ? " other car" : " other cars");
        heading(ui, v, "TRACK DAY", !day_last_.empty() ? day_last_ : course_name(day_.course) + " \xc2\xb7 " + others +
                (day_log_ ? " \xc2\xb7 " + std::to_string(day_log_->your_laps()) + " laps so far" : " \xc2\xb7 stay as long as you like"), 1);
        sport_course_card(app, ui, {44, kColTop, col_a_w(), 300}, sel == 0, day_.course,
                          !own_time(day_.course) && (day_.tod != 0 || day_.speed > 0) ? day_row_value(app, 6) : std::string(), 0);
        sport_car_card(app, ui, {44, kColTop + 316, col_a_w(), 150}, sel == 1, cars_[size_t(day_.car)], day_.paint, day_.manual, true, 1);

        // --- the settings ---
        const float bx = col_b_x(), bw = col_c_x() - 28 - bx;
        struct Line { int row; const char* text; };
        static constexpr Line lines[] = {{-1, "TRAFFIC"}, {2, "Other cars"}, {3, "Kinds of car"}, {4, "Drivers"}, {5, "Coming and going"},
                                         {-1, "THE DAY"}, {6, "Time of day"}, {7, "Time speed"}, {8, "Tyre wear"},
                                         {-1, "DRIVING"}, {9, "Transmission"}, {10, "Start from"}};
        const float H0 = 3 * kSecH + 9 * kSetH;
        ui.fill(v.x(bx), v.y(kColTop), v.s(bw), v.s(H0 + 44), kGlass);
        float y = kColTop;
        for (const Line& l : lines) {
            const float X = v.x(bx), Y = v.y(y), W = v.s(bw);
            if (l.row < 0) {
                ui.fill(X, Y, W, v.s(kSecH), Color{0, 0, 0, 64});
                ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), Y + v.s(kSecH - 9), l.text, kFaint);
                y += kSecH;
                continue;
            }
            const bool on = l.row == sel;
            const UiRect d{bx, y, bw, kSetH};
            if (on) {
                if (l.row != day_cur_sel_) ch_cur_.to(d.x + 6, d.y + 3, d.w - 12, d.h - 6, 0, u32(l.row * 2654435761u), day_cur_sel_ >= 0), day_cur_sel_ = l.row;
                ch_cur_.step(dt);
                ch_cur_.draw(r, v, 1);
            }
            const float H = v.s(kSetH);
            ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
            const bool own = (l.row == 6 || l.row == 7) && own_time(day_.course);
            Style ns;
            ns.em = v.s(24), ns.color = own ? on ? kFixedOn : kFaint : on ? white : kCream, ns.scale = on ? 1.12f : 1;
            label(ui, X + v.s(22), Y + v.s(31), l.text, ns);
            const std::string val = day_row_value(app, l.row);
            const bool fixed = own || (!day_boxes(app) && (l.row == 5 || l.row == 10)) || (l.row == 8 && dirt_course(day_.course));
            const float vw = v.s(250), vx = X + std::min(W - v.s(270), v.s(420));
            const float tw = ui_font::width(FontFace::Body, v.s(19), val);
            ui.text_face(FontFace::Body, v.s(19), vx + vw / 2 - tw / 2, Y + v.s(29), val, own ? on ? kFixedOn : kFaint : on ? white : fixed ? kDim : kInk);
            if (on && !fixed) {
                ui.text_face(FontFace::Body, v.s(22), vx, Y + v.s(30), "\xe2\x80\xb9", white);
                ui.text_face(FontFace::Body, v.s(22), vx + vw - v.s(10), Y + v.s(30), "\xe2\x80\xba", white);
                hits_.add({vx - v.s(10), Y, v.s(44), H}, kHitLeft, l.row);
                hits_.add({vx + vw - v.s(34), Y, v.s(44), H}, kHitRight, l.row);
            }
            hits_.add(to_ui(d), kHitRow, l.row);
            y += kSetH;
        }
        if (sel < 2 || sel > 10) day_cur_sel_ = -1, ch_cur_.placed = false;
        const float hy = v.y(kColTop + H0);
        ui.fill(v.x(bx), hy, v.s(bw), v.s(44), Color{0, 0, 0, 77});
        ui.text_face(FontFace::Body, v.s(17), v.x(bx + 22), hy + v.s(28), Ui::expand_prompts(day_hint(app, sel)), kDim);

        // --- who is here ---
        {
            const float cx = col_c_x(), cw = col_c_w(), top = kColTop, bottom = lineup_bottom();
            const float X = v.x(cx), W = v.s(cw);
            ui.fill(X, v.y(top), W, v.y(bottom) - v.y(top), kGlass);
            ui.fill(X, v.y(top), W, v.s(kGridHead), Color{0, 0, 0, 64});
            ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), v.y(top + kGridHead - 9),
                         "ALSO HERE TODAY \xc2\xb7 " + std::to_string(day_.others) + (day_.others == 1 ? " CAR" : " CARS"), kFaint);
            const float rw = ui_font::width(FontFace::Wide, v.s(11), "DRIVER");
            ui.text_face(FontFace::Wide, v.s(11), X + W - v.s(22) - rw, v.y(top + kGridHead - 9), "DRIVER", kFaint);
            const float first = top + kGridHead, foot = 40;
            const int fits = std::max(1, int((bottom - foot - first) / kCarRowH)), shown = std::min(day_.others, fits);
            for (int k = 0; k < shown; ++k) {
                const DayOther& o = day_cars_[size_t(k)];
                const PickerCar& pc = cars_[size_t(o.car)];
                const float Y = v.y(first + kCarRowH * float(k)), H = v.s(kCarRowH);
                ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
                art_.car_icon(app, car_icon_name(pc), SDL_FRect{X + v.s(14), Y + v.s(5), v.s(124), v.s(62)});
                Style ns;
                ns.em = v.s(24), ns.color = kCream;
                std::string name = pc.name;
                while (name.size() > 4 && text_w(ns, name) > W - v.s(154 + 130)) name.pop_back();
                label(ui, X + v.s(154), Y + v.s(34), name, ns);
                const game::CarClassEntry* ce = race_entry(o.car);
                const game::RaceClass* c = ce ? game::race_classes().find_class(ce->class_id) : nullptr;
                ui.text_face(FontFace::Wide, v.s(10), X + v.s(154), Y + v.s(54), c ? upper(c->name) : "", kDim);
                const std::string dn = kDayDriverNames[std::clamp(o.skill, 0, 2) + 1];
                ui.text_face(FontFace::Body, v.s(18), X + W - v.s(22) - ui_font::width(FontFace::Body, v.s(18), dn), Y + v.s(42), dn, kDim);
            }
            if (day_.others == 0) ui.text_face(FontFace::Body, v.s(18), X + v.s(22), v.y(first + 48), "Nobody else: the whole track is yours.", kDim);
            const float fy = v.y(bottom - 14);
            if (day_.others > 0) ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), fy, Ui::expand_prompts("{Square} SHUFFLE THE CARS"), kDim);
            if (day_.others > shown) {
                const std::string more = "AND " + std::to_string(day_.others - shown) + " MORE";
                ui.text_face(FontFace::Wide, v.s(11), X + W - v.s(22) - ui_font::width(FontFace::Wide, v.s(11), more), fy, more, kFaint);
            }
        }
        sport_start_button(ui, {col_c_x(), col_bottom() - kStartH, col_c_w(), kStartH}, sel == kDayRows - 1, day_log_ ? "HEAD BACK OUT" : "HEAD OUT",
                           "TRACK DAY", kDayRows - 1);
        ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + sy_),
                     Ui::expand_prompts(std::string("{Cross} Change    {Square} Shuffle    {Triangle} ") + (day_log_ ? "End track day" : "Back") +
                                        "    {L1} {R1} Column    {Start} Head out"),
                     Color{214, 210, 206});
    }

    // --- the Time Trial page (Race Edition): a course and a car, alone; the course's records and saved replays -------

    std::string tt_course_ = "trialmt";
    int tt_car_ = 0, tt_paint_ = 0, tt_sel_ = 5, tt_rep_sel_ = 0;
    bool tt_manual_ = false, tt_list_ = false, tt_pick_ = false, tt_away_ = false;
    float tt_rep_scroll_ = 0;
    std::vector<race::RecordEntry> tt_records_;
    std::vector<race::ReplayFile> tt_replays_;
    std::string tt_records_of_, tt_replays_of_; // (the course they were read for)
    static constexpr int kTtRows = 6; // course, car, gearbox, ghost, saved replays, Start
    static constexpr float kRecRowH = 64;

    void open_tt(App& app) {
        const IniDocument& cfg = app.config();
        tt_course_ = cfg.get("quickrace", "tt_course").value_or("trialmt");
        if (std::none_of(courses_.begin(), courses_.end(), [&](const PickerCourse& c) { return c.label == tt_course_; }) && !courses_.empty())
            tt_course_ = has_course(app, "trialmt") ? "trialmt" : courses_[0].label;
        const int car = find_car(cfg.get("quickrace", "tt_car").value_or("r34_gtr_v_99"));
        tt_car_ = car >= 0 ? car : std::max(0, find_car("r34_gtr_v_99"));
        tt_paint_ = std::max(0, std::atoi(cfg.get("quickrace", "tt_paint").value_or("0").c_str()));
        tt_manual_ = cfg.get("quickrace", "tt_manual").value_or("off") == "on";
        tt_sel_ = kTtRows - 1, tt_list_ = false;
        page_ = Page::TimeTrial;
    }
    void save_tt(App& app) {
        IniDocument& cfg = app.config();
        cfg.set("quickrace", "tt_course", tt_course_);
        if (size_t(tt_car_) < cars_.size()) cfg.set("quickrace", "tt_car", car_key(cars_[size_t(tt_car_)]));
        cfg.set("quickrace", "tt_paint", std::to_string(tt_paint_));
        cfg.set("quickrace", "tt_manual", tt_manual_ ? "on" : "off");
    }
    std::string tt_dir(App& app) const { return race::replay_dir(app.save_folder(), app.vfs() ? app.vfs()->disc_key() : std::string("us")); }
    void tt_refresh(App& app) {
        if (tt_records_of_ != tt_course_) tt_records_ = race::course_records(tt_dir(app), tt_course_, 8, 60), tt_records_of_ = tt_course_;
        if (tt_replays_of_ != tt_course_) {
            tt_replays_.clear();
            for (const race::ReplayFile& f : race::list_replays(tt_dir(app)))
                if (f.name.rfind(tt_course_ + "_", 0) == 0) tt_replays_.push_back(f);
            tt_replays_of_ = tt_course_;
        }
    }
    // A record's or replay's car: its name on the list (the label when the list lacks it).
    std::string tt_car_name(const std::string& label) const {
        const int i = find_car(label);
        return i >= 0 ? cars_[size_t(i)].name : grid_car(label) >= 0 ? label : game::missing_car_name(label);
    }
    // "<course>_<car>_YYYYMMDD-HHMMSS.gt3replay": its car.
    std::string tt_replay_car(const race::ReplayFile& f) const {
        std::string n = f.name.substr(std::min(f.name.size(), tt_course_.size() + 1));
        if (const size_t dot = n.rfind('.'); dot != std::string::npos) n.erase(dot);
        if (const size_t us = n.rfind('_'); us != std::string::npos && n.size() - us == 16) n.erase(us);
        return n;
    }
    bool ghost_on(App& app) const { return menu::flow::option_value(&app.config(), "ghost") != "off"; }

    void start_tt(App& app, const std::string& replay = "") {
        if (cars_.empty()) return;
        save_tt(app);
        app.save_config();
        picker_sound(app, "ok");
        LOG_INFO("Quick race: time trial at %s with %s%s", tt_course_.c_str(), car_key(cars_[size_t(tt_car_)]).c_str(),
                 replay.empty() ? "" : (", replay " + replay).c_str());
        tt_away_ = true;
        course_movie_.stop(); // (the race runs over this page: no video under it)
        app.push(make_time_trial_screen(tt_course_, car_key(cars_[size_t(tt_car_)]), tt_paint_, tt_manual_, replay));
    }

    void tt_action(App& app, int row, int h, bool cross) {
        if (tt_list_) {
            tt_rep_sel_ = std::clamp(row, 0, std::max(0, int(tt_replays_.size()) - 1));
            if (cross && !tt_replays_.empty()) {
                const race::ReplayFile& f = tt_replays_[size_t(tt_rep_sel_)];
                if (grid_car(tt_replay_car(f)) < 0) return picker_sound(app, "cancel"); // (its car is not there now: the hint says so)
                start_tt(app, f.path);
            }
            return;
        }
        switch (row) {
        case 0: { // the course: Cross every course, Left / Right the next
            auto it = std::find_if(courses_.begin(), courses_.end(), [&](const PickerCourse& p) { return p.label == tt_course_; });
            const int n = int(courses_.size()), at = it == courses_.end() ? 0 : int(it - courses_.begin());
            if (cross) {
                course_picker_.set_labels("Time trial", "{Triangle}: back");
                course_picker_.set_sport(true, "Time trial \xe2\x80\xba Course");
                course_picker_.open(courses_, at, [this](const std::string& l) { return course_length(l); });
                tt_pick_ = true;
                page_ = Page::Courses;
                picker_sound(app, "ok");
            } else if (h && n) {
                tt_course_ = courses_[size_t((at + h + n) % n)].label;
                save_tt(app);
                picker_sound(app, "cursor");
            }
            return;
        }
        case 1: // the car
            if (!cross) return;
            picking_ = kTtCar;
            car_picker_.set_sport(true, "Time trial \xe2\x80\xba Your car");
            car_picker_.open(app, art_, db_, cars_, tt_car_, tt_paint_, [](int, int) { return std::string(); });
            page_ = Page::Cars;
            picker_sound(app, "ok");
            return;
        case 2: // the gearbox
            if (!h && !cross) return;
            tt_manual_ = !tt_manual_;
            save_tt(app);
            picker_sound(app, "cursor");
            return;
        case 3: // the ghost (GT3's option)
            if (!h && !cross) return;
            if (const menu::flow::GameOption* o = menu::flow::find_game_option("ghost")) {
                const int n = int(o->values.size());
                menu::flow::set_option(app.config(), *o, (menu::flow::option_index(&app.config(), *o) + 1) % std::max(n, 1));
            }
            picker_sound(app, "cursor");
            return;
        case 4: // the saved replays: the list at the right
            if (!cross) return;
            tt_refresh(app);
            if (tt_replays_.empty()) {
                picker_sound(app, "cancel");
                return;
            }
            tt_list_ = true, tt_rep_sel_ = 0, tt_rep_scroll_ = 0, delete_armed_ = false;
            picker_sound(app, "ok");
            return;
        default:
            if (cross) start_tt(app);
            return;
        }
    }

    // The replay under the cursor, on the second press; its lap leaves the records too (they are read from the replays).
    void tt_delete(App& app) {
        if (!std::exchange(delete_armed_, !delete_armed_)) return picker_sound(app, "cursor");
        const std::string path = tt_replays_[size_t(std::clamp(tt_rep_sel_, 0, int(tt_replays_.size()) - 1))].path;
        const bool ok = race::delete_replay_file(path);
        if (ok) LOG_INFO("Quick race: deleted the replay %s", path.c_str());
        picker_sound(app, ok ? "ok" : "cancel");
        tt_records_of_.clear(), tt_replays_of_.clear();
        tt_refresh(app);
        tt_rep_sel_ = std::clamp(tt_rep_sel_, 0, std::max(0, int(tt_replays_.size()) - 1)), tt_rep_scroll_ = 0;
        if (tt_replays_.empty()) tt_list_ = false;
    }

    void update_tt(App& app) {
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) {
            go_back(app);
            return;
        }
        if (tt_list_) {
            const int n = int(tt_replays_.size());
            if (int v = m.vertical(); v && n) {
                tt_rep_sel_ = std::clamp(tt_rep_sel_ + v, 0, n - 1);
                delete_armed_ = false;
                picker_sound(app, "cursor");
            }
            if (m.pressed(PadButton::Cross)) return tt_action(app, tt_rep_sel_, 0, true);
            if (m.pressed(PadButton::Square) && n) tt_delete(app); // (twice: it cannot be undone)
            return;
        }
        if (m.pressed(PadButton::Start)) {
            start_tt(app);
            return;
        }
        if (m.pressed(PadButton::Square)) {
            tt_manual_ = !tt_manual_;
            save_tt(app);
            picker_sound(app, "cursor");
        }
        if (int v = m.vertical()) {
            tt_sel_ = (tt_sel_ + v + kTtRows) % kTtRows;
            picker_sound(app, "cursor");
        }
        if (int h = m.horizontal(); h || m.pressed(PadButton::Cross)) tt_action(app, tt_sel_, h, m.pressed(PadButton::Cross));
    }

    void render_tt(App& app, Ui& ui) {
        using namespace sport;
        if (cars_.empty() || courses_.empty()) return;
        tt_refresh(app);
        SDL_Renderer* r = ui.renderer();
        const View& v = sv_;
        const float dt = std::min(frame_dt_, 1.0f / 20);
        sport_page_back(app, ui);
        const Color kGlass{18, 14, 15, 196}, white{255, 255, 255};
        const int sel = std::clamp(tt_sel_, 0, kTtRows - 1);
        const PickerCar& pc = cars_[size_t(tt_car_)];
        heading(ui, v, "TIME TRIAL", course_name(tt_course_) + " \xc2\xb7 " + pc.name + " \xc2\xb7 alone on track", 1);
        sport_course_card(app, ui, {44, kColTop, col_a_w(), 300}, !tt_list_ && sel == 0, tt_course_, "", 0);
        sport_car_card(app, ui, {44, kColTop + 316, col_a_w(), 150}, !tt_list_ && sel == 1, pc, tt_paint_, tt_manual_, true, 1);

        // --- the run's settings ---
        const float bx = col_b_x(), bw = col_c_x() - 28 - bx;
        struct TtRow { int row; float y; const char* head; };
        const TtRow rows[] = {{-1, kColTop, "CAR"}, {2, kColTop + kSecH, nullptr}, {-1, kColTop + kSecH + kSetH, "THE RUN"},
                              {3, kColTop + 2 * kSecH + kSetH, nullptr}, {4, kColTop + 2 * kSecH + 2 * kSetH, nullptr}};
        const float H0 = 2 * kSecH + 3 * kSetH;
        ui.fill(v.x(bx), v.y(kColTop), v.s(bw), v.s(H0 + 44), kGlass);
        for (const TtRow& tr : rows) {
            const float X = v.x(bx), Y = v.y(tr.y), W = v.s(bw);
            if (tr.head) {
                ui.fill(X, Y, W, v.s(kSecH), Color{0, 0, 0, 64});
                ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), Y + v.s(kSecH - 9), tr.head, kFaint);
                continue;
            }
            const bool on = !tt_list_ && tr.row == sel;
            const UiRect d{bx, tr.y, bw, kSetH};
            if (on) {
                if (tr.row != ch_cur_sel_) ch_cur_.to(d.x + 6, d.y + 3, d.w - 12, d.h - 6, 0, u32(tr.row * 2654435761u), ch_cur_sel_ >= 0), ch_cur_sel_ = tr.row;
                ch_cur_.step(dt);
                ch_cur_.draw(r, v, 1);
            }
            const float H = v.s(kSetH);
            ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
            Style ns;
            ns.em = v.s(24), ns.color = on ? white : kCream, ns.scale = on ? 1.12f : 1;
            label(ui, X + v.s(22), Y + v.s(31), tr.row == 2 ? "Gearbox" : tr.row == 3 ? "Ghost" : "Saved replays", ns);
            const std::string val = tr.row == 2 ? (tt_manual_ ? "Manual" : "Automatic")
                                  : tr.row == 3 ? (ghost_on(app) ? "Your best lap" : "Off")
                                  : tt_replays_.empty() ? "None on this course"
                                                        : std::to_string(tt_replays_.size()) + " on this course \xe2\x80\xba";
            const float vw = v.s(250), vx = X + std::min(W - v.s(270), v.s(420));
            const float tw = ui_font::width(FontFace::Body, v.s(19), val);
            ui.text_face(FontFace::Body, v.s(19), vx + vw / 2 - tw / 2, Y + v.s(29), val, on ? white : tr.row == 4 && tt_replays_.empty() ? kDim : kInk);
            if (on && tr.row != 4) {
                ui.text_face(FontFace::Body, v.s(22), vx, Y + v.s(30), "\xe2\x80\xb9", white);
                ui.text_face(FontFace::Body, v.s(22), vx + vw - v.s(10), Y + v.s(30), "\xe2\x80\xba", white);
                hits_.add({vx - v.s(10), Y, v.s(44), H}, kHitLeft, tr.row);
                hits_.add({vx + vw - v.s(34), Y, v.s(44), H}, kHitRight, tr.row);
            }
            if (!tt_list_) hits_.add(to_ui(d), kHitRow, tr.row);
        }
        if (tt_list_ || sel < 2 || sel > 4) ch_cur_sel_ = -1, ch_cur_.placed = false;
        const std::string gone = tt_list_ && !tt_replays_.empty() ? tt_replay_car(tt_replays_[size_t(std::clamp(tt_rep_sel_, 0, int(tt_replays_.size()) - 1))]) : std::string();
        const std::string hint = !gone.empty() && grid_car(gone) < 0
                                     ? gone.ends_with("_gt4") ? "This replay's car is from Gran Turismo 4: it is not there now"
                                                              : "This replay's car is not there now"
                               : tt_list_    ? "{Cross} watch the replay    {Triangle} back to the settings"
                               : sel == 0    ? "{Cross} choose from every course    {Left}{Right} the next"
                               : sel == 1    ? "{Cross} choose from every car, and its colour"
                               : sel == 2    ? "{Left}{Right} change    {Square} anywhere on the page"
                               : sel == 3    ? "Your best lap's ghost on track with you (Options' Ghost)"
                               : sel == 4    ? "{Cross} the saved replays of this course"
                                             : "Free laps, alone on track: every lap timed";
        const float hy = v.y(kColTop + H0);
        ui.fill(v.x(bx), hy, v.s(bw), v.s(44), Color{0, 0, 0, 77});
        ui.text_face(FontFace::Body, v.s(17), v.x(bx + 22), hy + v.s(28), Ui::expand_prompts(hint), kDim);

        // --- the records, or the saved replays ---
        {
            const float cx = col_c_x(), cw = col_c_w(), top = kColTop, bottom = lineup_bottom();
            const float X = v.x(cx), W = v.s(cw);
            ui.fill(X, v.y(top), W, v.y(bottom) - v.y(top), kGlass);
            ui.fill(X, v.y(top), W, v.s(kGridHead), Color{0, 0, 0, 64});
            std::string cn = upper(course_name(tt_course_));
            if (cn.size() > 26) cn = cn.substr(0, 26);
            const std::string gh = (tt_list_ ? "SAVED REPLAYS \xc2\xb7 " : "YOUR RECORDS \xc2\xb7 ") + cn;
            const char* right = tt_list_ ? "NEWEST FIRST" : "BEST LAP";
            ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), v.y(top + kGridHead - 9), gh, kFaint);
            const float rw = ui_font::width(FontFace::Wide, v.s(11), right);
            ui.text_face(FontFace::Wide, v.s(11), X + W - v.s(22) - rw, v.y(top + kGridHead - 9), right, kFaint);
            float y = top + kGridHead;
            if (tt_list_) {
                const float view = bottom - y;
                const float at = float(tt_rep_sel_) * kRecRowH;
                if (at < tt_rep_scroll_) tt_rep_scroll_ = at;
                if (at + kRecRowH > tt_rep_scroll_ + view) tt_rep_scroll_ = at + kRecRowH - view;
                const SDL_Rect clip{int(X), int(v.y(y)), int(std::ceil(W)), int(std::ceil(v.y(bottom) - v.y(y)))};
                SDL_SetRenderClipRect(r, &clip);
                const UiRect cd{cx, y + at - tt_rep_scroll_, cw, kRecRowH};
                if (1000 + tt_rep_sel_ != ch_cur_sel_) ch_cur_.to(cd.x + 6, cd.y + 3, cd.w - 12, cd.h - 6, 0, u32(tt_rep_sel_ * 2654435761u), ch_cur_sel_ >= 1000), ch_cur_sel_ = 1000 + tt_rep_sel_;
                else ch_cur_.y.to = cd.y + 3;
                ch_cur_.step(dt);
                ch_cur_.draw(r, v, 1);
                for (size_t k = 0; k < tt_replays_.size(); ++k) {
                    const float ry = y + float(k) * kRecRowH - tt_rep_scroll_;
                    if (ry + kRecRowH < y || ry > bottom) continue;
                    const bool on = int(k) == tt_rep_sel_;
                    const float Y = v.y(ry), H = v.s(kRecRowH);
                    ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
                    const std::string car = tt_replay_car(tt_replays_[k]);
                    const int ci = find_car(car);
                    if (ci >= 0) art_.car_icon(app, car_icon_name(cars_[size_t(ci)]), SDL_FRect{X + v.s(16), Y + v.s(6), v.s(104), v.s(52)});
                    Style ns;
                    ns.em = v.s(21), ns.color = on ? white : kCream;
                    std::string name = tt_car_name(car);
                    while (name.size() > 4 && text_w(ns, name) > W - v.s(136 + 40)) name.pop_back();
                    label(ui, X + v.s(136), Y + v.s(30), name, ns);
                    const std::string date = race::record_date(tt_replays_[k].name);
                    ui.text_face(FontFace::Wide, v.s(10), X + v.s(136), Y + v.s(50), date.empty() ? tt_replays_[k].name : date, on ? white : kDim);
                    if (on) {
                        const std::string go = Ui::expand_prompts("{Cross}") + " WATCH \xe2\x80\xba";
                        const float gw = ui_font::width(FontFace::Wide, v.s(11), go);
                        ui.text_face(FontFace::Wide, v.s(11), X + W - v.s(22) - gw, Y + v.s(38), go, white);
                    }
                    hits_.add({X, std::max(Y, v.y(y)), W, H}, kHitRow, int(k));
                }
                SDL_SetRenderClipRect(r, nullptr);
            } else if (tt_records_.empty()) {
                ui.text_face(FontFace::Body, v.s(18), X + v.s(22), v.y(y + 48), "No laps here yet.", kDim);
                ui.text_face(FontFace::Body, v.s(16), X + v.s(22), v.y(y + 78), "Your best laps on this course show here, from your saved replays", kFaint);
                ui.text_face(FontFace::Body, v.s(16), X + v.s(22), v.y(y + 102), "(Pause \xe2\x80\xba Save replay while driving).", kFaint);
            } else {
                const race::RecordEntry& best = tt_records_.front();
                Style bs;
                bs.face = FontFace::Title, bs.em = v.s(64), bs.color = kAmber;
                label(ui, X + v.s(22), v.y(y + 86), race::menu_time_text(best.lap), bs);
                std::string sub = "YOUR BEST HERE \xc2\xb7 " + upper(tt_car_name(best.car));
                if (!best.date.empty()) sub += " \xc2\xb7 " + best.date;
                while (sub.size() > 4 && ui_font::width(FontFace::Wide, v.s(11), sub) > W - v.s(44)) sub.pop_back();
                ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), v.y(y + 116), sub, kDim);
                y += 138;
                for (size_t k = 0; k < tt_records_.size() && y + kRecRowH <= bottom - 30; ++k, y += kRecRowH) {
                    const race::RecordEntry& e = tt_records_[k];
                    const float Y = v.y(y), H = v.s(kRecRowH);
                    if (k == 0) quad(r, X, Y, W, H, Color{244, 168, 28, 56}, Color{244, 168, 28, 8}, Color{244, 168, 28, 8}, Color{244, 168, 28, 56});
                    ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
                    Style ps;
                    ps.face = FontFace::Title, ps.em = v.s(22), ps.color = kAmber;
                    label(ui, X + v.s(46) - text_w(ps, std::to_string(k + 1)), Y + v.s(40), std::to_string(k + 1), ps);
                    const int ci = find_car(e.car);
                    if (ci >= 0) art_.car_icon(app, car_icon_name(cars_[size_t(ci)]), SDL_FRect{X + v.s(62), Y + v.s(6), v.s(104), v.s(52)});
                    Style ns;
                    ns.em = v.s(21), ns.color = kCream;
                    std::string name = tt_car_name(e.car);
                    while (name.size() > 4 && text_w(ns, name) > W - v.s(180 + 160)) name.pop_back();
                    label(ui, X + v.s(180), Y + v.s(30), name, ns);
                    if (!e.date.empty()) ui.text_face(FontFace::Wide, v.s(10), X + v.s(180), Y + v.s(50), e.date, kDim);
                    Style ts;
                    ts.face = FontFace::Title, ts.em = v.s(24), ts.color = kInk;
                    const std::string t = race::menu_time_text(e.lap);
                    label(ui, X + W - v.s(22) - text_w(ts, t), Y + v.s(40), t, ts);
                }
                ui.text_face(FontFace::Wide, v.s(10), X + v.s(22), v.y(bottom - 14), "YOUR BEST LAP IN EACH CAR, FROM YOUR SAVED REPLAYS", kFaint);
            }
        }
        sport_start_button(ui, {col_c_x(), col_bottom() - kStartH, col_c_w(), kStartH}, !tt_list_ && sel == kTtRows - 1, "START TIME TRIAL",
                           "ALONE \xc2\xb7 FREE LAPS", kTtRows - 1);
        ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + sy_),
                     Ui::expand_prompts(tt_list_ ? delete_armed_ ? "{Cross} Watch    {Square} Press again to delete    {Triangle} Back"
                                                            : "{Cross} Watch    {Square} Delete    {Triangle} Back"
                                                 : "{Cross} Change    {Square} AT / MT    {Triangle} Back    {Start} Start time trial"),
                     Color{214, 210, 206});
    }

    // A small tilted red tag (the home menu's), design units.
    void sport_tag(Ui& ui, float x, float y, std::string_view s, Color bg = sport::kRed) {
        using namespace sport;
        const View& v = sv_;
        const float w = ui_font::width(FontFace::Wide, v.s(12), s) + v.s(18);
        const float X = v.x(x), Y = v.y(y), H = v.s(25), sk = v.s(5);
        poly(ui.renderer(), {{X + sk, Y - v.s(1)}, {X + w + sk, Y - v.s(3)}, {X + w - sk, Y + H - v.s(1)}, {X - sk, Y + H + v.s(1)}}, bg);
        ui.text_face(FontFace::Wide, v.s(12), X + v.s(9), Y + v.s(17), s, Color{255, 255, 255});
    }

    void update_courses(App& app) {
        CoursePicker::Result r = course_picker_.update(app);
        if (r == CoursePicker::Result::None) return;
        if (std::exchange(day_pick_, false)) { // (the Track Day page's course)
            page_ = Page::TrackDay;
            if (r == CoursePicker::Result::Chosen) day_.course = courses_[size_t(course_picker_.course())].label, save_day(app);
            return;
        }
        if (std::exchange(tt_pick_, false)) { // (the Time Trial page's course)
            page_ = Page::TimeTrial;
            if (r == CoursePicker::Result::Chosen) tt_course_ = courses_[size_t(course_picker_.course())].label, save_tt(app);
            return;
        }
        if (std::exchange(champ_pick_, false)) { // (Race Edition: a championship round's course)
            page_ = Page::ChampRound;
            if (r != CoursePicker::Result::Chosen || champ_at_ < 0) return;
            champ().rounds[size_t(champ_round_)].course = courses_[size_t(course_picker_.course())].label;
            save_champ(app);
            return;
        }
        page_ = Page::Custom;
        if (r != CoursePicker::Result::Chosen) return;
        custom_.course = courses_[size_t(course_picker_.course())].label;
        grid_.set_limit(course_grid_limit(app, custom_.course));
        remember(app);
    }

    // --- Who's driving? (Race Edition: two players on one screen) ----------------------------------------------------
    // Each player presses a button on the controller, wheel or keyboard they will drive with, sets their gearbox and aids
    // with it and says when they are ready; both ready, the race starts. The devices last until the race is left
    // (InputManager::set_seats); the Controls settings stay as they are.

    struct Driver {
        bool seated = false, ready = false, moved = false;
        InputManager::Seat seat;
        int row = 0;             // 0 gearbox, 1 aids
        u16 held = 0xFFFF;       // the pad's buttons, the last frame (all: the press that took the seat is not a choice)
    };
    std::array<Driver, 2> drivers_;

    void begin_custom(App& app) {
        if (custom_.players != 2 || !champ_running_.empty()) return start_custom(app);
        for (Driver& d : drivers_) d = {};
        app.input().set_seats(InputManager::Seats{});
        remember(app);
        page_ = Page::Drivers;
        picker_sound(app, "ok");
    }
    // 0 ASM and TCS, 1 TCS alone, 2 neither: the player's choice here, else the game's options'.
    int driver_aids(App& app, int p) const {
        if (const int a = custom_.aids[size_t(p)]; a >= 0) return a;
        const bool asm_on = menu::flow::option_value(&app.config(), "assist_asm") != "off", tcs = menu::flow::option_value(&app.config(), "assist_tcs") != "off";
        return asm_on ? 0 : tcs ? 1 : 2;
    }
    void apply_seats(App& app) {
        app.input().set_seats(InputManager::Seats{drivers_[0].seat, drivers_[1].seat});
    }
    void take_seat(App& app, int p, InputManager::Seat seat) {
        Driver& d = drivers_[size_t(p)];
        d = {};
        d.seated = true, d.seat = seat;
        apply_seats(app);
        picker_sound(app, "ok");
        LOG_INFO("Who's driving: player %d on %s", p + 1, seat.keyboard ? "the keyboard" : app.input().device_name_of(seat.device).c_str());
    }
    void drivers_event(App& app, const SDL_Event& e) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            if (e.key.scancode == SDL_SCANCODE_ESCAPE) return go_back(app);
            // The keyboard: the first press takes a seat; its other layout's keys the second player's, on the same keyboard.
            const bool one = app.input().key_drives(0, e.key.scancode), two = app.input().key_drives(1, e.key.scancode);
            if (!one && !two) return;
            const bool used = drivers_[0].seat.keyboard || drivers_[1].seat.keyboard;
            if (!drivers_[0].seated && (!used || (one && !two))) take_seat(app, 0, {0, true});
            else if (!drivers_[1].seated && (!used || (two && !one))) take_seat(app, 1, {0, true});
            return;
        }
        SDL_JoystickID id = 0;
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) id = e.gbutton.which;
        else if (e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN && !SDL_IsGamepad(e.jbutton.which)) id = e.jbutton.which;
        if (!id || drivers_[0].seat.device == id || drivers_[1].seat.device == id || app.input().device_name_of(id).empty()) return;
        for (int p = 0; p < 2; ++p)
            if (!drivers_[size_t(p)].seated) return take_seat(app, p, {id, false});
    }
    void driver_change(App& app, int p, int row, int h) {
        if (row == 0) (p ? custom_.manual2 : custom_.manual) = !(p ? custom_.manual2 : custom_.manual);
        else custom_.aids[size_t(p)] = (driver_aids(app, p) + (h < 0 ? 2 : 1)) % 3;
        picker_sound(app, "cursor");
    }
    // (a mouse: the arg is the player's row, + 10 for player 2; 9 the bar)
    void drivers_click(App& app, int arg, int h) {
        const int p = arg / 10, row = arg % 10;
        Driver& d = drivers_[size_t(p)];
        if (row < 2) return driver_change(app, p, row, h);
        if (d.seated) d.ready = !d.ready, picker_sound(app, "ok");
    }
    void update_drivers(App& app) {
        for (int p = 0; p < 2; ++p) {
            Driver& d = drivers_[size_t(p)];
            if (!d.seated) continue;
            const PadState& pad = app.input().pad(p);
            const u16 now = u16(pad.buttons & ~d.held);
            d.held = pad.buttons;
            auto pressed = [&](PadButton b) { return (now & (1u << unsigned(b))) != 0; };
            const float ax = pad.axis_fine(PadAxis::LX), ay = pad.axis_fine(PadAxis::LY);
            const bool out = std::fabs(ax) > 0.6f || std::fabs(ay) > 0.6f;
            const bool tilt = out && !d.moved && d.held != 0xFFFF;
            if (out) d.moved = true;
            else if (std::fabs(ax) < 0.3f && std::fabs(ay) < 0.3f) d.moved = false;
            if (d.ready) {
                if (pressed(PadButton::Triangle) || pressed(PadButton::Circle)) d.ready = false, picker_sound(app, "cancel");
                continue;
            }
            if (pressed(PadButton::Triangle) || pressed(PadButton::Circle)) return go_back(app);
            if (pressed(PadButton::Up) || pressed(PadButton::Down) || (tilt && std::fabs(ay) > std::fabs(ax))) d.row = 1 - d.row, picker_sound(app, "cursor");
            if (pressed(PadButton::Left) || (tilt && ax < -0.6f && std::fabs(ax) >= std::fabs(ay))) driver_change(app, p, d.row, -1);
            if (pressed(PadButton::Right) || (tilt && ax > 0.6f && std::fabs(ax) >= std::fabs(ay))) driver_change(app, p, d.row, 1);
            if (pressed(PadButton::Cross) || pressed(PadButton::Start)) d.ready = true, picker_sound(app, "ok");
        }
        if (drivers_[0].ready && drivers_[1].ready) {
            page_ = Page::Custom;
            cur_sel_ = -1;
            start_custom(app);
        }
    }
    void render_drivers(App& app, Ui& ui) {
        using namespace sport;
        const View& v = sv_;
        if (!draw_backdrop(app, ui, frame_dt_, sport::g_tab))
            quad(ui.renderer(), 0, 0, ui.width(), ui.height(), Color{34, 22, 20}, Color{22, 18, 20}, Color{10, 8, 9}, Color{16, 10, 9});
        ui.fill(0, v.y(100), ui.width(), ui.height() - v.y(100), Color{0, 0, 0, 90});
        heading(ui, v, "WHO'S DRIVING?", "Each player presses a button on what they will drive with", 1);
        static const char* const kAids[] = {"ASM and TCS", "TCS only", "Off"};
        const Color white{255, 255, 255};
        for (int p = 0; p < 2; ++p) {
            const Driver& d = drivers_[size_t(p)];
            const Color c = p ? kBlue : kRed;
            const float x = 230 + float(p) * 760 + sx_ / 2, y = 270 + sy_ / 2, w = 700, h = 604;
            const float X = v.x(x), Y = v.y(y), W = v.s(w), H = v.s(h);
            ui.fill(X, Y, W, H, Color{18, 14, 15, 220});
            ui.fill(X, Y, W, v.s(4), c);
            sport_tag(ui, x + 34, y + 34, p ? "PLAYER 2" : "PLAYER 1", c);
            const PickerCar& pc = cars_[size_t(p ? custom_.car2 : custom_.car)];
            art_.car_icon(app, car_icon_name(pc), SDL_FRect{X + v.s(190), Y + v.s(78), v.s(320), v.s(180)});
            Style ns;
            ns.em = v.s(40), ns.color = kCream;
            if (const float nw = text_w(ns, pc.name), room = W - v.s(60); nw > room) ns.em *= room / nw;
            label(ui, X + W / 2 - text_w(ns, pc.name) / 2, Y + v.s(308), pc.name, ns);
            const std::string dev = !d.seated ? "Waiting\xe2\x80\xa6"
                                    : d.seat.keyboard ? p && app.input().key_drives(1, SDL_SCANCODE_I) ? "Keyboard (I J K L)" : "Keyboard"
                                                      : app.input().device_name(p);
            const std::string vals[3] = {dev, (p ? custom_.manual2 : custom_.manual) ? "Manual" : "Automatic", kAids[driver_aids(app, p)]};
            static const char* const kNames[3] = {"Controller", "Gearbox", "Driving aids"};
            for (int k = 0; k < 3; ++k) {
                const float ry = y + 338 + float(k) * 46, RX = X + v.s(60), RY = v.y(ry), RW = W - v.s(120), RH = v.s(46);
                const bool on = d.seated && !d.ready && k == d.row + 1;
                if (on) quad(ui.renderer(), RX, RY, RW, RH, with_alpha(c, 0.8f), with_alpha(c, 0.15f), with_alpha(c, 0.15f), with_alpha(c, 0.8f));
                ui.fill(RX, RY + RH - v.s(1), RW, v.s(1), kLine);
                Style ks;
                ks.em = v.s(24), ks.color = on ? white : kCream;
                label(ui, RX + v.s(22), RY + v.s(32), kNames[k], ks);
                float em = v.s(19);
                const float vw = v.s(300), vx = RX + RW - vw - v.s(6);
                float tw = ui_font::width(FontFace::Body, em, vals[k]);
                if (tw > vw - v.s(30)) em *= (vw - v.s(30)) / tw, tw = vw - v.s(30);
                ui.text_face(FontFace::Body, em, vx + vw / 2 - tw / 2, RY + v.s(30), vals[k], k == 0 && !d.seated ? kFaint : on ? white : kInk);
                if (k == 0) continue;
                hits_.add({RX, RY, RW, RH}, kHitRow, p * 10 + k - 1);
                if (!on) continue;
                ui.text_face(FontFace::Body, v.s(22), vx, RY + v.s(31), "\xe2\x80\xb9", white);
                ui.text_face(FontFace::Body, v.s(22), vx + vw - v.s(10), RY + v.s(31), "\xe2\x80\xba", white);
                hits_.add({vx - v.s(10), RY, v.s(44), RH}, kHitLeft, p * 10 + k - 1);
            }
            const float by = Y + H - v.s(74);
            if (d.ready) ui.fill(X, by, W, v.s(74), c);
            else ui.fill(X, by, W, v.s(2), c);
            Style bs;
            bs.em = v.s(36), bs.color = white;
            const std::string bar = d.ready ? "READY" : !d.seated ? "PRESS ANY BUTTON" : d.seat.keyboard ? p ? "O WHEN READY" : "ENTER WHEN READY" : Ui::expand_prompts("{Cross}") + " WHEN READY";
            label(ui, X + W / 2 - text_w(bs, bar) / 2, by + v.s(50), bar, bs);
            hits_.add({X, by, W, v.s(74)}, kHitButton, p * 10 + 9);
        }
        ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + sy_), "{Left}{Right} Change    {Triangle} Back    The race starts when both are ready", Color{214, 210, 206});
    }

    void start_custom(App& app) {
        menu::flow::GameRequest rq;
        rq.kind = menu::flow::GameRequest::Kind::StartRace;
        rq.practice = true;
        rq.page = "quickrace";
        rq.mode = "single_race";
        rq.event = rq.race_code = custom_event();
        rq.course = custom_.course;
        rq.difficulty = 1;
        rq.laps = custom_.laps;
        rq.car = car_key(cars_[size_t(custom_.car)]);
        rq.car_color = custom_.paint;
        rq.transmission = custom_.manual ? 1 : 0;
        const bool two = custom_.players == 2 && custom_.car2 >= 0 && champ_running_.empty();
        if (two) { // (Race Edition: two players on one screen)
            rq.split_screen = true, rq.split_top = custom_.split_top;
            rq.car2 = car_key(cars_[size_t(custom_.car2)]), rq.car2_color = custom_.paint2;
            rq.transmission2 = custom_.manual2 ? 1 : 0;
            rq.assist = driver_aids(app, 0), rq.assist2 = driver_aids(app, 1);
            LOG_INFO("Quick race: two players, %s and %s, %s", rq.car.c_str(), rq.car2.c_str(), rq.split_top ? "top and bottom" : "side by side");
        }
        refresh_grid_order(app);
        champ_entry_.clear();
        for (int at = 0; at < grid_.shown(); ++at) { // (in the lineup's order: with Fastest first, the grid's)
            const int k = grid_.who(grid_.opponent_row(at));
            champ_entry_.push_back(k + 1); // (a championship's entrant: the lineup's car k)
            const OpponentGrid::Car& g = grid_.car(k);
            rq.opponents.push_back(g.label);
            rq.opponent_paints.push_back(g.paint);
            rq.opponent_skills.push_back(skill_event(g.skill, g.label));
            rq.opponent_levels.push_back(g.skill);
            LOG_INFO("Quick race: opponent %d: %s, paint %d, %s (%s)", k + 1, g.label.c_str(), g.paint,
                     OpponentGrid::skill_name(g.skill, concept_), rq.opponent_skills.back().c_str());
        }
        rq.no_rubber_band = !custom_.catch_up;
        const bool own = own_time(custom_.course);
        rq.time_of_day = own ? -1.0f : race::TimeOfDay::time_hour(custom_.tod); // (ours; -1: the course's own)
        rq.time_speed = own ? 0.0f : float(race::TimeOfDay::speed_value(custom_.tod_speed));
        rq.tire_wear = dirt_course(custom_.course) ? -1 : custom_.tire_wear ? 1 : 0; // (ours)
        rq.qualifying = custom_.qualifying && !two && !dirt_course(custom_.course);
        rq.practice_minutes = 0; // (Race Edition: the weekend's practice session, removed 2026-12-20)
        rq.qualifying_minutes = custom_.qualifying_minutes;
        rq.bop = custom_.bop; // (Race Edition)
        if (multiclass_on()) rq.classes = multiclass_order(app);
        if (multiclass_on()) LOG_INFO("Quick race: multiclass, %s", classes_summary().c_str());
        // Ours: the tires. Without wear, or with Controlled tires, every car on its arcade set (road or racing, as the car
        // is; dirt courses keep the cars' dirt tires). Free choice: the plans estimated for the race under its wear rate
        // (race::WearMode): each opponent on the one its driver's strategy leaning takes (most the best; some a close
        // softer-start or fewer-stop one), the player on its own best plan (SETTING's Recommended; off, the player's own).
        rq.wear_mode = custom_.wear_mode;
        rq.lap_m = float(course_length(custom_.course)) > 0 ? float(course_length(custom_.course)) : 4000.0f;
        if (!dirt_course(custom_.course) && (rq.tire_wear != 1 || custom_.controlled_tires)) {
            rq.tire_stage = 10;
            rq.opponent_tire_stages.assign(rq.opponents.size(), 10);
            rq.tire_stage2 = 10;
        } else if (rq.tire_wear == 1) {
            rq.free_tires = true;
            const race::RaceSpec spec{race::WearMode(custom_.wear_mode), custom_.laps, rq.lap_m, custom_.course};
            auto plan_of = [&](const std::string& label, race::StrategyLeaning l) {
                const std::vector<race::RankedPlan> ranked = race::ranked_tire_plans(
                    race::race_tire_sets(db_, label, spec), spec.laps, spec.lap_m, race::two_compound_plans(spec));
                const race::TirePlan p = race::leaning_plan(ranked, l);
                std::string s = race::tire_choice_name(p.start);
                for (int st : p.stops)
                    if (st >= 0) s += ", then " + race::tire_choice_name(st);
                float secs = 0;
                for (const race::RankedPlan& r : ranked)
                    if (r.plan.start == p.start && r.plan.stops == p.stops) secs = r.seconds - ranked.front().seconds;
                LOG_INFO("Quick race: %s's plan (%s): %s, %+.1f s on the best", label.c_str(), race::strategy_leaning_name(l),
                         s.c_str(), double(secs));
                return p;
            };
            const race::TirePlan mine = plan_of(rq.car, race::StrategyLeaning::Neutral);
            rq.tire_stage = mine.start, rq.stop_stages = mine.stops;
            if (!script_plan_.empty()) {
                rq.tire_stage = script_plan_[0];
                for (size_t k = 1; k < script_plan_.size() && k <= 3; ++k) rq.stop_stages[k - 1] = script_plan_[k];
            }
            if (two) {
                const race::TirePlan theirs = plan_of(rq.car2, race::StrategyLeaning::Neutral);
                rq.tire_stage2 = theirs.start, rq.stop_stages2 = theirs.stops;
                if (!script_plan_.empty()) rq.tire_stage2 = rq.tire_stage, rq.stop_stages2 = rq.stop_stages; // (tests)
            }
            for (size_t i = 0; i < rq.opponents.size(); ++i) {
                race::TirePlan p = plan_of(rq.opponents[i], race::strategy_leaning(int(i), custom_.course, spec));
                if (i < script_opponent_plans_.size() && !script_opponent_plans_[i].empty()) { // (tests)
                    const std::vector<int>& sp = script_opponent_plans_[i];
                    p = race::TirePlan{};
                    p.start = sp[0];
                    for (size_t k = 1; k < sp.size() && k <= 3; ++k) p.stops[k - 1] = sp[k];
                }
                rq.opponent_tire_stages.push_back(p.start);
                rq.opponent_stop_stages.push_back(p.stops);
            }
        }
        rq.grid_by_power = custom_.fastest_first;
        rq.player_slot = grid_.player_place();
        if (!champ_running_.empty() && champ_at_ >= 0) { // (Race Edition: a championship's round, its points so far)
            const game::QuickChampionship& c = champ();
            rq.champ_round = c.done() + 1, rq.champ_rounds = int(c.rounds.size()), rq.champ_last = rq.champ_round == rq.champ_rounds;
            rq.champ_table.assign(std::begin(game::kChampPoints), std::end(game::kChampPoints));
            rq.champ_points.push_back(c.points_of(0));
            for (int e : champ_entry_) rq.champ_points.push_back(c.points_of(e));
            LOG_INFO("Quick race: championship \"%s\", round %d of %d", c.name.c_str(), rq.champ_round, rq.champ_rounds);
        }
        rq.big_field = true;
        LOG_INFO("Quick race: custom race at %s, %d laps, with %s%s%s%s", custom_.course.c_str(), custom_.laps, rq.car.c_str(),
                 rq.tire_wear == 1 ? (std::string(", tire wear ") + race::wear_mode_name(race::WearMode(rq.wear_mode))).c_str() : "",
                 rq.free_tires ? " (free tires)" : "",
                 rq.qualifying ? ", qualifying" : "");
        remember(app);
        (void)menu::flow::take_game_result(); // nothing stale from earlier races
        last_result_.clear();
        in_race_ = true;
        course_movie_.stop(); // (the race runs over this page: no video under it)
        app.push(make_menu_race_screen(rq));
    }

    // --- race ---------------------------------------------------------------------

    void start_race(App& app) {
        const QuickEvent& e = event();
        menu::flow::GameRequest rq;
        rq.kind = menu::flow::GameRequest::Kind::StartRace;
        rq.practice = true;
        rq.page = "quickrace";
        rq.event = rq.race_code = event_code();
        switch (e.kind) {
        case Kind::Race: rq.mode = "single_race"; break;
        case Kind::Arcade:
            rq.mode = "single_race";
            rq.difficulty = level_;
            rq.course = event_course();
            if (!concept_) // (a Concept disc's race is the car's own: no class)
                rq.car_class = e.arcade_class == "D" ? "class_dirt" : "class_" + std::string(1, char(std::tolower(e.arcade_class[0])));
            break;
        case Kind::License:
            rq.mode = "go_license";
            if (concept_) rq.course = event_course(); // (Concept's tests: the course from the test's race)
            break;
        case Kind::Machine: rq.mode = "go_machine_test"; break;
        case Kind::TimeAttack: rq.mode = "time_trial"; break;
        case Kind::Pod: // (Concept's pod race: the pod class's race, its pods as they are)
            rq.mode = "single_race";
            rq.course = event_course();
            rq.car_class = "CLASS_PODRACE";
            break;
        }
        // The test's own car: the licence test's entry 0 (empty: the race screen takes it with
        // its parts and colour), the time trial's arcade car, the pod.
        if (own_car_) rq.car = car_key(cars_[size_t(car_)]);
        else if (e.kind == Kind::TimeAttack || e.kind == Kind::Pod || (concept_ && e.kind == Kind::License)) rq.car = e.test_car;
        rq.car_color = own_car_ ? paint_ : 0;
        rq.transmission = manual_ ? 1 : 0;
        LOG_INFO("Quick race: %s (%s) with %s, paint %d, %s", e.name.c_str(), rq.event.c_str(),
                 rq.car.empty() ? "the test's car" : rq.car.c_str(), rq.car_color, manual_ ? "MT" : "AT");
        remember(app);
        (void)menu::flow::take_game_result(); // nothing stale from earlier races
        last_result_.clear();
        in_race_ = true;
        course_movie_.stop(); // (the race runs over this page: no video under it)
        app.push(make_menu_race_screen(rq));
    }

    // The race's result (posted when the race screen was left).
    void took_result(const std::optional<menu::flow::GameResult>& r) {
        last_result_.clear();
        if (!r) return;
        if (r->license_medal >= 0) {
            static const char* const kMedal[] = {"Gold", "Silver", "Bronze"};
            last_result_ = std::string("Last run: ") + kMedal[std::min(r->license_medal, 2)] + "  " + lap_time(r->total_time);
        } else if (r->mode == "go_license" || r->mode == "go_machine_test") {
            last_result_ = r->finished ? "Last run: " + lap_time(r->total_time) : "Last run: not completed";
        } else if (r->cars > 1) {
            last_result_ = r->finished ? "Last race: " + OpponentGrid::ordinal(r->position) + " of " + std::to_string(r->cars) +
                                             "   best lap " + lap_time(r->best_lap)
                                       : "Last race: retired";
        } else if (r->best_lap >= 0) {
            last_result_ = "Last run: best lap " + lap_time(r->best_lap);
        }
    }

    void remember(App& app) {
        IniDocument& cfg = app.config();
        cfg.set("quickrace", "event", rows_[size_t(row_)].custom >= 0 || rows_[size_t(row_)].champ >= 0 ? "custom" : event().id);
        // (a championship's page: its series' settings, not while a round races with its own course and laps)
        if (has_custom_ && champ_running_.empty()) write_custom(cfg, champ_at_ >= 0 ? champ_section() : std::string(kCustomSection));
        cfg.set("quickrace", "car_page", car_picker_.page_key());
        if (own_car_ && car_ >= 0) {
            cfg.set("quickrace", "car", car_key(cars_[size_t(car_)]));
            cfg.set("quickrace", "paint", std::to_string(paint_));
        }
        cfg.set("quickrace", "gearbox", manual_ ? "mt" : "at");
        cfg.set("quickrace", "level", std::to_string(level_));
        if (!arcade_course_.empty()) cfg.set("quickrace", "course", arcade_course_);
    }

    // GT3R_QUICKRACE: once, on the first frame.
    void run_script(App& app) {
        Script s = script_;
        script_.have = false;
        if (!error_.empty()) return;
        if (s.page == "tt" || s.page == "tt_replays") { // (the home menu's Time Trial; tests: its replays' list)
            open_tt(app);
            if (int k = s.car.empty() ? -1 : find_car(s.car); k >= 0) tt_car_ = k, tt_paint_ = 0; // (the car database's)
            if (!s.course.empty()) tt_course_ = s.course, tt_refresh(app);
            if (s.page == "tt_replays") tt_action(app, 4, 0, true);
            return;
        }
        if (s.page == "day" && has_custom_) { // (the home menu's Track Day; tests: its course, car, others (laps=), start)
            open_day(app);
            if (!s.course.empty()) day_.course = s.course;
            if (int k = s.car.empty() ? -1 : find_car(s.car); k >= 0) day_.car = k, day_.paint = 0;
            if (s.laps >= 0) day_.others = std::min(s.laps, OpponentGrid::kMaxCars);
            if (s.wear >= 0) day_.wear = std::min(s.wear, 2);
            if (s.place > 0) day_.on_track = s.place == 2;
            if (s.start) start_day(app);
            return;
        }
        if (has_custom_ && !s.champ.empty()) { // (tests: a championship's page; with start, its next round)
            if (s.champ == "new") s.champ = new_champ(app); // (the home menu's New championship)
            read_champs(app);
            for (const ChampEntry& e : std::vector<ChampEntry>(champs_))
                if (e.c.name == s.champ || e.section == s.champ) open_champ(app, e.section);
            if (s.start && champ_at_ >= 0) start_champ_round(app);
            return;
        }
        if (has_custom_ && (s.page == "custom" || s.page == "drivers" || s.page == "tires" || s.page == "weekend" || s.page.rfind("classmix", 0) == 0 || s.page == "classes" || s.page == "mix" || s.page == "cars" || s.page == "courses" || s.page == "layouts" || !s.race.empty() || !s.grid.empty())) {
            run_custom_script(app, s);
            return;
        }
        if (!s.event.empty()) select_event(s.event);
        if (!s.car.empty()) {
            int k = find_car(s.car);
            if (k < 0) k = find_car(base_car(s.car));
            if (k >= 0) car_ = k;
        }
        if (s.level >= 0) level_ = std::min(s.level, levels() - 1);
        if (!s.course.empty()) arcade_course_ = s.course;
        if (s.mt >= 0) manual_ = s.mt != 0;
        if (s.page.empty() && !s.start) return;
        default_car();
        if (!s.car.empty()) own_car_ = true;
        if (s.paint >= 0) paint_ = s.paint;
        page_ = Page::Setup;
        setup_sel_ = int(setup_rows().size()) - 1;
        if (s.page == "cars") setup_action(app, Row::Car, 0, true);
        if (s.page.rfind("cars:", 0) == 0) { // (tests: the car picker's page of tiles, cars:<page key>)
            car_picker_.set_page(s.page.substr(5));
            setup_action(app, Row::Car, 0, true);
            car_picker_.show_groups();
        }
        if (s.start) start_race(app);
    }

    void run_custom_script(App& app, const Script& s) {
        select_custom("");
        for (const CustomSummary& r : saved_)
            if (r.name == s.race) select_custom(r.section);
        open_custom(app);
        if (!s.course.empty()) custom_.course = s.course;
        if (s.laps > 0) custom_.laps = std::min(s.laps, kMaxLaps);
        if (s.place > 0) grid_.set_player_place(s.place - 1);
        if (int k = s.car.empty() ? -1 : grid_car(s.car); k >= 0) custom_.car = k, custom_.paint = 0;
        if (s.paint >= 0) custom_.paint = s.paint;
        if (s.mt >= 0) custom_.manual = s.mt != 0;
        if (s.catchup >= 0) custom_.catch_up = s.catchup != 0;
        if (s.order >= 0) custom_.fastest_first = s.order != 0;
        if (s.wear >= 0) custom_.tire_wear = s.wear != 0;
        if (s.qualify >= 0) custom_.qualifying = s.qualify != 0;
        if (s.ctire >= 0) custom_.controlled_tires = s.ctire != 0;
        if (s.wmode >= 0) custom_.wear_mode = std::clamp(s.wmode, 0, race::kWearModes - 1);
        if (s.players > 0) custom_.players = std::clamp(s.players, 1, 2), grid_.set_players(custom_.players);
        if (s.split >= 0) custom_.split_top = s.split != 0;
        if (int k = s.car2.empty() ? -1 : grid_car(s.car2); k >= 0) custom_.car2 = k, custom_.paint2 = 0;
        if (s.paint2 >= 0) custom_.paint2 = s.paint2;
        if (s.mt2 >= 0) custom_.manual2 = s.mt2 != 0;
        fit_wear_mode();
        script_opponent_plans_ = s.oplans;
        script_plan_ = s.plan;
        if (!s.grid.empty()) {
            grid_.set_count(int(s.grid.size()));
            for (size_t k = 0; k < s.grid.size(); ++k) grid_.set_place(int(k), s.grid[k]);
        }
        custom_defaults(app);
        if (from_home_ && !s.car.empty() && s.grid.empty()) apply_opponent_cars(app); // (the car database's: the field follows the car)
        if (!s.classes.empty()) {
            custom_.multiclass = s.classes != "off";
            custom_.by_theme = game::is_theme_key(s.classes);
            custom_.my_slot = 0;
            slot_keys() = {};
            size_t at = 0;
            for (int k = 1; k < 4 && custom_.multiclass && at <= s.classes.size(); ++k) {
                const size_t e = std::min(s.classes.find('+', at), s.classes.size());
                slot_keys()[size_t(k)] = s.classes.substr(at, e - at);
                at = e + 1;
            }
            apply_opponent_cars(app);
        }
        if (!s.ogroups.empty())
            for (const std::string_view g : split(s.ogroups, '+')) custom_.mix.groups.emplace_back(g);
        if (s.mix_even >= 0) custom_.mix.even = s.mix_even != 0;
        if (s.ocars >= 0) {
            custom_.opponent_cars = std::clamp(s.ocars, 0, kOcCount - 1);
            apply_opponent_cars(app, true);
        }
        if (s.page == "mix") open_mix(app); // (tests: the Choose opponents page)
        if (!s.save.empty()) save_race(app, s.save);
        if (s.naming) via_pad_ = s.naming == 2, begin_naming(app); // (tests: the name box; 2 with the game's keys, as a pad's)
        if (s.page == "cars") { // (tests, recordings: the car picker, on the player's car)
            for (const CustomRow& row : custom_rows())
                if (row.kind == CRow::MyCar) custom_action(app, row, 0, true);
        }
        if (s.page == "tires") page_ = Page::Tires, tires_sel_ = 2; // (tests: the Tyres page, on Wear rate)
        if (s.page.rfind("classmix", 0) == 0 && s.page.size() == 9) // (tests: a class's own page, "classmix1" .. 4)
            page_ = Page::Classes, classes_sel_ = s.page[8] - '1' + 2, open_mix(app, std::clamp(s.page[8] - '1', 0, 3));
        if (s.page == "classes") page_ = Page::Classes, classes_sel_ = 1; // (tests: the Classes page)
        if (s.page == "weekend") page_ = Page::Weekend, weekend_sel_ = 0; // (tests: the Weekend page)
        if (s.page == "courses" || s.page == "layouts") { // (tests: the course picker, on the race's course; its layouts)
            for (const CustomRow& row : custom_rows())
                if (row.kind == CRow::Course) custom_action(app, row, 0, true);
            if (s.page == "layouts") course_picker_.open_layouts();
        }
        if (s.focus_start) {
            const auto rows = custom_rows();
            for (size_t k = 0; k < rows.size(); ++k)
                if (rows[k].kind == CRow::Start) custom_sel_ = int(k);
        }
        if (s.page == "drivers") begin_custom(app); // (tests: the Who's driving page)
        if (s.start) start_custom(app);
    }

    Script script_;
    bool from_home_ = false; // opened from the home menu on one race or championship: leaving it goes back there
    bool init_ = false, in_race_ = false;
    std::string error_, last_result_;
    data::CarDatabase db_;
    std::unique_ptr<game::GtMode> gt_; // the event rules (a fresh game: never saved)
    std::vector<QuickEvent> events_;
    std::vector<Category> categories_;
    std::vector<ListRow> rows_;
    std::vector<PickerCar> cars_; // every car of the disc and the mods, then the class pages' arcade cars
    int disc_cars_ = 0;
    std::vector<std::optional<game::CarFacts>> facts_; // by car, as needed (assign_classes)
    std::vector<std::string> arcade_courses_;
    Page page_ = Page::Events;
    int row_ = 0, list_first_ = 0, setup_sel_ = 0;
    int car_ = -1, paint_ = 0, level_ = 1;
    bool concept_ = false; // a Gran Turismo Concept disc (its skills: game::concept_car_race)
    std::string order_key_; // the lineup refresh_grid_order last ordered
    Units units_{};         // the language's, as the car picker shows its figures
    bool power_hp_ = false; // the language's power unit is HP (BHP, CV), as the race's grid order reads it (FieldConfig::grid_hp)
    std::string power_unit() const { return power_hp_ ? "HP" : "PS"; }
    bool own_car_ = true, manual_ = false;
    std::string arcade_course_;
    // The custom race on the page (the last one or a saved one, in config.ini).
    struct CustomRace {
        std::string course;
        int laps = 3, car = -1, paint = 0;
        bool manual = false, catch_up = false, fastest_first = false;
        int tod = 0, tod_speed = 0; // (ours: race::TimeOfDay's named time and speed indexes)
        bool tire_wear = false, qualifying = false;
        // (ours: an endurance race's tire wear; GT mode's QUALIFY first; with tire wear every car on its arcade tires, or free
        // choice, the opponents' own or the player's)
        bool controlled_tires = true;
        int wear_mode = 0; // (ours: race::WearMode)
        int opponent_cars = 0; // (ours: Opponents vehicle, kOpponentCarKeys: any car, the player's car's class, theme, both, model)
        game::OpponentMix mix; // (Race Edition: Custom's opponents: the classes and mods they are from)
        bool bop = true;       // (Race Edition: each car's balance of performance in its class, game/race_classes.h)
        // (Race Edition: a multiclass race, race/multiclass.h: up to four groups, race classes or themes (`by_theme`), in four
        // slots each; the player in its car's, `my_slot` the slot its group takes when no slot has it)
        bool multiclass = false, by_theme = false;
        int my_slot = 0;
        // (Race Edition: a race weekend's sessions: practice's minutes, 0 none; qualifying's, 0 untimed, with `qualifying`)
        int practice_minutes = 0, qualifying_minutes = 0;
        std::array<std::string, 4> class_slots{}, theme_slots{};
        // (Race Edition: two players on one screen: player 2's car and gearbox; each one's aids, driver_aids, -1 the options')
        int players = 1, car2 = -1, paint2 = 0;
        bool split_top = true, manual2 = false;
        std::array<int, 2> aids{-1, -1};
    };
    // Race Edition: class and theme are the cars' Race Edition flags (game/race_classes.h); a car without them (a mod car
    // without a class) goes by GT3's class letter for Same class, and by Any for Same theme.
    static constexpr int kOcAny = 0, kOcClass = 1, kOcTheme = 2, kOcClassTheme = 3, kOcModel = 4, kOcCustom = 5, kOcCount = 6;
    static constexpr const char* kOpponentCarKeys[] = {"any", "class", "theme", "class_theme", "model", "custom"};
    static constexpr const char* kOpponentCarNames[] = {"Any", "Same class", "Same theme", "Class & theme", "Same model", "Custom"};
    // The lineup as chosen before Opponents vehicle last left Any (back as it was when it returns to Any).
    u32 mix_seed_ = 0; // the mix of the opponents' cars (apply_opponent_cars)
    bool has_custom_ = false; // (a disc without the arcade's races has none)
    CustomRace custom_;
    std::vector<int> script_plan_; // (tests: GT3R_QUICKRACE plan=)
    std::vector<std::vector<int>> script_opponent_plans_; // (tests: GT3R_QUICKRACE oplan=)
    OpponentGrid grid_;
    std::vector<PickerCourse> courses_;
    std::map<std::string, int> grid_limits_; // by course (course_grid_limit)
    int custom_sel_ = 0;
    sport::View sv_;          // the custom race page's design space (sport_look.h), this frame
    float sx_ = 0, sy_ = 0;   // the window's extra width and height in design units (21:9, 16:10)
    sport::Shard cur_;        // its cursor
    int cur_sel_ = -1;        // the row the cursor went to
    float frame_dt_ = 0;      // seconds since the last update
    int picking_ = kSetupCar;                // what the car page is choosing
    CustomSummary last_custom_;
    std::vector<CustomSummary> saved_;
    std::string saved_section_, saved_name_; // the saved race on the page ("" = none)
    bool delete_armed_ = false;
    bool naming_ = false;                    // typing a saved race's name
    bool renaming_ = false;                  // ... a new one for the race on the page (else Save race)
    bool via_pad_ = false;                   // the last input was a controller's (the name typed on the game's keys)
    std::string name_text_;
    TextKeyboard name_keyboard_;             // in a headset, on a phone or tablet
    PointerInput name_pointer_;
    PointerInput pointer_; // the list, the setup and the custom race (the pickers have their own)
    HitList hits_;
    bool list_drag_ = false;
    int drag_first_ = 0;
    float grid_scroll_ = 0, drag_scroll_ = 0; // the custom race's lineup: scrolled by (UI units), when a drag began
    bool grid_drag_ = false;   // the list's first row when a drag began
    PickerArt art_;
    Gt4CourseMovie course_movie_; // the course card's video, for a GT4 course
    CarPicker car_picker_;
    CoursePicker course_picker_;
    CarTurntable turntable_;
};

} // namespace

std::unique_ptr<Screen> make_quick_race_screen(const std::string& request) {
    return std::make_unique<QuickRaceScreen>(request);
}

GT3R_REGISTER_PLAYER_SCREEN(quick_race, "quickrace", "Quick race",
                            "Your own custom race, or any event of the game with any car: nothing to unlock.",
                            1, [] { return std::make_unique<QuickRaceScreen>(); });

} // namespace gt3r
