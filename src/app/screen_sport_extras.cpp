// The Extras tab's Car database, Jukebox and Replays in Gran Turismo 3: Sport's look (mockups approved 2026-12-27).
//
// Car database: every car, by maker, race class or theme; the chosen one turning beside its class, balance, main
// specifications and power curve, and straight into a race or a time trial. The older page with GT Mode's data and the
// exports (screen_database.cpp) and the older jukebox (screen_jukebox.cpp) are developer tools.

#include "app/app.h"
#include "app/online_pickers.h"
#include "app/screen_registry.h"
#include "app/screen_race.h"
#include "app/sport_widgets.h"
#include "app/text_keyboard.h"
#include "base/log.h"
#include "formats/bgm_index.h"
#include "formats/text/charset.h"
#include "game/data/car_database.h"
#include "game/course_groups.h"
#include "game/net_car.h"
#include "game/race_classes.h"
#include "race/exact_setup.h"
#include "race/replay_library.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <map>
#include <memory>
#include <set>
#include <utility>

namespace gt3r {

namespace {

using namespace sport;

constexpr int kExtrasTab = 6; // (the home menu's tabs)
constexpr const char* kDot = " \xc2\xb7 ";

std::string fmt(const char* f, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

text::JisTable disc_letters(App& app) {
    if (auto f = app.vfs()->read("font/jis2uni.dat")) {
        try {
            return text::JisTable::parse(*f);
        } catch (const std::exception&) {
        }
    }
    return {};
}
// Game text in the letters these pages' fonts have.
std::string latin(const std::string& s, const text::JisTable& jis) {
    std::string out;
    for (char32_t c : text::decode_game_text(ByteSpan(reinterpret_cast<const u8*>(s.data()), s.size()), jis.empty() ? nullptr : &jis)) {
        if (c >= 0x20 && c < 0x7F) out += char(c);
        else if (c >= 0xFF01 && c <= 0xFF5E) out += char(c - 0xFEE0);
        else if (c == 0x30FB || c == 0x2010 || c == 0x2212 || c == 0x2015) out += '-';
        else if (c == 0x3000) out += ' ';
        else out += '?';
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// What the pages share: the design space, the pointer, the hits and the cursor.
class ExtrasPage : public Screen {
public:
    bool adaptive_ui() const override { return true; }
    TouchLayout touch_layout() const override { return TouchLayout::None; } // (tapped directly)
    bool clickable(float x, float y) const override { return hits_.at(x, y) != nullptr; }
    void on_event(App&, const SDL_Event& e) override { pointer_.event(e); }

protected:
    void begin(App& app, Ui& ui) {
        ui.clear();
        hits_.clear();
        g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
        v_ = fit_view(ui, &ex_, &ey_);
        page_back(app, ui, v_, dt_, kExtrasTab);
    }
    bool hover(const UiRect& d) const {
        float x, y;
        return pointer_.hover_pos(x, y) && window_rect(v_, d).contains(x, y);
    }
    void add_button(Ui& ui, const UiRect& d, std::string_view s, bool main, int id) {
        button(ui, v_, d, s, main, hover(d));
        hits_.add(window_rect(v_, d), id);
    }
    // The cursor on row `sel` at `d`; `key`: what the row stands for (it springs to another, but not to another list's).
    void cursor(Ui& ui, const UiRect& d, int sel, int list) {
        if (sel != cur_sel_ || list != cur_list_ || std::abs(d.y - cur_y_) > 0.5f)
            cur_.to(d.x + 4, d.y + 2, d.w - 8, d.h - 4, 0, u32(sel + 1) * 2654435761u, cur_list_ == list);
        cur_sel_ = sel, cur_list_ = list, cur_y_ = d.y;
        cur_.step(std::min(dt_, 0.05f));
        cur_.draw(ui.renderer(), v_, 1);
    }
    void scroll_mark(Ui& ui, const UiRect& d, int count, int shown, int first) {
        if (count <= shown) return;
        const float h = std::max(30.0f, d.h * float(shown) / float(count)), y = d.y + (d.h - h) * float(first) / float(count - shown);
        ui.fill(v_.x(d.x + d.w - 5), v_.y(y), v_.s(4), v_.s(h), Color{255, 255, 255, 70});
    }

    View v_;
    float ex_ = 0, ey_ = 0, dt_ = 0, wheel_ = 0;
    HitList hits_;
    PointerInput pointer_;

private:
    Shard cur_;
    int cur_sel_ = -1, cur_list_ = -1;
    float cur_y_ = 0;
};

// --- Car database --------------------------------------------------------------------------------------------------

class CarsPage : public ExtrasPage {
public:
    void update(App& app, double dt) override {
        dt_ = float(dt);
        menu_music(app, dt);
        if (!loaded_) load(app);
        const MenuInput& m = app.menu();
        if (cars_.empty()) {
            pointer_.take();
            if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) app.pop();
            return;
        }
        if (pointer(app)) return;
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) return leave(app);
        if (m.pressed(PadButton::L1)) set_tab(app, (s_tab + kTabs - 1) % kTabs);
        if (m.pressed(PadButton::R1)) set_tab(app, (s_tab + 1) % kTabs);
        if (const int h = m.horizontal()) {
            if (groups_.size() > 1) set_group(app, h);
            else step(app, h * 10);
        }
        if (const int k = m.vertical()) step(app, k);
        if (m.pressed(PadButton::Cross)) return go(app, "page=custom,focus=start,car=");
        if (m.pressed(PadButton::Square)) return go(app, "page=tt,car=");
    }

    void render(App& app, Ui& ui) override {
        if (!loaded_) load(app);
        begin(app, ui);
        heading(ui, v_, "CAR DATABASE", fmt("Extras \xe2\x80\xba %zu cars", cars_.size()), 1);
        if (cars_.empty()) {
            body(ui, v_, FontFace::Body, 26, 60, 400, error_, kInk);
            prompts(ui, v_, ey_, "{Triangle} Back");
            return;
        }
        tabs(ui, v_, 254, {"ALL CARS", "MAKERS", "RACE CLASSES", "THEMES"}, s_tab, hits_, kTab);
        render_list(app, ui);
        render_car(app, ui);
        prompts(ui, v_, ey_, std::string("{Up/Down} Car    {Left/Right} ") + (s_tab == kAll ? "10 cars" : s_tab == kMakers ? "Maker" : s_tab == kClassTab ? "Class" : "Theme") +
                                 "    {L1} {R1} Tab    {Cross} Race this car    {Square} Time trial    {Triangle} Back");
    }

private:
    enum Tab { kAll, kMakers, kClassTab, kThemeTab, kTabs };
    enum Hit { kTab = 1, kGroupPrev, kGroupNext, kRow, kRace, kTrial };
    struct Entry {
        PickerCar car;
        std::string name, maker, class_id, theme_id, pack, suffix; // suffix: "GT4", "mod", "" the disc's
        u16 year = 0, power = 0;
        s16 ballast = 0;
        u16 power_pm = 1000;
    };
    struct Group {
        std::string name;
        std::vector<int> cars;
    };

    static constexpr float kListX = 44, kListW = 640, kListY = 350, kRowH = 72, kCarX = 712, kCarY = 214;
    int rows() const { return std::max(1, int((1080 + ey_ - 82 - kListY) / kRowH)); }

    void load(App& app) {
        loaded_ = true;
        if (app.vfs()) units_ = language_units(app.vfs()->language());
        if (!app.vfs()) return;
        if (!db_.load(*app.vfs())) {
            error_ = db_.player_error();
            return;
        }
        const text::JisTable jis = disc_letters(app);
        auto ascii = [&](const std::string& s) { return latin(s, jis); };
        const game::RaceClasses& classes = game::race_classes();
        for (const data::Car& c : db_.cars()) {
            const std::string model = db_.model_of(c);
            if (c.label.rfind("sample", 0) == 0 || model.empty() || !app.vfs()->exists("cars/day/" + model)) continue; // (as the races list them)
            const data::ModCar* mod = db_.mod_car(c.label);
            Entry e;
            e.car = {c.label, {}, model, -1, mod != nullptr, c.maker, 0, {}, {}, 0, {}};
            e.name = ascii(c.latin_name.empty() ? c.name : c.latin_name);
            if (e.name.empty()) e.name = c.label;
            e.car.name = e.name;
            e.maker = ascii(c.maker);
            if (e.maker == "-") e.maker.clear();
            if (mod) {
                const std::string s = mod_car_suffix(mod); // " (GT4)"
                e.suffix = s.size() > 3 ? s.substr(2, s.size() - 3) : "mod";
            }
            const data::CarDatabase::Summary sm = db_.summarize(c);
            e.year = sm.year, e.power = sm.power_ps;
            if (const game::CarClassEntry* k = classes.car(c.label))
                e.class_id = k->class_id, e.theme_id = k->theme_id, e.pack = k->pack, e.ballast = k->ballast_kg, e.power_pm = k->power_pm;
            cars_.push_back(std::move(e));
        }
        std::sort(cars_.begin(), cars_.end(), [](const Entry& a, const Entry& b) {
            if (a.maker.empty() != b.maker.empty()) return b.maker.empty(); // (those without a maker last)
            const std::string x = capitals(a.maker), y = capitals(b.maker);
            if (x != y) return x < y;
            return a.name != b.name ? a.name < b.name : a.car.label < b.car.label;
        });
        build(app);
    }

    // The tab's groups; the car kept, in the first group that has it.
    void build(App&) {
        groups_.clear();
        auto put = [&](const std::string& name, auto&& of) {
            Group g{name, {}};
            for (size_t i = 0; i < cars_.size(); ++i)
                if (of(cars_[i])) g.cars.push_back(int(i));
            if (!g.cars.empty()) groups_.push_back(std::move(g));
        };
        const game::RaceClasses& rc = game::race_classes();
        if (s_tab == kMakers || s_tab == kClassTab || s_tab == kThemeTab) // (each mod's cars: a group of its own)
            for (const game::RaceClass& k : rc.classes())
                if (k.group == "mod") put(k.name, [&](const Entry& e) { return e.pack == k.id; });
        if (s_tab == kMakers) {
            std::vector<std::string> names;
            for (const Entry& e : cars_)
                if (e.pack.empty() && std::find(names.begin(), names.end(), e.maker) == names.end()) names.push_back(e.maker);
            for (const std::string& n : names) put(n.empty() ? "Other cars" : n, [&](const Entry& e) { return e.pack.empty() && e.maker == n; });
        } else if (s_tab == kClassTab) {
            for (const game::RaceClass& k : rc.classes())
                if (k.group != "mod") put(k.name, [&](const Entry& e) { return e.class_id == k.id; });
        } else if (s_tab == kThemeTab) { // (a race car's theme is its series: listed with the classes)
            for (const game::RaceTheme& t : rc.themes()) put(t.name, [&](const Entry& e) { return e.theme_id == t.id; });
        }
        if (groups_.empty()) put("", [](const Entry&) { return true; });
        group_ = pos_ = 0;
        for (size_t g = 0; g < groups_.size(); ++g) {
            const auto& c = groups_[g].cars;
            const auto it = std::find_if(c.begin(), c.end(), [&](int i) { return cars_[size_t(i)].car.label == s_car; });
            if (it == c.end()) continue;
            group_ = int(g), pos_ = int(it - c.begin());
            break;
        }
        first_ = std::max(0, pos_ - 4);
        settle(true);
    }
    const std::vector<int>& list() const { return groups_[size_t(group_)].cars; }
    const Entry& at() const { return cars_[size_t(list()[size_t(pos_)])]; }
    void settle(bool follow) {
        const int n = int(list().size());
        pos_ = std::clamp(pos_, 0, n - 1);
        if (follow) first_ = std::clamp(first_, pos_ - rows() + 1, pos_);
        first_ = std::clamp(first_, 0, std::max(0, n - rows()));
        s_car = at().car.label;
    }
    void step(App& app, int d) {
        const int to = std::clamp(pos_ + d, 0, int(list().size()) - 1);
        picker_sound(app, to == pos_ ? "disable" : "cursor");
        pos_ = to;
        settle(true);
    }
    void set_tab(App& app, int t) {
        if (t == s_tab) return;
        s_tab = t;
        picker_sound(app, "cursor");
        build(app);
    }
    void set_group(App& app, int d) {
        const int n = int(groups_.size());
        group_ = ((group_ + d) % n + n) % n, pos_ = first_ = 0;
        picker_sound(app, "cursor");
        settle(true);
    }
    void go(App& app, const char* request) {
        picker_sound(app, "ok");
        app.push(make_quick_race_screen(request + at().car.label));
    }
    void leave(App& app) {
        picker_sound(app, "cancel");
        app.pop();
    }

    bool pointer(App& app) { // true: the page was left
        using K = PointerInput::Action::Kind;
        for (const PointerInput::Action& a : pointer_.take()) {
            if (a.kind == K::Back) return leave(app), true;
            if (a.kind == K::Wheel) {
                wheel_ -= a.wheel * 2;
                const int d = int(wheel_);
                wheel_ -= float(d), first_ += d;
                first_ = std::clamp(first_, 0, std::max(0, int(list().size()) - rows()));
                continue;
            }
            if (a.kind == K::Drag || a.kind == K::DragEnd) {
                if (drag_ < 0) drag_ = first_;
                const HitArea* h = hits_.at(a.sx, a.sy);
                if (h && h->id == kRow)
                    first_ = std::clamp(drag_ - int(std::lround((a.y - a.sy) / v_.s(kRowH))), 0, std::max(0, int(list().size()) - rows()));
                if (a.kind == K::DragEnd) drag_ = -1;
                continue;
            }
            const HitArea* h = a.kind == K::Click ? hits_.at(a.x, a.y) : nullptr;
            if (!h) continue;
            switch (h->id) {
            case kTab: set_tab(app, h->arg); break;
            case kGroupPrev: set_group(app, -1); break;
            case kGroupNext: set_group(app, 1); break;
            case kRow:
                pos_ = h->arg;
                picker_sound(app, "cursor");
                settle(false);
                break;
            case kRace: return go(app, "page=custom,focus=start,car="), true;
            case kTrial: return go(app, "page=tt,car="), true;
            default: break;
            }
        }
        return false;
    }

    void render_list(App& app, Ui& ui) {
        settle(false);
        // The group: its name and how many cars, between arrows.
        glass(ui, v_, {kListX, 286, kListW, 56});
        const bool many = groups_.size() > 1;
        const std::string count = fmt("%zu CAR%s", list().size(), list().size() == 1 ? "" : "S");
        title(ui, v_, 26, kListX + 60, 323, many ? groups_[size_t(group_)].name : "All cars, by maker", kCream, 380);
        text_right(ui, v_, FontFace::Wide, 12, kListX + kListW - 78, 319, count, kDisc);
        if (many) {
            title(ui, v_, 30, kListX + 24, 323, "\xe2\x80\xb9", kAmber);
            title(ui, v_, 30, kListX + kListW - 40, 323, "\xe2\x80\xba", kAmber);
            hits_.add(window_rect(v_, {kListX, 286, 56, 56}), kGroupPrev);
            hits_.add(window_rect(v_, {kListX + kListW - 60, 286, 60, 56}), kGroupNext);
        }
        const int n = int(list().size()), shown = rows();
        const UiRect box{kListX, kListY, kListW, float(shown) * kRowH};
        glass(ui, v_, box);
        if (pos_ >= first_ && pos_ < first_ + shown) cursor(ui, {kListX, kListY + float(pos_ - first_) * kRowH, kListW, kRowH - 1}, pos_, s_tab * 1000 + group_);
        for (int i = 0; i < shown && first_ + i < n; ++i) {
            const int k = first_ + i;
            const Entry& e = cars_[size_t(list()[size_t(k)])];
            const float y = kListY + float(i) * kRowH;
            const bool on = k == pos_;
            if (!on) ui.fill(v_.x(kListX), v_.y(y + kRowH - 1), v_.s(kListW), std::max(1.0f, v_.s(1)), kLine);
            if (!on && hover({kListX, y, kListW, kRowH})) glass(ui, v_, {kListX, y, kListW, kRowH - 1}, Color{255, 255, 255, 14});
            art_.car_icon(app, e.car.label, SDL_FRect{v_.x(kListX + 14), v_.y(y + 7), v_.s(108), v_.s(57)});
            title(ui, v_, 26, kListX + 142, y + 34, e.name, Color{255, 255, 255}, 372);
            std::string sub = e.maker;
            if (e.year) sub += (sub.empty() ? "" : kDot) + std::to_string(e.year);
            body(ui, v_, FontFace::Wide, 11.5f, kListX + 143, y + 57, capitals(sub), on ? Color{255, 227, 216} : kDisc, 372);
            if (e.power) {
                const std::string p = fmt("%d %s", game::display_power(float(e.power), units_), game::power_unit(units_));
                title(ui, v_, 25, kListX + kListW - 24 - title_w(v_, 25, p), y + 44, p, on ? Color{255, 255, 255} : kAmber);
            }
            hits_.add(window_rect(v_, {kListX, y, kListW, kRowH}), kRow, k);
        }
        scroll_mark(ui, box, n, shown, first_);
    }

    void render_car(App& app, Ui& ui) {
        const Entry& e = at();
        const data::Car* c = db_.car(e.car.label);
        if (!c) return;
        const data::CarDatabase::Summary sm = db_.summarize(*c);
        const float W = 1920 + ex_ - 44 - kCarX, bottom = 1080 + ey_ - 82, x = kCarX + 38, right = kCarX + W;
        glass(ui, v_, {kCarX, kCarY, W, bottom - kCarY}, Color{18, 14, 15, 170});
        // The car, turning, in a soft light.
        const float cx = kCarX + 404, cw = W - 404, ch = 404;
        {
            SDL_Renderer* r = ui.renderer();
            const Color mid{255, 235, 210, 46}, out{255, 235, 210, 0};
            std::vector<SDL_Vertex> vs{{{v_.x(cx + cw / 2), v_.y(kCarY + 230)}, fcol(mid), {0, 0}}};
            std::vector<int> idx;
            for (int i = 0; i < 48; ++i) {
                const float t = float(i) / 48 * 6.2831853f;
                vs.push_back({{v_.x(cx + cw / 2 + std::cos(t) * cw * 0.5f), v_.y(kCarY + 230 + std::sin(t) * 170)}, fcol(out), {0, 0}});
                idx.insert(idx.end(), {0, 1 + i, 1 + (i + 1) % 48});
            }
            SDL_RenderGeometry(r, nullptr, vs.data(), int(vs.size()), idx.data(), int(idx.size()));
        }
        const SDL_FRect stage{v_.x(cx), v_.y(kCarY + 6), v_.s(cw - 10), v_.s(ch - 10)};
        if (!turntable_.draw(app, stage, db_, e.car, 0, art_)) // (its picture until the model is in)
            art_.car_icon(app, e.car.label, SDL_FRect{v_.x(cx + cw / 2 - 160), v_.y(kCarY + 130), v_.s(320), v_.s(170)}, 0.35f);
        // Its name, class, theme and balance.
        std::string from = e.maker;
        if (e.year) from += (from.empty() ? "" : kDot) + std::to_string(e.year);
        body(ui, v_, FontFace::Wide, 14, x, 256, capitals(from), kDim, 500);
        title(ui, v_, 72, x - 3, 334, e.name, kCream, 470);
        const game::RaceClasses& rc = game::race_classes();
        const game::RaceClass* k = rc.find_class(e.class_id);
        const game::RaceTheme* t = rc.find_theme(e.theme_id);
        float tx = x, ty = 366;
        auto chip = [&](const std::string& s, Color bg) {
            if (tx > x && tx + title_w(v_, 21, s) + 40 > x + 470) tx = x, ty += 40;
            tx += tag(ui, v_, tx, ty, s, bg) + 12;
        };
        const Color grey{70, 60, 61};
        if (k) chip(k->name, kRed);
        if (t && (!k || t->name != k->name)) chip(t->name, grey);
        if (!e.suffix.empty()) chip(e.suffix == "mod" ? "Mod car" : e.suffix + " car", grey);
        std::string bal;
        if (k && !e.ballast && e.power_pm == 1000) bal = "No balance changes in its class.";
        else if (k) {
            bal = "Balance: ";
            if (e.ballast) bal += fmt("%+d kg", int(e.ballast));
            if (e.power_pm != 1000) bal += (e.ballast ? ", " : "") + (e.power_pm % 10 ? fmt("%.1f", e.power_pm / 10.0) : fmt("%d", e.power_pm / 10)) + "% power";
        }
        body(ui, v_, FontFace::Body, 19, x, ty + 64, bal, kDim, 440);
        // Three figures.
        const float fy = std::max(500.0f, ty + 118);
        float fx = x;
        auto figure = [&](const char* what, const std::string& val, const char* unit) {
            body(ui, v_, FontFace::Wide, 12, fx, fy, what, kDisc);
            const float w = title(ui, v_, 46, fx - 2, fy + 46, val, kAmber);
            body(ui, v_, FontFace::Wide, 14, fx + w + 7, fy + 45, unit, kDim);
            fx += std::max(130.0f, w + 56);
        };
        const int power = game::display_power(float(sm.power_ps), units_); // (in the language's unit, as the car picker)
        const std::string unit = game::power_unit(units_), per = "PER " + unit;
        if (power) figure("POWER", std::to_string(power), unit.c_str());
        if (sm.weight_kg) figure("WEIGHT", std::to_string(sm.weight_kg), "KG");
        if (power && sm.weight_kg) figure(per.c_str(), fmt("%.2f", double(sm.weight_kg) / power), "KG");
        // Specifications.
        const float half = kCarX + W * 0.48f - 30, sy = 636;
        body(ui, v_, FontFace::Wide, 12, x, sy, "SPECIFICATIONS", Color{255, 106, 58});
        float y = sy + 12;
        auto row = [&](const char* what, const std::string& val) {
            if (val.empty()) return;
            title(ui, v_, 21, x + 2, y + 25, what, Color{255, 255, 255});
            text_right(ui, v_, FontFace::Body, 18, half - 4, y + 24, val, kInk, half - x - 170);
            y += 36;
            ui.fill(v_.x(x), v_.y(y - 1), v_.s(half - x), std::max(1.0f, v_.s(1)), kLine);
        };
        const std::string breath = sm.aspiration == "TURBO" ? "turbo" : sm.aspiration == "SuperCharger" ? "supercharged" : "";
        std::string layout = sm.layout; // ("Boxer6 -")
        while (!layout.empty() && (layout.back() == ' ' || layout.back() == '-')) layout.pop_back();
        row("Engine", layout + (breath.empty() ? "" : ", " + breath));
        row("Displacement", sm.displacement.empty() || sm.displacement[0] == '-' ? "" : sm.displacement); // ("- cc")
        row("Drivetrain", sm.drive);
        row("Gearbox", sm.gears ? fmt("%u-speed", unsigned(sm.gears)) : "");
        const auto spec = race_tyres(sm);
        if (!spec.first.empty()) row("Tyres, front", spec.first), row("Tyres, rear", spec.second);
        if (sm.length_mm) row("Size", fmt("%u x %u x %u mm", sm.length_mm, sm.width_mm, sm.height_mm));
        render_curve(ui, *c, half + 52, right - 66, sy);
        const float bw = (right - 34 - (half + 32) - 14) / 2;
        add_button(ui, {half + 32, bottom - 76, bw, 60}, "RACE THIS CAR", true, kRace);
        add_button(ui, {half + 46 + bw, bottom - 76, bw, 60}, "TIME TRIAL", false, kTrial);
    }

    // The tyres' sizes ("290/35R18"); GT3's own cars name a table row there instead ("normal sz071"): nothing.
    static std::pair<std::string, std::string> race_tyres(const data::CarDatabase::Summary& s) {
        if (s.front_tire.find('/') == std::string::npos) return {};
        return {s.front_tire, s.rear_tire};
    }

    void render_curve(Ui& ui, const data::Car& c, float x0, float x1, float sy) {
        const auto e = db_.engine(c.parts[6]);
        body(ui, v_, FontFace::Wide, 12, x0 - 20, sy, "POWER & TORQUE", Color{255, 106, 58});
        if (!e || e->rpm.size() < 2 || e->torque.size() < e->rpm.size()) {
            body(ui, v_, FontFace::Body, 19, x0 - 20, sy + 40, "No engine curve for this car.", kDim);
            return;
        }
        std::vector<float> nm, ps;
        float top_nm = 1, top_ps = 1;
        for (size_t i = 0; i < e->rpm.size(); ++i) {
            nm.push_back(e->torque[i] * 9.80665f), ps.push_back(e->torque[i] * float(e->rpm[i]) / 716.2f * (units_.power_hp ? 0.98619f : 1.0f));
            top_nm = std::max(top_nm, nm.back()), top_ps = std::max(top_ps, ps.back());
        }
        const std::string tq = fmt("Torque %.0f Nm", double(top_nm)), pw = std::string("Power, ") + game::power_unit(units_); // (its peak can differ a little from the catalogue's figure above)
        const float tw = ui_font::width(FontFace::Body, v_.s(18), tq) / v_.k;
        text_right(ui, v_, FontFace::Body, 18, x1, sy, tq, Color{233, 226, 210});
        text_right(ui, v_, FontFace::Body, 18, x1 - tw - 18, sy, pw, kAmber);
        // One scale for both, in round steps.
        const float most = std::max(top_nm, top_ps);
        float step = 50;
        for (float s : {50.0f, 100.0f, 200.0f, 250.0f, 500.0f, 1000.0f, 2000.0f})
            if (step = s; most / s <= 5) break;
        const float full = std::ceil(most / step) * step, y0 = sy + 34, y1 = 1080 + ey_ - 82 - 118;
        const float r0 = float(e->rpm.front()), r1 = std::max(r0 + 1, float(e->rpm.back()));
        auto X = [&](float r) { return x0 + (x1 - x0) * (r - r0) / (r1 - r0); };
        auto Y = [&](float val) { return y1 - (y1 - y0) * val / full; };
        for (float g = 0; g <= full + 1; g += step) {
            ui.fill(v_.x(x0), v_.y(Y(g)), v_.s(x1 - x0), std::max(1.0f, v_.s(1)), Color{255, 255, 255, 24});
            text_right(ui, v_, FontFace::Body, 13, x0 - 7, Y(g) + 4, fmt("%.0f", double(g)), kFaint);
        }
        const int every = r1 - r0 > 7000 ? 2 : 1;
        for (int k = int(std::ceil(r0 / 1000)); float(k) * 1000 <= r1; k += every) {
            const std::string s = std::to_string(k * 1000);
            const float w = ui_font::width(FontFace::Body, v_.s(14), s) / v_.k;
            body(ui, v_, FontFace::Body, 14, X(float(k) * 1000) - w / 2, y1 + 20, s, kFaint);
        }
        auto line = [&](const std::vector<float>& val, float thick, Color col) {
            for (size_t i = 1; i < val.size(); ++i) {
                const SDL_FPoint a{v_.x(X(float(e->rpm[i - 1]))), v_.y(Y(val[i - 1]))}, b{v_.x(X(float(e->rpm[i]))), v_.y(Y(val[i]))};
                const float dx = b.x - a.x, dy = b.y - a.y, len = std::max(0.01f, std::hypot(dx, dy)), h = v_.s(thick) / 2;
                const float nx = -dy / len * h, ny = dx / len * h, ox = dx / len * h * 0.6f, oy = dy / len * h * 0.6f;
                poly(ui.renderer(), {{a.x + nx - ox, a.y + ny - oy}, {b.x + nx + ox, b.y + ny + oy}, {b.x - nx + ox, b.y - ny + oy}, {a.x - nx - ox, a.y - ny - oy}}, col);
            }
        };
        line(nm, 3, Color{233, 226, 210});
        line(ps, 4, kAmber);
    }

    Units units_{};
    bool loaded_ = false;
    std::string error_ = "No cars found on the disc.";
    data::CarDatabase db_;
    std::vector<Entry> cars_;
    std::vector<Group> groups_;
    int group_ = 0, pos_ = 0, first_ = 0, drag_ = -1;
    PickerArt art_;
    CarTurntable turntable_;
    // Kept while the game runs: the page opens where it was left.
    static inline int s_tab = kClassTab;
    static inline std::string s_car = "r34_gtr_v_99";
};

// --- Jukebox -------------------------------------------------------------------------------------------------------

class JukeboxPage : public ExtrasPage {
public:
    void update(App& app, double dt) override {
        dt_ = float(dt);
        if (!loaded_) load(app);
        if (!touched_) menu_music(app, dt); // (the menu's music until a song is chosen)
        const MenuInput& m = app.menu();
        if (pointer(app)) return;
        if (m.pressed(PadButton::Triangle)) return leave(app);
        if (m.pressed(PadButton::L1) || m.pressed(PadButton::R1)) set_tab(app, tab_ ^ 1);
        const int n = int(list().size());
        if (const int d = m.vertical(); d && n) {
            const int to = std::clamp(sel_[tab_] + d, 0, n - 1);
            sel_[tab_] = to;
            follow_ = true;
        }
        if (const int d = m.horizontal()) volume(app, volume(app) + 0.05f * float(d));
        if (m.pressed(PadButton::Cross) && n) play(app, tab_, sel_[tab_]);
        if (m.pressed(PadButton::Circle)) stop(app);
        if (m.pressed(PadButton::L2)) skip(app, -1);
        if (m.pressed(PadButton::R2)) skip(app, 1);
        if (playing_ >= 0 && !app.audio().music_playing()) skip(app, 1); // (a song's end; the menu's pieces loop)
    }

    void render(App& app, Ui& ui) override {
        if (!loaded_) load(app);
        begin(app, ui);
        heading(ui, v_, "JUKEBOX", "Extras \xe2\x80\xba The soundtrack from your disc", 1);
        tabs(ui, v_, 254, {"RACE MUSIC", "MENU MUSIC"}, tab_, hits_, kTab);
        const float bottom = 1080 + ey_ - 82, pw = 724, lw = 1920 + ex_ - 88 - 28 - pw;
        const UiRect box{44, 286, lw, bottom - 286};
        glass(ui, v_, box);
        const float ax = 44 + lw * 0.64f, top = 330;
        body(ui, v_, FontFace::Wide, 12, 118, 312, "SONG", kDisc);
        body(ui, v_, FontFace::Wide, 12, ax, 312, "ARTIST", kDisc);
        shown_ = std::max(1, int((bottom - top) / kRowH));
        const std::vector<Track>& l = list();
        const int n = int(l.size()), sel = sel_[tab_];
        int& first = first_[tab_];
        if (std::exchange(follow_, false)) first = std::clamp(first, sel - shown_ + 1, sel);
        first = std::clamp(first, 0, std::max(0, n - shown_));
        if (!n) body(ui, v_, FontFace::Body, 24, 118, 380, "No music found on the disc.", kInk);
        if (n && sel >= first && sel < first + shown_) cursor(ui, {44, top + float(sel - first) * kRowH, lw, kRowH - 1}, sel, tab_);
        for (int i = 0; i < shown_ && first + i < n; ++i) {
            const int k = first + i;
            const Track& t = l[size_t(k)];
            const float y = top + float(i) * kRowH;
            const bool on = k == sel, live = playing_ == k && playing_tab_ == tab_;
            if (!on) ui.fill(v_.x(44), v_.y(y + kRowH - 1), v_.s(lw), std::max(1.0f, v_.s(1)), kLine);
            if (!on && hover({44, y, lw, kRowH})) glass(ui, v_, {44, y, lw, kRowH - 1}, Color{255, 255, 255, 14});
            const Color white{255, 255, 255};
            if (live) poly(ui.renderer(), {{v_.x(71), v_.y(y + 17)}, {v_.x(88), v_.y(y + 27)}, {v_.x(71), v_.y(y + 37)}}, on ? white : kAmber);
            else body(ui, v_, FontFace::Body, 17, 72, y + 34, std::to_string(k + 1), on ? white : kFaint);
            title(ui, v_, 26, 118, y + 36, t.title, live && !on ? kAmber : white, ax - 118 - 24);
            body(ui, v_, FontFace::Body, 19, ax, y + 34, t.artist, on ? white : kDim, 44 + lw - ax - 20);
            hits_.add(window_rect(v_, {44, y, lw, kRowH}), kRow, k);
        }
        scroll_mark(ui, {44, top, lw, float(shown_) * kRowH}, n, shown_, first);
        render_now(app, ui, {44 + lw + 28, 286, pw, bottom - 286});
        prompts(ui, v_, ey_, "{Up/Down} Song    {Cross} Play    {Circle} Stop    {L2} {R2} Previous, next    {Left/Right} Volume    {L1} {R1} Tab    {Triangle} Back");
    }

private:
    enum Hit { kTab = 1, kRow, kPrev, kStop, kNext, kVolume };
    static constexpr float kRowH = 55;
    static constexpr int kBars = 40;
    struct Track {
        std::string title, artist, file; // file: under bgm/ (a stream)
        int sequence = -1;               // else music.seq's
    };
    const std::vector<Track>& list() const { return tracks_[tab_]; }

    void load(App& app) {
        loaded_ = true;
        if (!app.vfs()) return;
        std::set<u32> seen;
        for (const sound::MusicEntry& e : app.audio().music_index(*app.vfs()))
            if (seen.insert(e.sequence).second) tracks_[1].push_back({e.title, e.artist, {}, int(e.sequence)});
        const auto inf = app.vfs()->read("bgm/ads.inf");
        if (!inf) return;
        std::vector<BgmTrack> bgm;
        try {
            bgm = parse_bgm_index(*inf);
        } catch (const std::exception&) {
        }
        for (const BgmTrack& b : bgm) // (a race's songs are race_*; the rest play in the menus and at a race's end)
            if (app.vfs()->exists("bgm/" + b.file) && b.file.rfind("race_", 0) == 0) tracks_[0].push_back({b.title.empty() ? b.name : b.title, b.artist, b.file, -1});
        for (const BgmTrack& b : bgm) {
            if (!app.vfs()->exists("bgm/" + b.file) || b.file.rfind("race_", 0) == 0) continue;
            const std::string name = b.title.empty() ? b.name : b.title;
            if (std::any_of(tracks_[0].begin(), tracks_[0].end(), [&](const Track& t) { return t.title == name; })) continue; // (a race song's menu cut)
            tracks_[1].push_back({name, b.artist, b.file, -1});
        }
        if (tracks_[0].empty() && !tracks_[1].empty()) tab_ = 1;
    }

    void set_tab(App& app, int t) {
        if (t == tab_) return;
        tab_ = t, follow_ = true;
        picker_sound(app, "cursor");
    }
    void play(App& app, int tab, int i) {
        const Track& t = tracks_[tab][size_t(i)];
        touched_ = true;
        app.audio().next_is_race_song(tab == 0 && t.sequence < 0);
        const bool ok = t.sequence >= 0 ? app.audio().play_sequence(*app.vfs(), t.sequence) : app.audio().play_music(*app.vfs(), "bgm/" + t.file, false);
        app.audio().next_is_race_song(false);
        playing_ = ok ? i : -1, playing_tab_ = tab;
    }
    void stop(App& app) {
        touched_ = true;
        app.audio().stop_music();
        playing_ = -1;
    }
    void skip(App& app, int d) {
        const int tab = playing_ >= 0 ? playing_tab_ : tab_, n = int(tracks_[tab].size());
        if (!n) return;
        const int from = playing_ >= 0 ? playing_ : sel_[tab] - d, to = ((from + d) % n + n) % n;
        play(app, tab, to);
        if (playing_ >= 0 && tab == tab_ && sel_[tab] == from) sel_[tab] = to, follow_ = true; // (the cursor stays with the song it was on)
    }
    // The slider: the volume of what plays (else of the list shown), Settings' Race music or Other music.
    bool race_volume() const { return (playing_ >= 0 ? playing_tab_ : tab_) == 0; }
    float volume(App& app) const { return race_volume() ? app.audio().race_music_volume() : app.audio().music_volume(); }
    void volume(App& app, float x) {
        if (race_volume()) app.audio().set_race_music_volume(x);
        else app.audio().set_music_volume(x);
    }
    void leave(App& app) {
        if (touched_) app.audio().stop_music(); // (the menu's music again)
        app.save_config();
        picker_sound(app, "cancel");
        app.pop();
    }

    bool pointer(App& app) { // true: the page was left
        using K = PointerInput::Action::Kind;
        for (const PointerInput::Action& a : pointer_.take()) {
            if (a.kind == K::Back) return leave(app), true;
            const bool drag = a.kind == K::Drag || a.kind == K::DragEnd;
            const HitArea* h = hits_.at(drag ? a.sx : a.x, drag ? a.sy : a.y);
            if (a.kind == K::Wheel) {
                wheel_ -= a.wheel * 2;
                const int d = int(wheel_);
                wheel_ -= float(d), first_[tab_] += d; // (clamped where it is drawn)
                continue;
            }
            if (drag && drag_ < 0) drag_ = first_[tab_];
            if (h && h->id == kVolume && (drag || a.kind == K::Click)) volume(app, (a.x - h->r.x) / std::max(1.0f, h->r.w));
            if (drag && h && h->id == kRow) first_[tab_] = drag_ - int(std::lround((a.y - a.sy) / v_.s(kRowH)));
            if (a.kind == K::DragEnd) drag_ = -1;
            if (!h || a.kind != K::Click) continue;
            if (h->id == kTab) set_tab(app, h->arg);
            else if (h->id == kRow) play(app, tab_, sel_[tab_] = h->arg);
            else if (h->id == kPrev) skip(app, -1);
            else if (h->id == kNext) skip(app, 1);
            else if (h->id == kStop) playing_ >= 0 ? stop(app) : list().empty() ? void() : play(app, tab_, sel_[tab_]);
        }
        return false;
    }

    void render_now(App& app, Ui& ui, const UiRect& d) {
        glass(ui, v_, d);
        const float x = d.x + 44, w = d.w - 88;
        const bool on = playing_ >= 0;
        body(ui, v_, FontFace::Wide, 14, x, d.y + 54, on ? "NOW PLAYING" : "NOTHING PLAYING", Color{255, 106, 58});
        float level[kBars] = {};
        if (on) app.audio().music_bands(level, kBars);
        const float bw = w / kBars;
        for (int i = 0; i < kBars; ++i) { // (quick to rise, slower to fall)
            bars_[i] = std::max(level[i], bars_[i] - std::min(dt_, 0.1f) * 1.6f);
            const float h = 6 + bars_[i] * 170, bx = x + float(i) * bw;
            quad(ui.renderer(), v_.x(bx), v_.y(d.y + 270 - h), v_.s(bw - 6), v_.s(h), kRedHi, kRedHi, Color{141, 32, 8}, Color{141, 32, 8});
        }
        // The song: a mix or remix in its title on a line of its own.
        const Track none{"Choose a song", "", {}, -1};
        const Track& t = on ? tracks_[playing_tab_][size_t(playing_)] : none;
        std::string name = t.title, mix;
        if (const size_t p = name.find(" ("); p != std::string::npos && name.back() == ')') mix = name.substr(p + 2, name.size() - p - 3), name.resize(p);
        title(ui, v_, 56, x - 2, d.y + 358, name, kCream, w);
        body(ui, v_, FontFace::Body, 22, x, d.y + 396, mix, kDim, w);
        body(ui, v_, FontFace::Body, 26, x, d.y + (mix.empty() ? 400 : 432), t.artist, kInk, w);
        const double pos = on ? app.audio().music_position() : 0, len = on ? app.audio().music_length() : 0;
        const bool loops = on && t.sequence >= 0;
        const double in = len > 0 ? (loops ? std::fmod(pos, len) : std::min(pos, len)) : 0;
        ui.fill(v_.x(x), v_.y(d.y + 474), v_.s(w), v_.s(8), Color{68, 60, 60});
        if (len > 0) ui.fill(v_.x(x), v_.y(d.y + 474), v_.s(w * float(in / len)), v_.s(8), kRed);
        auto clock = [](double s) { return fmt("%d:%02d", int(s) / 60, int(s) % 60); };
        if (on) {
            body(ui, v_, FontFace::Wide, 14, x, d.y + 508, clock(in), kAmber);
            text_right(ui, v_, FontFace::Wide, 14, x + w, d.y + 508, (loops ? "LOOPS  " : "") + clock(len), kDisc);
        }
        add_button(ui, {x, d.y + 540, 180, 60}, "PREVIOUS", false, kPrev);
        add_button(ui, {x + 192, d.y + 540, w - 384, 60}, on ? "STOP" : "PLAY", true, kStop);
        add_button(ui, {x + w - 180, d.y + 540, 180, 60}, "NEXT", false, kNext);
        const float vol = volume(app), vx = x + 106, vw = w - 196, vy = d.y + 659;
        title(ui, v_, 24, x, vy + 8, "Volume", Color{255, 255, 255});
        ui.fill(v_.x(vx), v_.y(vy - 4), v_.s(vw), v_.s(8), Color{68, 60, 60});
        ui.fill(v_.x(vx), v_.y(vy - 4), v_.s(vw * vol), v_.s(8), kAmber);
        ui.fill_circle(v_.x(vx + vw * vol), v_.y(vy), v_.s(10), kCream);
        text_right(ui, v_, FontFace::Body, 20, x + w, vy + 7, fmt("%d%%", int(std::lround(vol * 100))), kInk);
        hits_.add(window_rect(v_, {vx, vy - 24, vw, 48}), kVolume);
    }

    bool loaded_ = false, touched_ = false, follow_ = true;
    std::vector<Track> tracks_[2]; // race, menu
    int tab_ = 0, sel_[2] = {}, first_[2] = {}, playing_ = -1, playing_tab_ = 0, shown_ = 12, drag_ = -1;
    float bars_[kBars] = {};
};

// --- Replays (mockup approved 2026-12-27) ----------------------------------------------------------------------------

// Every saved replay of the disc's folder, whatever its course: watched, renamed, deleted. The files are read a few per
// frame (a long race's takes a moment).
class ReplaysPage : public ExtrasPage {
public:
    bool adaptive_ui() const override { return !naming_; } // (the name box is laid out in the 640 x 360 space)
    bool clickable(float x, float y) const override {
        return naming_ ? keyboard_.is_open() && keyboard_.clickable(x, y) : ExtrasPage::clickable(x, y);
    }
    void on_event(App& app, const SDL_Event& e) override {
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) via_pad_ = true;
        else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) via_pad_ = false;
        if (naming_) name_event(app, e);
        else pointer_.event(e);
    }

    void update(App& app, double dt) override {
        dt_ = float(dt);
        if (std::exchange(away_, false)) app.menu().suppress(), loaded_ = false; // back from a replay (it may have saved another)
        menu_music(app, dt);
        if (!loaded_) load(app);
        read_some();
        if (naming_) {
            if (keyboard_.is_open())
                if (const TextKeyboard::Result r = keyboard_.update(app.menu(), name_pointer_.take(), text_); r != TextKeyboard::Result::None)
                    end_naming(app, r == TextKeyboard::Result::Done);
            return;
        }
        if (pointer(app)) return;
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Triangle)) return leave(app);
        if (m.pressed(PadButton::L1)) set_tab(app, (s_tab + kTabs - 1) % kTabs);
        if (m.pressed(PadButton::R1)) set_tab(app, (s_tab + 1) % kTabs);
        if (list_.empty()) return;
        if (const int k = m.vertical() + m.horizontal() * 5) {
            const int to = std::clamp(pos_ + k, 0, int(list_.size()) - 1);
            picker_sound(app, to == pos_ ? "disable" : "cursor");
            pos_ = to, armed_ = false;
            settle(true);
        }
        if (m.pressed(PadButton::Cross)) return watch(app);
        if (m.pressed(PadButton::Circle)) return begin_naming(app);
        if (m.pressed(PadButton::Square)) erase(app);
    }

    void render(App& app, Ui& ui) override {
        if (!loaded_) load(app);
        begin(app, ui);
        const size_t n = all_.size();
        heading(ui, v_, "REPLAYS", waiting() ? "Extras \xe2\x80\xba Reading your replays..." : fmt("Extras \xe2\x80\xba %zu replay%s", n, n == 1 ? "" : "s"), 1);
        tabs(ui, v_, 254, {"ALL", "RACES", "TIME TRIALS"}, s_tab, hits_, kTab);
        const float bottom = 1080 + ey_ - 82;
        glass(ui, v_, {kListX, 286, kListW, bottom - 286});
        if (list_.empty()) {
            if (!waiting()) {
                title(ui, v_, 32, kListX + 36, 372, n ? "None of this kind" : "No replays yet", kCream);
                body(ui, v_, FontFace::Body, 21, kListX + 36, 412, "After a race or a time trial, choose Save replay to keep it here.", kInk, kListW - 72);
            }
            prompts(ui, v_, ey_, "{L1} {R1} Tab    {Triangle} Back");
        } else {
            render_list(app, ui);
            render_replay(app, ui, bottom);
            prompts(ui, v_, ey_, std::string("{Up/Down} Replay    {Cross} Watch    {Circle} Rename    {Square} ") + (armed_ ? "Press again to delete" : "Delete") +
                                     "    {L1} {R1} Tab    {Triangle} Back");
        }
        if (naming_) keyboard_.draw_sport(ui, "RENAME REPLAY", "Its name in the Replays list", text_, "Save");
    }

private:
    enum Tab { kAllTab, kRaces, kTrials, kTabs };
    enum Hit { kTab = 1, kRow, kWatch, kRename, kErase };
    static constexpr float kListX = 44, kListW = 760, kListY = 330, kRowH = 94, kX = 832, kY = 214;

    int rows() const { return std::max(1, int((1080 + ey_ - 82 - kListY) / kRowH)); }
    bool waiting() const { return next_ < files_.size(); }
    static bool race(const race::ReplayEntry& e) { return !e.header.opponents.empty() || !e.header.car2.empty(); }
    const race::ReplayEntry& at() const { return all_[size_t(list_[size_t(pos_)])]; }

    void load(App& app) {
        if (!std::exchange(loaded_db_, true) && app.vfs()) units_ = language_units(app.vfs()->language()), db_.load(*app.vfs()), jis_ = disc_letters(app);
        loaded_ = true;
        files_ = race::list_replays(race::replay_dir(app.save_folder(), app.vfs() ? app.vfs()->disc_key() : std::string("us")));
        next_ = 0;
        all_.clear();
        build();
    }
    void read_some() {
        if (!waiting()) return;
        const u64 start = SDL_GetTicks();
        do
            if (auto e = race::read_replay_entry(files_[next_++])) all_.push_back(std::move(*e));
        while (waiting() && SDL_GetTicks() - start < 6);
        build();
    }
    // The tab's replays; the cursor kept on its file.
    void build() {
        list_.clear();
        pos_ = 0;
        for (size_t i = 0; i < all_.size(); ++i) {
            if (s_tab != kAllTab && (all_[i].too_old || race(all_[i]) != (s_tab == kRaces))) continue;
            if (all_[i].path == file_) pos_ = int(list_.size());
            list_.push_back(int(i));
        }
        first_ = std::clamp(first_, pos_ - rows() + 1, pos_);
        clamp_first();
    }
    void clamp_first() { first_ = std::clamp(first_, 0, std::max(0, int(list_.size()) - rows())); }
    void settle(bool follow) {
        if (list_.empty()) return;
        file_ = at().path;
        if (follow) first_ = std::clamp(first_, pos_ - rows() + 1, pos_);
        clamp_first();
    }
    void set_tab(App& app, int t) {
        if (t == s_tab) return;
        s_tab = t, first_ = 0, armed_ = false;
        picker_sound(app, "cursor");
        build();
    }

    static std::string plain(const std::string& s) { // a typed name, in the letters these fonts have
        std::string out;
        for (char c : s) out += u8(c) >= 0x20 && u8(c) < 0x7F ? c : '?';
        return out;
    }
    std::string course_name(const std::string& label) const {
        for (const data::Course& c : db_.courses())
            if (c.label == label && !c.name.empty()) return latin(c.name, jis_);
        return game::missing_course_name(label);
    }
    const data::Car* car(const std::string& label) const {
        const data::Car* c = db_.car(label);
        return c ? c : db_.car(race::exact_base_car(db_, label));
    }
    std::string car_name(const std::string& label) const {
        const data::Car* c = car(label);
        if (!c) return game::missing_car_name(label);
        const std::string& n = c->latin_name.empty() ? c->name : c->latin_name;
        return n.empty() ? label : latin(n, jis_);
    }
    std::string name(const race::ReplayEntry& e) const {
        return !e.header.comment.empty() ? plain(e.header.comment) : e.too_old ? "Older replay" : course_name(e.header.course);
    }
    static const char* kind(const race::ReplayEntry& e) {
        if (e.header.kind == race::ReplayKind::Online) return "Online race";
        if (!e.header.car2.empty()) return "Split screen";
        if (!e.header.opponents.empty()) return "Race";
        return e.header.kind == race::ReplayKind::Practice ? "Practice" : "Time trial";
    }
    static int field(const race::ReplayEntry& e) { return 1 + int(e.header.opponents.size()) + (e.header.car2.empty() ? 0 : 1); }
    static std::string date(const race::ReplayEntry& e, bool time) {
        if (e.header.saved <= 0) return race::replay_date(e);
        const std::time_t t = std::time_t(e.header.saved);
        char buf[40];
        return std::strftime(buf, sizeof buf, time ? "%d %b %Y, %H:%M" : "%d %b %Y", std::localtime(&t)) ? buf : "";
    }
    // Why it cannot be played now ("" = it can).
    std::string why_not(App& app, const race::ReplayEntry& e) const {
        if (e.too_old) return "An older version of the game saved this one: it cannot be played any more.";
        if (!app.vfs() || course_file_path(*app.vfs(), e.header.course).empty())
            return course_name(e.header.course) + " is not there now. Add its disc or mod to watch this.";
        std::vector<std::string> cars = e.header.opponents;
        cars.insert(cars.begin(), e.header.car);
        if (!e.header.car2.empty()) cars.push_back(e.header.car2);
        for (const std::string& c : cars)
            if (!c.empty() && !car(c)) return "A car in it is not there now. Add its disc or mod to watch this.";
        return {};
    }

    void watch(App& app) {
        const race::ReplayEntry& e = at();
        armed_ = false;
        if (!why_not(app, e).empty()) return picker_sound(app, "cancel"); // (the page says why)
        picker_sound(app, "ok");
        file_ = e.path, away_ = true;
        LOG_INFO("Replays: watching %s", e.name.c_str());
        app.push(make_time_trial_screen(e.header.course, e.header.car, e.header.paint, !e.header.automatic, e.path));
    }
    void erase(App& app) { // (twice: it cannot be undone)
        if (!std::exchange(armed_, !armed_)) return picker_sound(app, "cursor");
        const int gone = list_[size_t(pos_)];
        const std::string path = at().path;
        if (!race::delete_replay_file(path)) return picker_sound(app, "cancel");
        picker_sound(app, "ok");
        LOG_INFO("Replays: deleted %s", path.c_str());
        file_ = pos_ + 1 < int(list_.size()) ? all_[size_t(list_[size_t(pos_ + 1)])].path : pos_ ? all_[size_t(list_[size_t(pos_ - 1)])].path : "";
        all_.erase(all_.begin() + gone);
        build();
    }
    void begin_naming(App& app) {
        armed_ = false;
        if (at().too_old) return picker_sound(app, "cancel");
        picker_sound(app, "ok");
        naming_ = true, file_ = at().path;
        text_ = name(at()).substr(0, TextKeyboard::kMaxLength);
        const bool ours = use_game_keyboard(app, via_pad_);
        start_text_input(app.window(), ours);
        if (ours) keyboard_.open("Rename replay", "Save", false);
    }
    void end_naming(App& app, bool keep) {
        naming_ = false;
        keyboard_.close();
        stop_text_input(app.window());
        app.menu().suppress(); // the keys typed are no menu input
        std::string s(trim(text_));
        if (!keep || s == name(at())) return;
        race::ReplayEntry& e = all_[size_t(list_[size_t(pos_)])];
        if (!race::rename_replay_file(e.path, s)) return picker_sound(app, "cancel"); // ("": its course's name again)
        e.header.comment = s;
        picker_sound(app, "ok");
        LOG_INFO("Replays: %s is now \"%s\"", e.name.c_str(), s.c_str());
    }
    void name_event(App& app, const SDL_Event& e) { // (as a saved race's name, screen_quick_race.cpp)
        const bool open = keyboard_.is_open();
        float x = 0, y = 0;
        if (open) {
            name_pointer_.event(e);
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key != SDLK_UP && e.key.key != SDLK_DOWN && e.key.key != SDLK_LEFT && e.key.key != SDLK_RIGHT)
                app.menu().suppress();
        } else if (pointer_down(e, x, y)) {
            if (const TextKeyboard::Result b = keyboard_.button_at(x, y); b != TextKeyboard::Result::None) end_naming(app, b == TextKeyboard::Result::Done);
            return;
        }
        if (const TextKeyboard::Result r = text_field_event(e, text_, !open); r != TextKeyboard::Result::None) end_naming(app, r == TextKeyboard::Result::Done);
    }
    void leave(App& app) {
        picker_sound(app, "cancel");
        app.pop();
    }

    bool pointer(App& app) { // true: the page was left, or its name box opened
        using K = PointerInput::Action::Kind;
        for (const PointerInput::Action& a : pointer_.take()) {
            if (a.kind == K::Back) return leave(app), true;
            if (a.kind == K::Wheel) {
                wheel_ -= a.wheel * 2;
                const int d = int(wheel_);
                wheel_ -= float(d), first_ += d;
                clamp_first();
                continue;
            }
            if (a.kind == K::Drag || a.kind == K::DragEnd) {
                if (drag_ < 0) drag_ = first_;
                const HitArea* h = hits_.at(a.sx, a.sy);
                if (h && h->id == kRow) first_ = drag_ - int(std::lround((a.y - a.sy) / v_.s(kRowH))), clamp_first();
                if (a.kind == K::DragEnd) drag_ = -1;
                continue;
            }
            const HitArea* h = a.kind == K::Click ? hits_.at(a.x, a.y) : nullptr;
            if (!h) continue;
            if (h->id == kTab) {
                set_tab(app, h->arg);
                continue;
            }
            if (list_.empty()) continue;
            if (h->id == kRow && h->arg < int(list_.size())) pos_ = h->arg, armed_ = false, picker_sound(app, "cursor"), settle(false);
            else if (h->id == kWatch) return watch(app), away_;
            else if (h->id == kRename) return begin_naming(app), naming_;
            else if (h->id == kErase) erase(app);
        }
        return false;
    }

    void render_list(App& app, Ui& ui) {
        clamp_first();
        body(ui, v_, FontFace::Wide, 12, kListX + 22, 314, "NEWEST FIRST", kDisc);
        text_right(ui, v_, FontFace::Wide, 12, kListX + kListW - 24, 314, "BEST LAP", kDisc);
        const int n = int(list_.size()), shown = rows();
        const Color white{255, 255, 255};
        if (pos_ >= first_ && pos_ < first_ + shown) cursor(ui, {kListX, kListY + float(pos_ - first_) * kRowH, kListW, kRowH - 1}, pos_, s_tab);
        for (int i = 0; i < shown && first_ + i < n; ++i) {
            const int k = first_ + i;
            const race::ReplayEntry& e = all_[size_t(list_[size_t(k)])];
            const float y = kListY + float(i) * kRowH, x = kListX + 158;
            const bool on = k == pos_;
            if (!on) ui.fill(v_.x(kListX), v_.y(y + kRowH - 1), v_.s(kListW), std::max(1.0f, v_.s(1)), kLine);
            if (!on && hover({kListX, y, kListW, kRowH})) glass(ui, v_, {kListX, y, kListW, kRowH - 1}, Color{255, 255, 255, 14});
            if (!e.too_old) art_.car_icon(app, e.header.car, SDL_FRect{v_.x(kListX + 16), v_.y(y + 12), v_.s(122), v_.s(69)});
            title(ui, v_, 27, x, y + 35, name(e), white, 430);
            std::string sub = e.too_old ? e.name : car_name(e.header.car), what = kind(e);
            if (!e.too_old && !e.header.comment.empty()) sub = course_name(e.header.course) + kDot + sub; // (named: its course here)
            body(ui, v_, FontFace::Body, 18, x, y + 58, sub, on ? white : kInk, 430);
            if (race(e)) what += kDot + fmt("%d cars", field(e));
            if (e.header.laps > 0) what += kDot + fmt("%d lap%s", e.header.laps, e.header.laps == 1 ? "" : "s");
            const std::string d = date(e, false);
            body(ui, v_, FontFace::Wide, 11.5f, x, y + 80, capitals(e.too_old ? d : what + kDot + d), on ? Color{255, 227, 216} : kDisc, 570);
            if (e.header.best_lap > 0) {
                const std::string t = race::replay_time_text(e.header.best_lap);
                title(ui, v_, 29, kListX + kListW - 24 - title_w(v_, 29, t), y + 56, t, on ? white : kAmber);
            }
            hits_.add(window_rect(v_, {kListX, y, kListW, kRowH}), kRow, k);
        }
        scroll_mark(ui, {kListX, kListY, kListW, float(shown) * kRowH}, n, shown, first_);
    }

    void render_replay(App& app, Ui& ui, float bottom) {
        const race::ReplayEntry& e = at();
        const race::Replay& h = e.header;
        const float W = 1920 + ex_ - 44 - kX, x = kX + 38, right = kX + W;
        glass(ui, v_, {kX, kY, W, bottom - kY}, Color{18, 14, 15, 215});
        if (!e.too_old) art_.course_still(app, h.course, SDL_FRect{v_.x(kX), v_.y(kY), v_.s(W), v_.s(300)}, true);
        quad(ui.renderer(), v_.x(kX), v_.y(kY + 120), v_.s(W), v_.s(180), Color{12, 9, 10, 0}, Color{12, 9, 10, 0}, Color{12, 9, 10, 245}, Color{12, 9, 10, 245});
        const std::string k = e.too_old ? "Older version" : kind(e);
        const float tw = title_w(v_, 21, k) + 40;
        title(ui, v_, 52, x - 2, kY + 262, name(e), kCream, W - tw - 110);
        tag(ui, v_, right - 40 - tw, kY + 234, k, kRed);
        std::string saved = "Saved " + date(e, true);
        if (!h.comment.empty()) saved = course_name(h.course) + kDot + saved;
        body(ui, v_, FontFace::Wide, 13, x, kY + 288, capitals(saved), kDim, W - 80);
        if (!e.too_old) {
            // The figures.
            float fx = x;
            auto figure = [&](const char* what, const std::string& val) {
                body(ui, v_, FontFace::Wide, 12, fx, kY + 336, what, kDisc);
                fx += std::max(140.0f, title(ui, v_, 46, fx - 2, kY + 382, val, kAmber) + 70);
            };
            if (h.laps > 0) figure("LAPS", std::to_string(h.laps));
            if (h.best_lap > 0) figure("BEST LAP", race::replay_time_text(h.best_lap));
            if (race(e) && h.total_time > 0) figure("RACE TIME", race::replay_time_text(h.total_time));
            if (race(e)) figure("CARS", std::to_string(field(e)));
            else figure("LENGTH", race::replay_time_text(double(e.ticks) / h.tick_hz));
            // The car, and the others.
            const Color hd{255, 106, 58};
            const float mid = kX + W * 0.575f, y0 = kY + 434;
            body(ui, v_, FontFace::Wide, 12, x, y0, h.car2.empty() ? "YOUR CAR" : "PLAYER 1", hd);
            const float ph = h.car2.empty() ? 102.0f : 84.0f; // (two of them clear of the buttons)
            auto mine = [&](const std::string& label, float y) {
                art_.car_icon(app, label, SDL_FRect{v_.x(x), v_.y(y), v_.s(ph * 1.765f), v_.s(ph)});
                const float room = mid - x - 226;
                title(ui, v_, 30, x + 202, y + 34, car_name(label), Color{255, 255, 255}, room);
                std::string facts;
                if (const data::Car* c = car(label)) {
                    const data::CarDatabase::Summary sm = db_.summarize(*c);
                    if (const game::CarClassEntry* ce = game::race_classes().car(c->label))
                        if (const game::RaceClass* rc = game::race_classes().find_class(ce->class_id)) body(ui, v_, FontFace::Wide, 11.5f, x + 203, y + 62, capitals(rc->name), kDisc, room);
                    facts = sm.drive;
                    if (sm.power_ps) facts += (facts.empty() ? "" : kDot) + fmt("%d %s", game::display_power(float(sm.power_ps), units_), game::power_unit(units_));
                }
                body(ui, v_, FontFace::Wide, 11.5f, x + 203, y + 82, facts, kDisc, room);
            };
            mine(h.car, y0 + 14);
            if (!h.car2.empty()) body(ui, v_, FontFace::Wide, 12, x, y0 + 122, "PLAYER 2", hd), mine(h.car2, y0 + 134);
            if (!h.opponents.empty()) {
                body(ui, v_, FontFace::Wide, 12, mid, y0, "ALSO IN THE RACE", hd);
                const int n = int(h.opponents.size()), fit = std::max(2, int((bottom - 118 - y0 - 10) / 32)), show = n > fit ? fit - 1 : n;
                for (int i = 0; i < (n > fit ? fit : n); ++i) {
                    const float y = y0 + 10 + float(i) * 32;
                    body(ui, v_, FontFace::Body, 19, mid, y + 23, i < show ? car_name(h.opponents[size_t(i)]) : fmt("and %d more", n - show), i < show ? kInk : kDim, right - 40 - mid);
                    ui.fill(v_.x(mid), v_.y(y + 31), v_.s(right - 40 - mid), std::max(1.0f, v_.s(1)), kLine);
                }
            }
        }
        const std::string why = why_not(app, e);
        if (!why.empty()) body(ui, v_, FontFace::Body, 20, x, bottom - 122, why, kAmber, W - 80);
        const float bw = W - 76 - 44, by = bottom - 104;
        if (why.empty()) add_button(ui, {x, by, bw * 0.42f, 74}, "WATCH", true, kWatch);
        if (!e.too_old) add_button(ui, {x + bw * 0.42f + 22, by, bw * 0.29f, 74}, "RENAME", false, kRename);
        add_button(ui, {x + bw * 0.71f + 44, by, bw * 0.29f, 74}, armed_ ? "PRESS AGAIN" : "DELETE", armed_, kErase);
    }

    bool loaded_ = false, loaded_db_ = false, away_ = false, armed_ = false, naming_ = false, via_pad_ = false;
    Units units_{};
    data::CarDatabase db_;
    text::JisTable jis_;
    std::vector<race::ReplayFile> files_; // the folder's; [next_, end): not read yet
    size_t next_ = 0;
    std::vector<race::ReplayEntry> all_; // newest first
    std::vector<int> list_;              // the tab's, indices into all_
    int pos_ = 0, first_ = 0, drag_ = -1;
    std::string file_, text_; // the cursor's file; the name being typed
    TextKeyboard keyboard_;
    PointerInput name_pointer_;
    PickerArt art_;
    static inline int s_tab = kAllTab;
};

} // namespace

GT3R_REGISTER_PLAYER_SCREEN(sport_database, "database", "Car database", "Every car with its race class and theme.", 10,
                            [] { return std::make_unique<CarsPage>(); });
GT3R_REGISTER_PLAYER_SCREEN(sport_jukebox, "jukebox", "Jukebox", "The soundtrack from your disc.", 6,
                            [] { return std::make_unique<JukeboxPage>(); });
GT3R_REGISTER_PLAYER_SCREEN(sport_replays, "replays", "Replays", "Watch, rename or delete your saved replays.", 7,
                            [] { return std::make_unique<ReplaysPage>(); });

} // namespace gt3r
