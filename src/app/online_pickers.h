#pragma once

// The online lobby's car and course pickers (docs/dev/ONLINE.md "Pickers"), after
// GT3's arcade pickers with the disc's own art:
//
//   Car: a maker page (GT Mode's dealers: the makers' logos and flags by region, as
//   cd/cd_<region> shows them; the GT Mode garage first) or a class page (the arcade's
//   classes C, B, A, S and rally cars with ar/select_class's logos, then the garage), then
//   the group's cars as the arcade car page shows them: the strip of "<car>_mini" icons
//   (ar/select_car), the car turning in the arcade showroom (menu/showroom_single.fbi, the
//   page's reflection map) and the paint column with each paint's colour and name
//   (carcolor.db / carcolor.sdb). With an `allowed` test (the lobby's rules) the pages can
//   list only the cars allowed. Opened on a car, the car page's back leaves the picker; a car page
//   reached from the maker or class page goes back there. Either way a button above the colours
//   goes to that page (Up from the first colour, or Circle).
//   Course: the arcade course page: the course's still behind (stream/course.ipic),
//   its logo and map, the strip of "<course>_mini" icons.
//
// Entries without disc art (courses the arcade lists lack, mod cars outside arcade
// mode) are drawn as text.
//
// Pointer input (mouse, touch, the VR pointer; the owner forwards Screen::on_event to
// event()): the maker / class tiles focus under a hovering pointer and open on a click; a
// click on a strip icon moves the cursor there and a second chooses (as the arcade pickers);
// the wheel and drags move along the strip; the paint chips, the strip's arrows, the tabs
// and the footer's actions are buttons; the right button goes back.

#include "app/menu_widgets.h"
#include "app/text_keyboard.h"
#include "app/online_lobby.h"
#include "app/ui.h"
#include "base/edition.h"
#include "game/course_groups.h"
#include "base/bytes.h"

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_render.h>

#include "video/movie_player.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace gt3r {

class App;
class Vfs;
namespace data {
class CarDatabase;
struct ModCar;
}
namespace game {
struct CarFacts;
class GtData;
}

struct PickerCar {
    std::string label, name, model;
    int garage = -1; // GT Mode garage index (the car with its parts and settings)
    bool mod = false;
    std::string maker; // database maker ("NISSAN"); garage cars are listed under the garage
    int paint = 0;     // garage cars: their own paint
    std::string wheel; // garage cars: the fitted wheel ("" = stock)
    // Arcade class cars: the arcade car (table 35 label; `label` is its base car), listed
    // only on the class page.
    std::string arcade;
    int arcade_class = 0;   // the class page it is on, 1..5 (game::arcade_class_tag); 0 = none
    std::string class_text; // its class on the car page ("Class A, 4.6 kg/PS"); "" = none shown
};

// What follows a mod car's name in the car lists: " (<tag>)", its file's [car] tag ("GT4"), else " (mod)".
std::string mod_car_suffix(const data::ModCar* m);

// A car's id on a list, in config files and in a race request: an arcade car's label, else its car's.
inline const std::string& car_key(const PickerCar& c) { return c.arcade.empty() ? c.label : c.arcade; }

// How many cars a course's start grid holds (its road's grid slots, as the race reads them), 0 when it cannot be read.
int course_grid_size(const Vfs& vfs, const std::string& course);
// The most cars one of our own races (Quick race's custom race, mod events, online) holds on a course: kMaxFieldCars where
// the course has a start grid and racing lines (the places past its grid are made along its main line,
// race::FieldConfig::made_grid), else its grid's slots; 0 when it cannot be read.
constexpr int kMaxFieldCars = 32;
int course_field_size(const Vfs& vfs, const std::string& course);
// Whether a course's stop line has the pit box a free practice starts from (Track Day; the dirt courses and a few others have none).
bool course_has_pit_box(const Vfs& vfs, const std::string& course);
// Whether a course has a time of day of its own, which no setting changes (Laguna, Route 5, Hong Kong ...: the race's own rule,
// RaceScreen's setup); race/time_of_day.h can change the others'.
bool course_own_time(const Vfs& vfs, const std::string& course);

// The arcade's class lists added to `cars` (the car page's classes: the cars as the arcade races them), every car of them,
// nothing locked. Labels this disc's region lacks cannot be built and are left out.
void add_arcade_cars(App& app, const data::CarDatabase& db, const game::GtData& gd, std::vector<PickerCar>& cars);
// The car page's classes for a course: every car on the class page of its class (game::car_class: its class list's, else by
// weight per power, a rally car on dirt), each car once: the stock car of an arcade car is there as that arcade car (and
// under its maker). `facts(i)`: car i's.
void assign_car_classes(std::vector<PickerCar>& cars, bool dirt, const std::function<const game::CarFacts&(int)>& facts);

using PickerCourse = LobbyCourse;

struct PaintInfo {
    u32 rgb = 0; // bytes R, G, B
    std::string name;
};

// The disc art the lobby and the pickers draw, uploaded on first use.
class PickerArt {
public:
    // The disc's pictures, read (not uploaded): any thread; one set serves every PickerArt (app/menu_data.h).
    static std::shared_ptr<void> read(Vfs& vfs, std::string lang);

    PickerArt();
    ~PickerArt();
    PickerArt(const PickerArt&) = delete;
    PickerArt& operator=(const PickerArt&) = delete;
    // Rectangles in UI units; the art is fitted (aspect kept) and centred. False when
    // there is no art for the name.
    bool car_icon(App& app, const std::string& car, const SDL_FRect& dst, float alpha = 1, float bright = 1);
    bool has_car_icon(App& app, const std::string& car);
    // The maker's logo from GT Mode's dealers (a tuner's from the tune shop).
    bool maker_logo(App& app, const std::string& maker, const SDL_FRect& dst, float alpha = 1);
    // The dealer region of a maker (0 Japan, 1 USA, 2 Germany, ... as GT Mode lists them;
    // -1 = none) and the region's flag.
    int maker_region(App& app, const std::string& maker);
    // The region's name ("Germany"; "" unknown).
    std::string region_name(App& app, int region);
    bool region_flag(App& app, int region, const SDL_FRect& dst, float alpha = 1);
    bool course_icon(App& app, const std::string& course, const SDL_FRect& dst, float alpha = 1);
    bool course_map(App& app, const std::string& course, const SDL_FRect& dst, float alpha = 1);
    bool course_logo(App& app, const std::string& course, const SDL_FRect& dst, float alpha = 1);
    // The course's still (640 x 448) filling `dst`, cropped to its aspect when `cover`.
    bool course_still(App& app, const std::string& course, const SDL_FRect& dst, bool cover, float alpha = 1);
    // The course has no picture of its own (a mod's): course_still shows GT3's logo on white. The logo itself: draws it.
    bool logo_course(App& app, const std::string& course);
    bool gt3_logo(App& app, const SDL_FRect& dst, float alpha = 1);
    // The arcade class page's logo of class 1..5 (game::arcade_class_tag), 0 = the home garage.
    bool class_logo(App& app, int cls, const SDL_FRect& dst, float alpha = 1);
    // The arcade car page's showroom reflection map (its "car" element image), or null.
    struct Image {
        u32 width = 0, height = 0;
        const std::vector<u32>* rgba = nullptr;
    };
    Image reflection_map(App& app);

private:
    struct Art;
    struct Ref;
    void load(App& app);
    bool draw_ref(App& app, const Ref* r, const SDL_FRect& dst, float alpha, float bright = 1);
    SDL_Texture* texture(App& app, int scene, int image);
    SDL_Texture* mod_car_icon(App& app, const std::string& car);

    bool loaded_ = false;
    std::shared_ptr<Art> art_; // (the disc's: every screen's the same, read once)
    std::map<std::pair<int, int>, SDL_Texture*> textures_;
    std::map<std::string, SDL_Texture*> stills_;
    std::map<std::string, SDL_Texture*> mod_icons_; // mod cars' strip pictures, by label
};

// A car turning in the arcade showroom, drawn into a rectangle of the UI.
class CarTurntable {
public:
    CarTurntable();
    ~CarTurntable();
    CarTurntable(const CarTurntable&) = delete;
    CarTurntable& operator=(const CarTurntable&) = delete;
    // Shows `car` (database label) with paint index `paint`; the model loads once the
    // choice has rested a few frames (as the original's showroom waits for its load).
    // Returns false while the model is loading or when a 3D preview is unavailable.
    bool draw(App& app, const SDL_FRect& dst, const data::CarDatabase& db, const PickerCar& car, int paint,
              PickerArt& art);

private:
    struct State;
    std::unique_ptr<State> s_;
};

namespace sport { struct View; }
class CarPicker {
public:
    CarPicker();
    ~CarPicker();
    enum class Result { None, Chosen, Cancelled };
    // `art`, `cars` and `db` must outlive the picker while it is open. `note(i, paint)` gives a
    // warning for a car (the lobby's rules), "" when fine. `allowed(i)` (optional): whether the
    // car may be chosen; the pages then offer to list only those.
    void open(App& app, PickerArt& art, const data::CarDatabase& db, const std::vector<PickerCar>& cars, int selected,
              int paint, std::function<std::string(int, int)> note, std::function<bool(int)> allowed = {});
    // The cars' database, for paints() before the picker is opened.
    void set_database(const data::CarDatabase& db) { db_ = &db; }
    Result update(App& app);
    void render(App& app, Ui& ui);
    void event(const SDL_Event& e) { pointer_.event(e); }
    // The same with the search (Gran Turismo 3: Sport's look alone): what is typed goes to its box.
    void event(App& app, const SDL_Event& e);
    bool keyboard_open() const { return keyboard_.is_open(); } // (the game's keys: laid out in the 640 x 360 space)
    bool clickable(float x, float y) const { return keyboard_.is_open() ? keyboard_.clickable(x, y) : hits_.at(x, y) != nullptr; } // Screen::clickable
    // The cars allowed changed (the lobby's rules or course): lists them again.
    void refresh(App& app) {
        if (cars_) regroup(app);
    }
    void show_groups() { in_group_ = false; } // the maker / class page instead of the car's own
    int car() const { return car_; }
    int paint() const { return paint_; }
    // The page of tiles: makers, the arcade's classes, or (Race Edition, game/race_classes.h) the race classes or
    // themes; only the allowed cars. Kept between opens; page_key() / set_page() name it in a config.
    enum View { kMakers, kClasses, kRaceClasses, kThemes, kViews };
    int view() const { return view_; }
    const char* page_key() const;
    void set_page(const std::string& key);
    bool allowed_only() const { return allowed_only_; }
    void set_allowed_only(bool on) { allowed_only_ = on; }
    // Only the allowed cars, with no way to show the others (Quick race: a multiclass race's class or theme, `label` its
    // name, shown over the pages); "" lifts it (allowed only as it was before).
    void lock_filter(std::string label) {
        if (!label.empty() && lock_label_.empty()) unlocked_only_ = allowed_only_;
        if (label.empty() && !lock_label_.empty()) allowed_only_ = unlocked_only_;
        lock_label_ = std::move(label);
        if (!lock_label_.empty()) allowed_only_ = true;
    }

    // Race Edition: drawn in Gran Turismo 3: Sport's look (app/sport_look.h, over the home menu), `context` the heading's
    // line ("Custom race > Your car").
    void set_sport(bool on, std::string context = {}) { sport_ = on, sport_context_ = std::move(context); }

    // The paints of a car: its own for a garage car, else its model's list (one unnamed
    // grey paint when unknown).
    std::vector<PaintInfo> paints(App& app, const PickerCar& c) const;

private:
    struct Group {
        std::string maker, title; // maker "" = the garage (or a class)
        std::vector<int> cars;    // indices into cars_
        int region = -1;          // dealer region (PickerArt::maker_region)
        int cls = -1;             // class page: 1..5, 0 = the garage; -1 on the maker page
        std::string sub;          // race class / theme pages: the line under the name ("Road", "Road S-C")
        int tone = -1;            // race class / theme pages: the tile's stripe (a class group, kTones)
    };
    enum Hit { kTile, kTab, kFilter, kStrip, kStripArrow, kPaint, kGroupsButton, kFooter, kSearch, kFound };
    enum Footer { kChoose, kBack, kToggleFilter, kSwitchView, kGroups, kSwitchViewBack };
    void build_groups(App& app);
    void build_mod_groups(const std::function<bool(size_t)>& listed);
    // Rebuilds the groups (view or filter changed) and finds the focused car again.
    void regroup(App& app);
    void enter_group(int g, int pos);
    bool filtering() const { return allowed_ && allowed_only_; }
    void set_pos(App& app, int pos);
    void set_paint(App& app, int paint);
    Result pointer_actions(App& app);
    Result footer_action(App& app, int which);
    void render_groups(App& app, Ui& ui);
    void render_cars(App& app, Ui& ui);
    void render_tabs(App& app, Ui& ui, float y);
    // The car's facts as the car page lists them (label, value).
    std::vector<std::pair<std::string, std::string>> specs(App& app, const PickerCar& c) const;
    // Gran Turismo 3: Sport's look (set_sport).
    void render_sport_groups(App& app, Ui& ui);
    void render_sport_cars(App& app, Ui& ui);
    // The search (Square, or a click on its box): every car the pages list whose name, maker, class, theme or mod has all the
    // words. Its results take the tiles' place while there is something in the box; one opens on the car page, among them.
    bool can_search() const { return sport_ && (!allowed_ || !lock_label_.empty()); } // (Square is the lobby's switch else)
    void begin_search(App& app);
    void end_search(App& app, bool keep);
    void find_cars();
    Result update_found(App& app);
    void open_found(App& app, int i);
    void render_search_box(Ui& ui, const sport::View& v, float x, float y, float w);
    void render_found(App& app, Ui& ui, const sport::View& v, float sx, float sy);
    std::string search_;                // what is in the box
    bool typing_ = false, via_pad_ = false;
    TextKeyboard keyboard_;
    PointerInput key_pointer_;
    std::vector<std::string> keys_;     // what the search looks in, by car ("": not listed)
    Group found_;                       // the results
    int found_sel_ = 0;
    float found_scroll_ = 0;
    bool from_search_ = false;          // the car page shows found_, not a group's cars
    int frame_ = 0;
    std::string script_;                // (tests, recordings) GT3R_CAR_SEARCH=<text>: typed into the box a letter at a time ("#": the game's keys open)
    const Group& group() const { return from_search_ ? found_ : groups_[size_t(group_)]; }
    int sport_vertical(int from, int v) const; // the tile a row up or down (the rows break at each heading)
    std::string lock_label_; // lock_filter
    bool unlocked_only_ = false;
    bool sport_ = false;
    std::string sport_context_;
    std::vector<std::pair<int, int>> sport_tiles_; // each tile's row and column as last drawn
    float sport_scroll_ = 0, sport_strip_ = 0, sport_paints_y_ = 0; // eased (design units)
    float sport_step_ = 0;                                         // the strip's step (UI units)
    UiRect sport_paint_box_{}, sport_strip_box_{};                 // UI units
    u64 sport_tick_ = 0;

    const data::CarDatabase* db_ = nullptr;
    const std::vector<PickerCar>* cars_ = nullptr;
    std::function<std::string(int, int)> note_;
    std::function<bool(int)> allowed_;
    std::vector<Group> groups_;
    int view_ = kMakers;
    bool allowed_only_ = true;
    bool has_classes_ = false; // a car in a class list: the class page is offered
    bool has_race_ = false;    // a car with a Race Edition class: its class and theme pages are offered
    bool offered(int view) const {
        return view == kMakers || (view == kClasses ? has_classes_ && edition::kArcadeClasses : view < kViews && has_race_);
    }
    void step_view(int d); // the next page offered (d: +1 / -1)
    void build_race_groups(const std::function<bool(size_t)>& listed);
    bool in_group_ = false;
    bool from_groups_ = false; // the car page was reached from the maker / class page: back returns there (else it leaves)
    bool on_groups_button_ = false; // the pad's cursor is on the button above the colours
    int group_ = 0, pos_ = 0; // focused group, focused car within it
    int car_ = 0, paint_ = 0;
    int group_scroll_ = 0;  // first row of tiles shown
    float strip_x_ = 0;     // eased strip scroll (UI units)
    float paint_y_ = 0;     // eased paint column scroll (slots)
    int pulse_ = 0;         // frames since the last move (the focused icon's pulse)
    int drag_pos_ = -1;     // the strip's position when a drag along it began (-1: no drag)
    float wheel_ = 0;       // mouse wheel steps not yet used (trackpads scroll in fractions)
    PickerArt* art_ = nullptr;
    CarTurntable turntable_;
    PointerInput pointer_;
    HitList hits_;
};

// A GT4 course's video from the player's GT4 disc (gt4::course_movie), looped and silent: the course page's background,
// the race page's course card. Drawn each frame it shows; a frame it was not drawn in (end_frame) stops it.
class Gt4CourseMovie {
public:
    // Draws `label`'s video covering `dst` (clipped to it), at `alpha`; false when there is none to draw yet (not a GT4
    // course, no disc, its first picture not decoded). `start`: whether a video not yet playing may start now (the
    // picker waits for its selection to settle).
    bool draw(App& app, const std::string& label, const SDL_FRect& dst, float alpha, bool start = true);
    void end_frame();
    void stop();

private:
    std::unique_ptr<video::MoviePlayer> player_;
    std::string label_;
    bool drawn_ = false;
};

class CoursePicker {
public:
    enum class Result { None, Chosen, Cancelled };
    // `length_m(label)`: the course length in metres (0 = unknown).
    void open(const std::vector<PickerCourse>& courses, int selected, std::function<u32(const std::string&)> length_m);
    Result update(App& app);
    void render(App& app, Ui& ui, PickerArt& art);
    void event(const SDL_Event& e) { pointer_.event(e); }
    bool clickable(float x, float y) const { return hits_.at(x, y) != nullptr; } // Screen::clickable
    int course() const { return sel_; }
    // (Tests) the layouts' page of the course's track, as Cross on it would open.
    void open_layouts() {
        if (grouped() && level_ == 0 && tracks_[size_t(track_)].layouts.size() > 1) {
            level_ = 1;
            const std::vector<int>& l = tracks_[size_t(track_)].layouts;
            focus_ = int(std::find(l.begin(), l.end(), sel_) - l.begin());
        }
    }
    // The header's hint and the footer's way back.
    void set_labels(std::string hint, std::string back) { hint_ = std::move(hint), back_ = std::move(back); }
    // Race Edition: Gran Turismo 3: Sport's look (CarPicker::set_sport).
    void set_sport(bool on, std::string context = {}) { sport_ = on, sport_context_ = std::move(context); }

private:
    enum Hit { kStrip, kStripArrow, kFooter, kTab };
    void select(App& app, int to);
    Result update_input(App& app);
    // Race Edition: the courses by game (tabs) and track, each track's layouts on a page of their own
    // (game/course_groups.h). Without it (the lobby's picker) the strip is every course and level_ is 1.
    bool grouped() const { return sport_ && !tracks_.empty(); }
    std::vector<int> items() const; // the strip: level 0 the tab's tracks (tracks_), level 1 courses
    int shown() const;              // the course the page shows
    void move(App& app, int to);    // the strip's focus
    Result activate(App& app);      // Cross on the focus
    void set_tab(App& app, int tab);
    // The GT4 tab while there is no GT4 disc: it offers to add one (lit: Cross opens the file dialog).
    bool offers_gt4(App& app) const;
    bool offer_lit_ = false;
    std::vector<game::CourseTrack> tracks_;
    int level_ = 1, tab_ = 0, track_ = 0, focus_ = 0;
    void render_sport(App& app, Ui& ui, PickerArt& art);
    Gt4CourseMovie movie_; // a GT4 course's video behind its page
    bool sport_ = false;
    std::string sport_context_;
    float sport_strip_ = 0, sport_step_ = 0;
    u64 sport_tick_ = 0;
    std::map<std::string, int> grid_sizes_; // course_field_size, by course
    const std::vector<PickerCourse>* courses_ = nullptr;
    std::function<u32(const std::string&)> length_m_;
    std::string hint_ = "The host chooses the course", back_ = "{Triangle}: back to the lobby";
    int sel_ = 0, prev_ = -1;
    float strip_x_ = 0;
    int pulse_ = 0, fade_ = 0; // frames since the last move
    int drag_sel_ = -1;        // the selection when a drag along the strip began
    float wheel_ = 0;
    PointerInput pointer_;
    HitList hits_;
};

// The name of a car's strip icon ("<name>_mini" on ar/select_car): an arcade car's picture
// (GtData::ArcadeCar::image), else its label.
std::string car_icon_name(const PickerCar& c);

// Plays a named menu sound effect (sound/se.inf: "cursor", "ok", "cancel", "disable")
// when the menu SE option is on.
void picker_sound(App& app, const char* name);


} // namespace gt3r
