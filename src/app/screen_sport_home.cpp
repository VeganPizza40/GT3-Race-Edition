// GT3: Race Edition's home menu (Phase 6; built from the mockup approved 2026-12-09).
//
// A top bar with the game's own logo (app/race_logo.h) and tabs as GT3-style round icon buttons: Race, Championship, Time Trial, Track
// Day | Settings, Extras; three tiles at the bottom (continue the championship, the last race, time
// trial). A tab opens its panel over the dimmed scene: Race and Championship list the saved custom races
// and championships (Cross opens one in Quick race, on its Start button), Settings and Extras are tiles that
// open the existing screens. One torn red shard marks what is selected: it springs to each item and
// morphs into that item's own shape (one of six torn templates, jittered by the item), with a squash,
// a flash and a fading ghost of where it was; the selected text springs larger. Opening a panel wipes a
// red slash across the screen. The menu plays GT3's dealer music (dealer-01) and its menu sounds.
//
// Everything is laid out in a 1920x1080 design space scaled into the window. The scene behind (step 2 of
// Phase 6: course scenes recorded on the player's machine, or live) is a dark red gradient for now.

#include "gt4/gt4_cars.h"
#include "gt4/gt4_courses.h"
#include "app/menu_data.h"
#include "app/app.h"
#include "app/home_scene.h"
#include "app/online_pickers.h"
#include "app/opponent_grid.h"
#include "app/race_logo.h"
#include "menu/menu_scene.h"
#include "app/screen_registry.h"
#include "app/sport_icons.h"
#include "app/mod_shop.h"
#include "app/supported_by.h"
#include "app/sport_look.h"
#include "app/ui.h"
#include "app/ui_font.h"
#include "audio/bgm.h"
#include "base/config.h"
#include "base/edition.h"
#include "base/log.h"
#include "gt3r_version.h"
#include "base/file.h"
#include "formats/png_reader.h"
#include "formats/text/charset.h"
#include "game/course_groups.h"
#include "game/data/car_database.h"
#include "game/net_car.h"
#include "game/quick_championship.h"
#include "game/race_classes.h"
#include "race/time_of_day.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <ctime>
#include <functional>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace gt3r {

namespace {

using namespace sport;

// --- data --------------------------------------------------------------------------------------
// The UI font is ASCII: accented Latin letters (UTF-8 or Latin-1) lose their accents ("Cote d'Azur").
std::string ascii(const std::string& s) {
    static const char kLatin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { out += char(c); continue; }
        if (c == 0xE2 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x80) { // U+2018/2019 quotes, U+2013/2014 dashes
            const unsigned d = static_cast<unsigned char>(s[i + 2]);
            if (d == 0x98 || d == 0x99) { out += '\'', i += 2; continue; }
            if (d == 0x93 || d == 0x94) { out += '-', i += 2; continue; }
        }
        if ((c == 0xC3) && i + 1 < s.size()) c = 0xC0 + (static_cast<unsigned char>(s[++i]) & 0x3F); // UTF-8 U+00C0..U+00FF
        else if (i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xC0) == 0x80) { // other UTF-8: skip it
            while (i + 1 < s.size() && (static_cast<unsigned char>(s[i + 1]) & 0xC0) == 0x80) ++i;
            continue;
        }
        if (c >= 0xC0) out += kLatin1[c - 0xC0];
    }
    return out;
}

// A disc name in the game's text encoding to UTF-8; its JIS quote (A1 C7, "Cote d'Azur") needs no JIS table.
std::string game_name(std::string s) {
    for (size_t at; (at = s.find("\xA1\xC7")) != std::string::npos;) s.replace(at, 2, "'");
    return text::game_text_to_utf8(s, nullptr);
}

struct RaceRow {
    std::string section, name, course, car, request;
    int laps = 3, cars = 1, practice = 0, qualifying = -1;
    std::string tod;
    std::vector<std::string> classes; // the player's class first, then a multiclass race's others (short names)
};
struct ChampRow {
    std::string section, name, next;
    int done = 0, rounds = 0, cars = 1, my_place = 0;
    std::vector<std::pair<std::string, int>> top; // the standings' first four: name, points
    bool finished = false;
};
struct GridItem {
    int icon;
    std::string title, help;
    std::function<void(App&)> open;
    bool quiet = false;
};

enum Tab { kRace, kChamp, kTime, kDay, kOnline, kSettings, kExtras, kShop, kTabs }; // (kShop: mod_shop.h's kModShopTab)
const char* const kTabNames[kTabs] = {"Race", "Championship", "Time Trial", "Track Day", "Online", "Settings", "Extras", "Mod Shop"};
const char* const kTabLabels[kTabs] = {"RACE", "CHAMPIONSHIP", "TIME TRIAL", "TRACK DAY", "ONLINE", "SETTINGS", "EXTRAS", "MOD SHOP"};
const char* const kTabHelp[kTabs] = {"Your custom races. Build a grid, a weekend and a class mix.",
                                     "A series of races with points to the top 15, per class in multiclass.",
                                     "Any car, any course, alone on track. Chase your ghost.",
                                     "Open practice with other cars on track. No grid, no flag, no finish.",
                                     "Race other players over the internet. Coming soon.",
                                     "Game, controls, display, sound and discs.",
                                     "Everything else in the game.",
                                     "Get cars and tracks made by players."};
const int kTabIcons[kTabs] = {sport_icons::kRace, sport_icons::kChamp, sport_icons::kTt,
                              sport_icons::kDay,  sport_icons::kOnline, sport_icons::kSet,   sport_icons::kExtra, sport_icons::kShop};

std::unique_ptr<Screen> registered(const char* id) {
    for (const ScreenEntry& e : screen_registry())
        if (std::string_view(e.id) == id) return e.factory();
    return nullptr;
}

// --- the screen --------------------------------------------------------------------------------
// --- the start screen ----------------------------------------------------------------------------
// Shown once when the game opens, while the home scenes load (and, the first time, record): GT3's logo built
// on GT3's "getacar" (played once, then silence until Start), from the mockup approved 2026-12-09
// (start-screen v6). Its moments, measured on the US disc's str13a.ads: a stab at 0 s, a swell 0.5-2 s, drum
// hits speeding up 1.95-3.5 s, a snare roll 3.6-4.55 s, the crash at 4.55 s, the beat from 9.25 s (80 bpm).
// The blue G and the red T step in from either side a hit at a time, lock together through the roll while the
// GRAN TURISMO line flickers on and a light sweeps the mark; the crash flashes white, throws a ring, shakes,
// stamps RACE EDITION and sweeps the menu's slash wipe across. PRESS START (the menu's jagged button) shows once the
// scenes are ready and the mark has landed; its letters pulse with the beat from 9.25 s.
// (A drawn logo and start lights took its place 2026-12-27; back 2026-12-28 at the player's wish. The logo is read from the
// player's own disc as the game runs: nothing of it ships. A disc without it shows the game's own mark, race_logo.h.)
namespace intro {
constexpr float kSwell0 = 0.5f, kSwell1 = 2.0f, kRoll0 = 3.6f, kCrash = 4.55f, kPulse = 9.25f, kBeats2 = 1.5f;
constexpr float kHits[] = {1.95f, 2.15f, 2.40f, 2.60f, 2.83f, 3.05f, 3.27f, 3.42f, 3.50f};
constexpr float kKicks[] = {4.70f, 5.45f, 6.20f, 6.95f, 7.30f, 7.80f, 8.15f};
constexpr int kHitCount = int(sizeof(kHits) / sizeof(kHits[0]));
float clamp01(float x) { return std::clamp(x, 0.0f, 1.0f); }
float ease_out(float x) { return 1 - std::pow(1 - clamp01(x), 3.0f); }
float decay(float t, float at, float len) { const float d = t - at; return d < 0 || d > len ? 0.0f : 1 - d / len; }
float ease_in_out(float q) { q = clamp01(q); return q < 0.5f ? 2 * q * q : 1 - std::pow(-2 * q + 2, 2.0f) / 2; }

// A filled ellipse fading from `in` at its centre to `mid` at 60% to clear at its edge.
void glow(SDL_Renderer* r, float cx, float cy, float rx, float ry, Color in, Color mid) {
    constexpr int n = 48;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    v.push_back({{cx, cy}, fcol(in), {0, 0}});
    for (int i = 0; i < n; ++i) {
        const float a = float(i) * 6.2831853f / n, c = std::cos(a), s = std::sin(a);
        v.push_back({{cx + c * rx * 0.6f, cy + s * ry * 0.6f}, fcol(mid), {0, 0}});
        SDL_FColor z = fcol(mid);
        z.a = 0;
        v.push_back({{cx + c * rx, cy + s * ry}, z, {0, 0}});
    }
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n, a = 1 + 2 * i, b = 1 + 2 * j;
        idx.insert(idx.end(), {0, a, b, a, a + 1, b + 1, a, b + 1, b});
    }
    SDL_RenderGeometry(r, nullptr, v.data(), int(v.size()), idx.data(), int(idx.size()));
}
// A ring (radius `rad`, `w` wide).
void ring(SDL_Renderer* r, float cx, float cy, float rad, float w, Color c) {
    constexpr int n = 72;
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    for (int i = 0; i < n; ++i) {
        const float a = float(i) * 6.2831853f / n, cs = std::cos(a), sn = std::sin(a);
        v.push_back({{cx + cs * rad, cy + sn * rad}, fcol(c), {0, 0}});
        v.push_back({{cx + cs * (rad + w), cy + sn * (rad + w)}, fcol(c), {0, 0}});
    }
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        idx.insert(idx.end(), {2 * i, 2 * i + 1, 2 * j + 1, 2 * i, 2 * j + 1, 2 * j});
    }
    SDL_RenderGeometry(r, nullptr, v.data(), int(v.size()), idx.data(), int(idx.size()));
}

// GT3's mark split by colour: the blue G, the red T (each with the dark rim beside it) and the rest (the GRAN
// TURISMO 3 line).
void split_logo(const std::vector<u8>& rgba, int w, int h, std::vector<u8>& g, std::vector<u8>& t, std::vector<u8>& txt) {
    std::vector<u8> cls(size_t(w) * size_t(h), 0);
    for (int i = 0; i < w * h; ++i) {
        const u8* p = &rgba[size_t(i) * 4];
        if (p[3] < 20) continue;
        if (p[2] > p[0] + 40 && p[2] > p[1]) cls[size_t(i)] = 1;
        else if (p[0] > p[2] + 60 && p[0] > p[1] + 60) cls[size_t(i)] = 2;
        else cls[size_t(i)] = 3;
    }
    const int text_top = h * 150 / 217; // (the line starts below the mark's foot)
    std::vector<u8> out = cls;
    for (int y = 0; y < std::min(h, text_top); ++y)
        for (int x = 0; x < w; ++x) {
            if (cls[size_t(y * w + x)] != 3) continue;
            int best = 1 << 30, which = 3;
            for (int dy = -8; dy <= 8; ++dy)
                for (int dx = -8; dx <= 8; ++dx) {
                    const int yy = y + dy, xx = x + dx;
                    if (yy < 0 || yy >= h || xx < 0 || xx >= w) continue;
                    const u8 c = cls[size_t(yy * w + xx)];
                    if ((c == 1 || c == 2) && dx * dx + dy * dy < best) best = dx * dx + dy * dy, which = c;
                }
            out[size_t(y * w + x)] = u8(which);
        }
    auto take = [&](std::vector<u8>& dst, u8 which) {
        dst.assign(rgba.size(), 0);
        for (int i = 0; i < w * h; ++i)
            if (out[size_t(i)] == which) std::copy_n(&rgba[size_t(i) * 4], 4, &dst[size_t(i) * 4]);
    };
    take(g, 1), take(t, 2), take(txt, 3);
}
} // namespace intro

bool g_intro_done = false; // the start screen shows once a run
class SportHomeScreen : public Screen {
public:
    SportHomeScreen() {
        set_backdrop([this](App& app, Ui& ui, double dt, int tab) { backdrop(app, ui, dt, tab); });
        set_menu_music([this](App& app, double dt) {
            if (!intro_) music(app, dt);
        });
    }
    ~SportHomeScreen() override { set_backdrop(nullptr), set_menu_music(nullptr); }
    // Behind a page of this look (sport_look.h): the scenes that play (none loads or records), dimmed as behind an open
    // panel, and the top bar with `tab` lit, the car and the power button left out.
    void backdrop(App& app, Ui& ui, double dt, int tab) {
        g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
        aspect_ = ui.width() / ui.height();
        view_ = fit_view(ui, &ex_, &ey_);
        scene_.update(app, dt, HomeScene::Mode::Recorded, aspect_, true);
        draw_scene(app, ui);
        ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 115});
        const int was = tab_;
        tab_ = std::clamp(tab, 0, kTabs - 1), covered_ = true;
        auto hits = std::move(hits_);
        draw_top(ui);
        hits_ = std::move(hits), tab_ = was, covered_ = false;
    }

    bool adaptive_ui() const override { return true; }
    TouchLayout touch_layout() const override { return TouchLayout::None; }
    bool update_prompts() const override { return true; }
    bool update_notice() const override { return loaded_ && !intro_ && !ask_ && slash_ > 1.5f; }
    bool clickable(float x, float y) const override { return hit(x, y) >= 0; }

    void on_event(App& app, const SDL_Event& e) override {
        const PointerEvent pe = pointer_event(e);
        if (pe.kind != PointerEvent::Kind::Up) return;
        if (intro_) return leave_intro(app);
        const int h = hit(pe.x, pe.y);
        if (h < 0) return;
        if (ask_) return ask_choose(app, h - kAskHit);
        tap(app, h);
        if (app.pushing()) scene_.release(app); // (another screen opened: the live scene goes)
    }

    void update(App& app, double dt_d) override {
        struct Leaving { // another screen pushed: the live scene goes (its race's memory, the other's to use)
            App& app;
            HomeScenes& scene;
            ~Leaving() {
                if (app.pushing()) scene.release(app);
            }
        } leaving{app, scene_};
        if (!loaded_) begin_intro();
        // The scenes wait for the window's shape (the first frame's render; a full-screen window takes a moment to get
        // its size) and, on the start screen, for the logo to land: their loading must not hold up its animation.
        const bool hold = !shaped_ || (intro_ && intro_fixed_ < 0 && intro_t_ < intro::kCrash + 0.7);
        if (!hold)
        scene_.update(app, dt_d,
                      app.config().get("video", "menu_background").value_or("recorded") == "live" ? HomeScene::Mode::Live
                                                                                                  : HomeScene::Mode::Recorded,
                      aspect_);
        const float dt = std::min(float(dt_d), 1.0f / 20);
        const u64 now = SDL_GetTicks();
        if (loaded_ && content_ != app.content_revision()) { // (the GT4 disc's courses and cars came or went)
            db_ok_ = app.vfs() && db_.load(*app.vfs());
            read_data(app);
            place_cursor(false);
        }
        content_ = app.content_revision();
        if (loaded_ && db_ok_ && !intro_) warm_menu_data(app); // (the settings pages' data, on a thread)
        if (!loaded_ || now - last_tick_ > 250) resume(app); // first frame, or back from another screen
        if (edit_in_ >= 0 && !intro_ && edit_in_-- == 0) return activate(app, true);
        last_tick_ = now;
        if (intro_) return update_intro(app, dt);
        mod_shop().poll(app); // (a download going on from the Mod Shop)
        music(app, dt);

        slash_ += dt; // (before the GT4 question's return: the start screen's wipe finishes over it)
        const MenuInput& m = app.menu();
        if (ask_) return update_ask(app, m);
        // On the menu itself only (no panel open): Triangle (Esc, Backspace) closes the game, as the power button does;
        // Select (Tab) goes back to the start screen.
        if (!open_ && m.pressed(PadButton::Triangle)) return app.quit();
        if (!open_ && m.pressed(PadButton::Select)) return replay_intro(app);
        if (m.pressed(PadButton::L1)) switch_tab(app, -1);
        if (m.pressed(PadButton::R1)) switch_tab(app, +1);
        if (!open_) {
            if (focus_tiles_) {
                if (int hz = m.horizontal()) move_tile(app, hz);
                if (m.vertical() < 0) focus_tiles_ = false, sound(app, "cursor"), place_cursor(true);
                if (m.pressed(PadButton::Cross)) open_tile(app, tile_);
            } else {
                if (int hz = m.horizontal()) switch_tab(app, hz);
                if (m.vertical() > 0) focus_tiles_ = true, sound(app, "cursor"), place_cursor(true);
                if (m.pressed(PadButton::Cross)) open_panel(app);
            }
        } else {
            const int n = item_count();
            const bool grid = tab_ == kSettings || tab_ == kExtras;
            if (grid) {
                if (int hz = m.horizontal()) move_item(app, hz);
                if (int vt = m.vertical()) move_item(app, vt * 4);
            } else {
                if (int hz = m.horizontal()) switch_tab(app, hz);
                if (int vt = m.vertical()) move_item(app, vt);
            }
            if (m.pressed(PadButton::Cross) && tab_ == kShop) return open_panel(app);
            if (m.pressed(PadButton::Cross) && n > 0) activate(app, false);
            if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) close_panel(app);
        }

        shard_.step(dt);
        tab_shard_.step(dt);
        for (int i = 0; i < kTabs; ++i) {
            tab_grow_[size_t(i)].to = i == tab_ ? 1.1f : 1.0f;
            tab_grow_[size_t(i)].step(dt, 260, 13);
        }
        for (size_t i = 0; i < grow_.size(); ++i) {
            grow_[i].to = int(i) == item_ ? (tab_ == kSettings || tab_ == kExtras ? 1.18f : 1.2f) : 1.0f;
            grow_[i].step(dt, 260, 13);
        }
        open_t_.to = open_ ? 1.0f : 0.0f;
        open_t_.step(dt, 120, 22);
    }

    void render(App& app, Ui& ui) override {
        SDL_Renderer* r = ui.renderer();
        aspect_ = ui.width() / ui.height();
        shaped_ = true;
        g_pixel = 1.0f / ui_font::pixels_per_unit(r);
        // The design fills the window's shorter way; the longer way's extra (ex_ across on 21:9, ey_ down on
        // 16:10 and 4:3) goes between what is anchored left or top and what is anchored right or bottom.
        view_.k = std::min(ui.width() / kDesignW, ui.height() / kDesignH);
        view_.ox = 0, view_.oy = 0;
        view_.w = ui.width() / view_.k, view_.h = ui.height() / view_.k;
        const float ex = std::max(0.0f, view_.w - kDesignW), ey = std::max(0.0f, view_.h - kDesignH);
        if (ex != ex_ || ey != ey_) ex_ = ex, ey_ = ey, place_cursor(false); // (a new window shape: the cursor's box moved)
        const View& v = view_;
        hits_.clear();

        if (intro_) {
            render_intro(app, ui);
            if (slash_ < 0.5f) wipe(r, intro::ease_in_out(slash_ / 0.5f));
            return;
        }
        draw_scene(app, ui);
        const float open = std::clamp(open_t_.x, 0.0f, 1.0f);
        if (open < 0.99f) draw_caption(ui, 1 - open);
        if (open > 0.01f) ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, u8(115 * open)});

        draw_top(ui);
        if (open < 0.99f) draw_tiles(ui, 1 - open);
        if (open > 0.01f) draw_panel(ui, open);
        draw_adding(app, ui);
        if (ask_) draw_ask(app, ui);
        else draw_prompts(ui);

        // The slash wipe when a panel opens.
        if (slash_ < 0.5f) wipe(r, intro::ease_in_out(slash_ / 0.5f));
        (void)v;
    }

private:
    // --- the GT4 disc ---
    // Once, the first time the menu opens without a GT4 disc: whether the player has one to add (from the mockup
    // approved 2026-12-26). [gt4] asked = on once answered; Settings has it from then on.
    static constexpr int kAskHit = 300;
    bool ask_ = false;
    int ask_sel_ = 0;
    int content_ = 0; // App::content_revision as last read
    void ask_choose(App& app, int which) {
        if (which < 0 || which > 1) return;
        ask_sel_ = which;
        sound(app, which == 0 ? "ok" : "cancel");
        if (which == 0) return app.show_gt4_dialog(); // (open until a disc is chosen)
        end_ask(app);
    }
    void end_ask(App& app) {
        ask_ = false;
        app.config().set("gt4", "asked", "on");
        app.save_config();
    }
    void update_ask(App& app, const MenuInput& m) {
        if (!app.gt4_disc().empty()) return end_ask(app); // (added)
        if (const int hz = m.horizontal(); hz && ask_sel_ != (hz > 0)) ask_sel_ = hz > 0, sound(app, "cursor");
        if (m.pressed(PadButton::Cross)) return ask_choose(app, ask_sel_);
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) ask_choose(app, 1);
    }
    void draw_ask(App& app, Ui& ui) {
        SDL_Renderer* r = ui.renderer();
        const View& v = view_;
        ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 166});
        hits_.clear(); // (nothing behind it)
        const float x = 480 + ex_ / 2, y = 300 + ey_ / 2, w = 960, h = 462;
        ui.fill(v.x(x), v.y(y), v.s(w), v.s(h), Color{14, 11, 12, 242});
        ui.fill(v.x(x), v.y(y), v.s(w), v.s(4), kRed);
        ui.text_face(FontFace::Wide, v.s(14), v.x(x + 40), v.y(y + 48), "OPTIONAL", kRedHi);
        Style t;
        t.em = v.s(54), t.color = kCream;
        label(ui, v.x(x + 40), v.y(y + 104), "GOT GRAN TURISMO 4 TOO?", t);
        const std::string bad = app.gt4_error().substr(0, app.gt4_error().find(". ")); // (its first sentence)
        std::string line = bad.empty() ? "Add a disc image made from your own copy and its tracks and cars join the game." : bad + ".";
        Style b = plain(FontFace::Body, v.s(23), bad.empty() ? Color{214, 210, 206} : kAmber);
        b.scale = std::min(1.0f, v.s(w - 80) / std::max(1.0f, text_w(b, line)));
        label(ui, v.x(x + 40), v.y(y + 156), line, b);
        const std::pair<size_t, const char*> counts[] = {{gt4::course_list().size(), "MORE COURSES"}, {gt4::car_count(), "MORE CARS"}};
        for (int i = 0; i < 2; ++i) {
            const float sx = x + 40 + float(i) * 220;
            Style n;
            n.em = v.s(46), n.color = kAmber;
            label(ui, v.x(sx), v.y(y + 240), std::to_string(counts[i].first), n);
            ui.text_face(FontFace::Wide, v.s(12), v.x(sx), v.y(y + 266), counts[i].second, kDim);
        }
        ui.text_face(FontFace::Body, v.s(20), v.x(x + 470), v.y(y + 226), "Everything else works without it. You can", kDim);
        ui.text_face(FontFace::Body, v.s(20), v.x(x + 470), v.y(y + 254), "add it any time in Settings \xe2\x80\xba Discs.", kDim);
        auto button = [&](int which, float bx, float bw, const char* s) {
            const bool on = ask_sel_ == which;
            const float X = v.x(bx), Y = v.y(y + 318), W = v.s(bw), H = v.s(84);
            poly(r, {{X + W * 0.04f, Y + H * 0.08f}, {X + W, Y}, {X + W * 0.96f, Y + H}, {X, Y + H}}, on ? kRed : Color{42, 37, 38});
            Style st;
            st.em = v.s(on ? 38 : 34), st.color = on ? Color{255, 255, 255} : Color{214, 210, 206};
            label(ui, X + (W - text_w(st, s)) / 2, Y + H / 2 + v.s(13), s, st);
            add_hit(bx, y + 318, bw, 84, kAskHit + which);
        };
        button(0, x + 40, 520, "ADD GT4 DISC");
        button(1, x + 580, 340, "NOT NOW");
        ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + ey_), "{Cross} Select    {Left/Right} Choose    {Triangle} Not now", Color{214, 210, 206});
    }
    // The GT4 disc's courses and cars being made, at the top right.
    void draw_adding(App& app, Ui& ui) {
        const gt4::Prebuild* p = app.gt4_adding();
        if (!p || !p->total()) return;
        const View& v = view_;
        const float x = 1420 + ex_, y = open_ ? 890 + ey_ : 178, w = 456; // (a panel open: under its card)
        ui.fill(v.x(x), v.y(y), v.s(w), v.s(118), Color{18, 14, 15, 219});
        Style t;
        t.em = v.s(28), t.color = kCream;
        label(ui, v.x(x + 24), v.y(y + 42), "Adding Gran Turismo 4", t);
        ui.text_face(FontFace::Body, v.s(18), v.x(x + 24), v.y(y + 70),
                     std::to_string(p->done()) + " of " + std::to_string(p->total()) + ". You can keep playing.", kDim);
        ui.fill(v.x(x + 24), v.y(y + 88), v.s(w - 48), v.s(8), Color{58, 51, 52});
        ui.fill(v.x(x + 24), v.y(y + 88), v.s((w - 48) * float(p->done()) / float(p->total())), v.s(8), kRed);
    }

    // --- state ---
    bool loaded_ = false;
    u64 last_tick_ = 0;
    bool music_tried_ = false, scripted_ = false;
    bool intro_song_ = false; // the start screen's song goes on into the menu
    View view_;
    race_logo::Logo logo_; // the game's own mark: for a disc without GT3's logo
    // GT3's logo, from the disc: the start screen's and the menu's corner.
    SizedTexture disc_logo_;
    float disc_logo_w_ = 0, disc_logo_h_ = 0;
    // Each icon at the two sizes it is drawn: the tabs' and the Settings and Extras tiles'.
    std::array<SizedTexture, sport_icons::kCount> icons_, big_icons_;
    int tab_ = 0, item_ = 0, tile_ = 0;
    bool open_ = false, focus_tiles_ = false;
    Spring open_t_;
    float slash_ = 1;
    Shard shard_, tab_shard_;
    std::array<Spring, kTabs> tab_grow_;
    std::vector<Spring> grow_;
    std::array<int, kTabs> remembered_{}; // each panel's selection
    int first_ = 0;                       // the list's first row shown
    static constexpr int kRows = 10;      // rows a list shows
    // data
    std::vector<RaceRow> races_;
    std::vector<ChampRow> champs_;
    std::vector<GridItem> settings_, extras_;
    std::string car_name_, car_class_, car_spec_;
    sport::SupportedBy supported_;
    bool covered_ = false; // drawing the backdrop of another page
    int edit_in_ = -1;     // (tests: GT3R_HOME edit=<frames>)
    data::CarDatabase db_;
    bool db_ok_ = false;
    // last frame's hit boxes (window units): tabs 0..5, items 100+, tiles 200+
    struct Hit {
        UiRect r;
        int id;
    };
    std::vector<Hit> hits_;
    // --- the start screen (see intro above) ---
    bool intro_ = false, intro_music_ = false, intro_ready_ = false, intro_split_ = false;
    double intro_t_ = 0;    // seconds into getacar: its audible position while it plays, the clock after
    double intro_wait_ = 0; // seconds shown (a scene that never readies lets Start through after 2 minutes)
    float intro_fixed_ = -1; // (tests: GT3R_INTRO=<s> holds the moment shown)
    float intro_press_ = 0, intro_bg_ = 0, intro_leave_ = -1;
    SizedTexture intro_g_, intro_t_tex_, intro_txt_, intro_white_;
    Rng shake_rng_{7};

    void begin_intro() {
        const char* fixed = SDL_getenv("GT3R_INTRO");
        if (g_intro_done || (!fixed && (SDL_getenv("GT3R_HOME") || SDL_getenv("GT3R_HOME_BG")))) return;
        intro_ = true;
        if (fixed) intro_fixed_ = float(std::atof(fixed));
    }
    void split_intro_logo() {
        if (intro_split_ || disc_logo_.rgba.empty()) return;
        intro_split_ = true;
        std::vector<u8> g, t, txt;
        intro::split_logo(disc_logo_.rgba, disc_logo_.w, disc_logo_.h, g, t, txt);
        for (auto [dst, src] : {std::pair{&intro_g_, &g}, std::pair{&intro_t_tex_, &t}, std::pair{&intro_txt_, &txt}})
            dst->rgba = std::move(*src), dst->w = disc_logo_.w, dst->h = disc_logo_.h;
        intro_white_.rgba = disc_logo_.rgba, intro_white_.w = disc_logo_.w, intro_white_.h = disc_logo_.h;
        for (size_t i = 0; i < intro_white_.rgba.size(); i += 4) intro_white_.rgba[i] = intro_white_.rgba[i + 1] = intro_white_.rgba[i + 2] = 255;
    }
    // Select on the menu: the start screen again, from the top (getacar, the logo), the scenes already playing.
    void replay_intro(App& app) {
        sound(app, "cancel");
        intro_ = true, intro_music_ = false, intro_ready_ = false;
        intro_t_ = 0, intro_wait_ = 0;
        intro_press_ = 0, intro_bg_ = 0, intro_leave_ = -1;
        slash_ = 1;
    }
    bool intro_can_start() const { return intro_ready_ && intro_t_ >= intro::kCrash + 0.6 && intro_leave_ < 0; }
    void leave_intro(App& app) {
        if (!intro_can_start()) return;
        intro_leave_ = 0, slash_ = 0;
        sound(app, "ok");
    }
    void update_intro(App& app, float dt) {
        AudioEngine& audio = app.audio();
        if (!intro_music_ && app.vfs()) {
            intro_music_ = true;
            audio.stop_music();
            if (intro_fixed_ < 0) audio.play_sequence(*app.vfs(), std::string("bgm:") + std::to_string(bgm::kCarGet) + ":once", bgm::kMenuVolume);
            intro_t_ = 0;
        }
        intro_wait_ += dt;
        if (dt >= 0.049f && intro_t_ < intro::kPulse) LOG_INFO("Start screen: a slow frame at %.2f s (%d ms or more)", intro_t_, int(dt * 1000));
        if (intro_fixed_ >= 0) {
            intro_t_ = intro_fixed_;
        } else if (audio.bgm().current() == bgm::kCarGet && audio.bgm().playing(audio)) {
            // Its position as heard, the clock between its steps (it moves a buffer at a time).
            const double heard = audio.music_audible_position();
            intro_t_ += dt;
            if (heard <= 0) intro_t_ = 0; // (not heard yet)
            else if (std::abs(heard - intro_t_) > 0.08) intro_t_ = heard;
            else intro_t_ += (heard - intro_t_) * 0.1;
        } else {
            intro_t_ += dt;
        }
        intro_ready_ = intro_ready_ || scene_.ready() || intro_wait_ > 120 || intro_fixed_ >= 0;
        if (intro_can_start() || intro_leave_ >= 0) {
            intro_press_ = std::min(1.0f, intro_press_ + dt / 0.5f);
            intro_bg_ = std::min(1.0f, intro_bg_ + dt / 1.5f);
        }
        const MenuInput& m = app.menu();
        if (m.pressed(PadButton::Cross) || m.pressed(PadButton::Start)) leave_intro(app);
        if (intro_leave_ >= 0) {
            intro_leave_ += dt;
            slash_ += dt;
            if (intro_leave_ >= 0.225f) { // the wipe covers the middle: the menu under it from here
                intro_ = false, g_intro_done = true;
                intro_song_ = true; // (the start screen's song plays on to its end; the menu's mix after it)
                music_tried_ = true;
                place_cursor(false);
            }
        }
    }
    // The slash wipe (a red band, then a white one, leaning like the menu's type), `e` 0..1 across.
    void wipe(SDL_Renderer* r, float e) {
        const View& v = view_;
        const float x0 = -900 + e * (v.w + 1800), sk = 0.445f * (v.h + 200); // skewX(-24deg)
        auto band = [&](float x, float w, Color c) {
            poly(r, {{v.x(x + sk), v.y(-100)}, {v.x(x + w + sk), v.y(-100)}, {v.x(x + w), v.y(v.h + 100)}, {v.x(x), v.y(v.h + 100)}}, c);
        };
        band(x0, 400, kRed);
        band(x0 + 434, 46, Color{255, 255, 255});
    }
    // Text with its letters spaced `sp` apart, centred on `cx`.
    void spaced(Ui& ui, float cx, float baseline, std::string_view s, const Style& st, float sp) {
        float w = -sp;
        for (char c : s) w += text_w(st, std::string_view(&c, 1)) + sp;
        float x = cx - w / 2;
        for (char c : s) {
            label(ui, x, baseline, std::string_view(&c, 1), st);
            x += text_w(st, std::string_view(&c, 1)) + sp;
        }
    }
    void render_intro(App& app, Ui& ui) {
        using namespace intro;
        SDL_Renderer* r = ui.renderer();
        const float W = ui.width(), H = ui.height();
        View v = view_; // the design centred in the window
        v.ox = (W - kDesignW * v.k) / 2, v.oy = (H - kDesignH * v.k) / 2;
        const float t = float(intro_t_);

        // The scenes (drawn while they record too, covered until Start can be pressed), dimmed; a warm dark
        // backdrop rising with the swell before them.
        ui.fill(0, 0, W, H, Color{0, 0, 0});
        const bool shown = scene_.draw(app, ui);
        const float bg = shown ? ease_in_out(intro_bg_) : 0;
        ui.fill(0, 0, W, H, Color{0, 0, 0, u8(std::lround(255 * (1 - 0.55f * bg)))});
        const float warm = (1 - bg) * clamp01(clamp01((t - kSwell0) / (kSwell1 - kSwell0)) * 0.9f + decay(t, 0, 0.5f) * 0.3f);
        if (warm > 0.003f) {
            auto a = [&](Color c) { return with_alpha(c, warm); };
            quad(r, 0, 0, W, H, a({34, 22, 20}), a({22, 18, 20}), a({10, 8, 9}), a({16, 10, 9}));
            quad(r, 0, 0, W * 0.45f, H, a({120, 30, 6, 70}), a({120, 30, 6, 0}), a({120, 30, 6, 0}), a({120, 30, 6, 50}));
            quad(r, W * 0.6f, 0, W * 0.4f, H, a({120, 30, 6, 0}), a({120, 30, 6, 40}), a({120, 30, 6, 30}), a({120, 30, 6, 0}));
        }
        const Color clear{0, 0, 0, 0};
        quad(r, 0, 0, W, H * 0.25f, Color{0, 0, 0, 90}, Color{0, 0, 0, 90}, clear, clear);
        quad(r, 0, H * 0.6f, W, H * 0.4f, clear, clear, Color{0, 0, 0, 190}, Color{0, 0, 0, 190});
        quad(r, 0, 0, W * 0.3f, H, Color{0, 0, 0, 130}, clear, clear, Color{0, 0, 0, 130});
        quad(r, W * 0.7f, 0, W * 0.3f, H, clear, Color{0, 0, 0, 130}, Color{0, 0, 0, 130}, clear);

        // The crash shakes the mark and what is round it.
        const float rr = t - kCrash, sh = rr >= 0 && rr < 0.35f ? (1 - rr / 0.35f) * 6 : 0;
        View sv = v;
        sv.ox += v.s(shake_rng_.j(sh / 2)), sv.oy += v.s(shake_rng_.j(sh / 2));

        // The glow behind: rising through the roll, bright at the crash, breathing on the kicks after.
        float kick = 0;
        for (float k : kKicks) kick = std::max(kick, decay(t, k, 0.35f));
        const float ga = t >= kCrash ? std::min(1.0f, 0.25f + 0.5f * kick + 0.5f * std::max(0.0f, 1 - rr / 0.6f))
                                     : 0.35f * clamp01((t - kRoll0) / (kCrash - kRoll0));
        if (ga > 0.003f) glow(r, sv.x(960), sv.y(380), sv.s(320), sv.s(180), Color{255, 86, 38, u8(140 * ga)}, Color{220, 58, 18, u8(38 * ga)});

        // The mark: the G and the T step in a hit at a time, each lit on its hit; they lock in through the roll while
        // the GRAN TURISMO line flickers on faster and faster; all of it lands, punched, on the crash.
        int n = 0;
        float flash = 0;
        for (int i = 0; i < kHitCount; ++i) {
            if (t >= kHits[i]) n = i + 1;
            flash = std::max(flash, decay(t, kHits[i], 0.14f));
        }
        const float step = float(n) / kHitCount;
        float gO = n ? 0.18f + 0.55f * step : 0, tO = gO, gX = -90 * (1 - step), tX = 90 * (1 - step), txO = 0;
        if (t >= kRoll0 && t < kCrash) {
            const float q = (t - kRoll0) / (kCrash - kRoll0), hz = 8 + 40 * q;
            gO = tO = 0.75f + 0.2f * q, gX = tX = 0;
            txO = std::sin(t * hz * 6.2831853f) > 0 ? 0.25f + 0.6f * q : 0.05f;
        }
        float punch = 1 + 0.03f * flash;
        if (t >= kCrash) gO = tO = txO = 1, gX = tX = 0, punch = 1 + 0.08f * std::max(0.0f, 1 - rr / 0.25f);
        const bool even = n > 0 && (n - 1) % 2 == 0;
        const float mw = disc_logo_w_ * 1.15f, mh = disc_logo_h_ * 1.15f, cy = 250 + mh / 2;
        split_intro_logo();
        auto piece = [&](SizedTexture& st, float dx, float op, float lit) {
            if (op <= 0.004f || disc_logo_h_ <= 0) return;
            SDL_Texture* tex = st.at(r, v.s(mw) / g_pixel, v.s(mh) / g_pixel); // (made at the resting size)
            if (!tex) return;
            const SDL_FRect d{sv.x(960 + (-mw / 2 + dx) * punch), sv.y(cy - mh / 2 * punch), sv.s(mw * punch), sv.s(mh * punch)};
            auto at = [&](float ox, float oy, float a) {
                SDL_SetTextureAlphaMod(tex, u8(std::clamp(a, 0.0f, 1.0f) * 255));
                const SDL_FRect o{d.x + ox, d.y + oy, d.w, d.h};
                SDL_RenderTexture(r, tex, nullptr, &o);
            };
            SDL_SetTextureColorMod(tex, 0, 0, 0); // its shadow, soft and below; a dark rim
            for (int i = 0; i < 5; ++i) at(v.s(float(i % 3 - 1) * 5), v.s(6 + float(i / 3) * 4), op * 0.16f);
            for (int i = 0; i < 8; ++i) at(v.s(1.2f) * std::cos(float(i) * 0.785f), v.s(1.2f) * std::sin(float(i) * 0.785f), op * 0.55f);
            SDL_SetTextureColorMod(tex, 255, 255, 255);
            at(0, 0, op);
            if (lit > 0.003f) { // brighter: itself again, added
                SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_ADD);
                for (float a = 2.2f * lit; a > 0; a -= 1) at(0, 0, op * std::min(1.0f, a));
                SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            }
            SDL_SetTextureAlphaMod(tex, 255);
        };
        piece(intro_g_, gX, gO, even ? flash : flash * 0.3f);
        piece(intro_t_tex_, tX, tO, even ? flash * 0.3f : flash);
        piece(intro_txt_, 0, txO, 0);
        if (disc_logo_h_ <= 0 && t >= kCrash && logo_.ok) { // (not on this disc: the game's own mark)
            const float k = 0.8f, w = logo_.whole.w * k, h = logo_.whole.h * k;
            const SDL_FRect o{sv.x(960 - w / 2), sv.y(250), sv.s(w), sv.s(h)};
            if (SDL_Texture* tex = logo_.whole.tex.at(r, o.w / g_pixel, o.h / g_pixel)) SDL_RenderTexture(r, tex, nullptr, &o);
        }

        // A light sweeps the mark through the roll.
        if (t >= kRoll0 && t < kCrash + 0.4f && disc_logo_h_ > 0)
            if (SDL_Texture* wt = intro_white_.at(r, v.s(mw) / g_pixel, v.s(mh) / g_pixel)) {
                const float q = (t - kRoll0) / (kCrash + 0.4f - kRoll0), u = mw / 460;
                const float c = (-230 + 920 * q) * u, half = 138 * u;
                std::vector<SDL_Vertex> vs;
                for (float y : {0.0f, mh}) {
                    const float xc = c - 0.268f * (y - mh / 2);
                    for (int k = -1; k <= 1; ++k) {
                        const float x = std::clamp(xc + float(k) * half, 0.0f, mw);
                        vs.push_back({{sv.x(960 + (x - mw / 2) * punch), sv.y(cy + (y - mh / 2) * punch)},
                                      {1, 1, 1, k == 0 ? 0.85f : 0.0f}, {x / mw, y / mh}});
                    }
                }
                const int idx[] = {0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4};
                SDL_SetTextureBlendMode(wt, SDL_BLENDMODE_ADD);
                SDL_RenderGeometry(r, wt, vs.data(), int(vs.size()), idx, 12);
            }

        // Each drum hit: a blade (the menu's slash) cuts past the mark, on alternate sides.
        for (int i = 0; i < kHitCount; ++i) {
            const float d = t - kHits[i];
            if (d < 0 || d >= 0.22f) continue;
            const float k = d / 0.22f, len = 260 + 60 * float(i % 3), sx = 0.4f + 0.6f * std::min(1.0f, k * 3);
            const float left = i % 2 == 0 ? 700 - len * 0.2f - k * 120 : 1220 - len * 0.8f + k * 120, top = 300 + float((i * 53) % 140);
            const float bcx = left + len / 2, bcy = top + 7, rad = -14 * 3.14159265f / 180, cs = std::cos(rad), sn = std::sin(rad);
            auto P = [&](float x, float y) -> SDL_FPoint {
                const float lx = (x - len / 2) * sx, ly = y - 7;
                return {sv.x(bcx + lx * cs - ly * sn), sv.y(bcy + lx * sn + ly * cs)};
            };
            const Color c = i % 4 == 1 || i % 4 == 3 ? Color{255, 225, 210} : kRedHi;
            poly(r, {P(0, 8.4f), P(len, 0), P(len * 0.98f, 5.6f), P(len * 0.01f, 14)}, with_alpha(c, 1 - k));
        }

        // The crash: a ring out of the mark, RACE EDITION stamped under it.
        if (rr >= 0 && rr < 0.9f) ring(r, sv.x(960), sv.y(375), sv.s((20 + rr * 1500) / 2), sv.s(3), Color{255, 120, 70, u8(230 * (1 - rr / 0.9f))});
        if (t >= kCrash + 0.08f && disc_logo_h_ > 0) {
            const float k = clamp01((t - kCrash - 0.08f) / 0.18f), s = 1.7f - 0.7f * ease_out(k);
            Style sp;
            sp.em = sv.s(64 * s), sp.color = with_alpha(kRedHi, k);
            spaced(ui, sv.x(960), sv.y(532 + 19 * s), race_logo::kUnder, sp, sv.s(5 * s));
        }

        // The menu's heading slash under it: drawn out with the swell, thrown wider on the crash.
        {
            float rw = ease_out((t - kSwell0) / (kSwell1 - kSwell0)) * 260 + decay(t, 0, 0.6f) * 220;
            if (t >= kCrash) rw = 520 + 500 * std::max(0.0f, 1 - rr / 0.5f);
            const float xmax = std::min(1.0f, rw / 520) * 640, sx = t >= kCrash ? 1 + 0.25f * std::max(0.0f, 1 - rr / 0.4f) : 1;
            const float rad = -3 * 3.14159265f / 180, cs = std::cos(rad), sn = std::sin(rad);
            auto draw = [&](std::vector<SDL_FPoint> p, Color c) {
                std::vector<SDL_FPoint> out; // (clipped at x = xmax)
                for (size_t i = 0; i < p.size(); ++i) {
                    const SDL_FPoint a = p[i], b = p[(i + 1) % p.size()];
                    if (a.x <= xmax) out.push_back(a);
                    if ((a.x <= xmax) != (b.x <= xmax)) out.push_back({xmax, a.y + (b.y - a.y) * (xmax - a.x) / (b.x - a.x)});
                }
                if (out.size() < 3) return;
                for (SDL_FPoint& q : out) {
                    const float x = q.x * sx, y = q.y - 30;
                    q = {sv.x(660 + x * cs - y * sn), sv.y(610 + x * sn + y * cs)};
                }
                poly(r, out, c);
            };
            if (xmax > 1) {
                draw({{0, 31.2f}, {640, 0}, {633.6f, 18}, {3.84f, 37.2f}}, Color{255, 225, 210});
                draw({{12.8f, 27}, {576, 3.6f}, {572.8f, 12.6f}, {14.72f, 33.6f}}, kRed);
            }
        }

        // PRESS START: the menu's jagged red button, once the scenes are ready and the mark has landed; its letters
        // pulse from the beat (two beats a pulse).
        if (intro_press_ > 0) {
            const float a = ease_in_out(intro_press_);
            glow(r, v.x(960), v.y(834), v.s(260), v.s(48), Color{255, 86, 38, u8(77 * a)}, Color{255, 86, 38, u8(31 * a)});
            auto P = [&](float px, float py) -> SDL_FPoint { return {v.x(750 + 420 * px), v.y(800 + 66 * py)}; };
            auto shade = [&](float py) {
                const Color top{255, 106, 58}, mid{220, 58, 18}, bot{169, 42, 8};
                return with_alpha(py < 0.55f ? mix(top, mid, py / 0.55f) : mix(mid, bot, (py - 0.55f) / 0.45f), a);
            };
            const float pts[6][2] = {{0.04f, 0.09f}, {0.6f, 0}, {1, 0.03f}, {0.96f, 1}, {0.4f, 0.94f}, {0, 1}};
            SDL_FPoint p[6];
            Color c[6];
            for (int i = 0; i < 6; ++i) p[i] = P(pts[i][0], pts[i][1]), c[i] = shade(pts[i][1]);
            fan(r, p, 6, c);
            const float pt = float(intro_t_) - kPulse;
            const float pu = pt >= 0 ? 0.5f + 0.5f * std::cos(std::fmod(pt / kBeats2, 1.0f) * 6.2831853f) : 1;
            Style bs;
            bs.em = v.s(36), bs.color = with_alpha(Color{255, 255, 255}, a * (0.3f + 0.7f * pu)), bs.outline = false;
            spaced(ui, v.x(960), v.y(846), "PRESS START", bs, v.s(2.2f));
            const std::string hint = Ui::expand_prompts("{Cross} Start");
            const float hw = ui_font::width(FontFace::Wide, v.s(11), hint);
            ui.text_face(FontFace::Wide, v.s(11), v.x(960) - hw / 2, v.y(890), hint, with_alpha(Color{244, 241, 238, 77}, a));
        }
        const std::string ver = "v" GT3R_VERSION;
        ui.text_face(FontFace::Wide, v.s(10), v.x(1880) - ui_font::width(FontFace::Wide, v.s(10), ver), v.y(1050), ver,
                     Color{244, 241, 238, 77});

        // The crash: a white flash, and the menu's slash wipe across.
        if (rr >= 0 && rr < 0.35f) ui.fill(0, 0, W, H, Color{255, 255, 255, u8(217 * (1 - rr / 0.35f))});
        if (rr >= 0 && rr < 0.5f) wipe(r, ease_in_out(rr / 0.5f));
    }


    static constexpr int kShopHit = 301;  // the Mod Shop's card
    static constexpr int kPowerHit = 300; // the power button (top right): closes the game (so does Triangle: Esc, Backspace)
    // --- input helpers ---
    int hit(float x, float y) const {
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
            if (it->r.contains(x, y)) return it->id;
        return -1;
    }
    void tap(App& app, int id) {
        if (id == kPowerHit) return open_ ? sound(app, "disable") : app.quit(); // (a panel open: not now)
        if (id == kShopHit) return open_panel(app);
        if (id < 100) {
            if (id == tab_ && open_ && id != kShop) return;
            tab_ = id;
            open_panel(app);
        } else if (id < 200) {
            const int i = id - 100;
            if (i == item_) activate(app, false);
            else item_ = i, sound(app, "cursor"), place_cursor(true);
        } else {
            open_tile(app, id - 200);
        }
    }
    void sound(App& app, const char* name) { picker_sound(app, name); }
    int item_count() const {
        switch (tab_) {
        case kRace: return int(races_.size()) + 1;
        case kChamp: return int(champs_.size()) + 1;
        case kTime: return 1;
        case kDay: return 1;
        case kOnline: return 0; // (coming soon: a card only)
        case kShop: return 0;   // (a page of its own)
        case kSettings: return int(settings_.size());
        case kExtras: return int(extras_.size());
        default: return 0;
        }
    }
    void switch_tab(App& app, int d) {
        remembered_[size_t(tab_)] = item_;
        tab_ = (tab_ + d + kTabs) % kTabs;
        item_ = std::min(remembered_[size_t(tab_)], std::max(0, item_count() - 1));
        focus_tiles_ = false;
        sound(app, "cursor");
        grow_.assign(size_t(std::max(1, item_count())), Spring{});
        if (open_) slash_ = 1;
        place_cursor(true);
    }
    void move_item(App& app, int d) {
        const int n = item_count();
        if (n <= 0) return;
        const int to = std::clamp(item_ + d, 0, n - 1);
        if (to == item_) return sound(app, "disable");
        item_ = to;
        sound(app, "cursor");
        place_cursor(true);
    }
    void move_tile(App& app, int d) {
        const int to = std::clamp(tile_ + d, 0, 2);
        if (to == tile_) return sound(app, "disable");
        tile_ = to;
        sound(app, "cursor");
        place_cursor(true);
    }
    void open_panel(App& app) {
        if (tab_ == kShop) { // its own page, at once
            open_ = false, focus_tiles_ = false;
            sound(app, "ok");
            return app.push(make_mod_shop_screen(0));
        }
        if (!open_) slash_ = 0;
        open_ = true;
        focus_tiles_ = false;
        item_ = std::min(remembered_[size_t(tab_)], std::max(0, item_count() - 1));
        grow_.assign(size_t(std::max(1, item_count())), Spring{});
        sound(app, "ok");
        place_cursor(false);
    }
    void close_panel(App& app) {
        remembered_[size_t(tab_)] = item_;
        open_ = false;
        sound(app, "cancel");
        place_cursor(true);
    }
    void open_tile(App& app, int t) {
        sound(app, "ok");
        if (t == 0) { // continue the championship
            for (const ChampRow& c : champs_)
                if (!c.finished) return app.push(make_quick_race_screen("champ=" + c.section));
            tab_ = kChamp;
            return open_panel(app);
        }
        if (t == 1) {
            if (!races_.empty()) return app.push(make_quick_race_screen(races_.front().request + ",focus=start"));
            tab_ = kRace;
            return open_panel(app);
        }
        app.push(make_quick_race_screen("page=tt")); // (the Time Trial page)
    }
    // Cross: open it (a race or a championship: its page in Quick race, on its Start button; a tile: its screen).
    void activate(App& app, bool edit = false) {
        (void)edit; // (tests' edit= hook; Cross and it open the same now)
        switch (tab_) {
        case kRace:
            sound(app, "ok");
            if (item_ >= int(races_.size())) return app.push(make_quick_race_screen("page=custom"));
            app.push(make_quick_race_screen(races_[size_t(item_)].request + ",focus=start")); // (its page first, on Start race)
            return;
        case kChamp:
            sound(app, "ok");
            if (item_ >= int(champs_.size())) return app.push(make_quick_race_screen("champ=new"));
            app.push(make_quick_race_screen("champ=" + champs_[size_t(item_)].section)); // (its page, on Start)
            return;
        case kTime:
            sound(app, "ok");
            app.push(make_quick_race_screen("page=tt")); // (the Time Trial page)
            return;
        case kDay:
            sound(app, "ok");
            app.push(make_quick_race_screen("page=day")); // (the Track Day page)
            return;
        case kSettings:
        case kExtras: {
            const auto& items = tab_ == kSettings ? settings_ : extras_;
            if (item_ < int(items.size()) && items[size_t(item_)].open) {
                sound(app, "ok");
                items[size_t(item_)].open(app);
            }
            return;
        }
        default: sound(app, "disable"); return;
        }
    }

    // --- data ---
    void resume(App& app) {
        if (!loaded_) {
            loaded_ = true;
            load_art(app);
            db_ok_ = app.vfs() && db_.load(*app.vfs());
            build_grids(app);
#if !defined(SDL_PLATFORM_IOS) // (no picker for it there yet)
            ask_ = app.vfs() && app.gt4_disc().empty() && !app.config().get("gt4", "asked");
#endif
        }
        read_data(app);
        music_tried_ = false;
        if (const char* t = SDL_getenv("GT3R_HOME"); t && !scripted_) { // (tests: "tab=<n>[,item=<k>]" or "tiles=<k>")
            scripted_ = true;
            const std::string str = t;
            auto num = [&](const char* key) {
                const size_t at = str.find(key);
                return at == std::string::npos ? -1 : std::atoi(str.c_str() + at + std::strlen(key));
            };
            if (num("tiles=") >= 0) focus_tiles_ = true, tile_ = std::clamp(num("tiles="), 0, 2);
            if (num("tab=") >= 0) {
                tab_ = std::clamp(num("tab="), 0, kTabs - 1);
                open_ = true, slash_ = 1, open_t_.to = 1, open_t_.snap();
                grow_.assign(size_t(std::max(1, item_count())), Spring{});
                item_ = std::clamp(num("item="), 0, std::max(0, item_count() - 1));
                edit_in_ = num("edit="); // (",edit=<frames>": the item opened for editing that many frames on)
            }
        }
        place_cursor(false);
    }
    // The menu's music: a mix of GT3's menu pieces, shuffled, each played whole (its intro and its loop, again until
    // a minute or more has gone: it changes where the loop ends), then the next.
    struct Piece {
        const char* name; // music.inf id
        int sequence;     // music.seq index (its title in the comment)
        float length, loop_at; // the first pass's end, the loop's start (s; gt3tool seq)
    };
    static constexpr Piece kMix[] = {
        {"mini01", 0, 137.01f, 16.06f},   // main-01
        {"tune01", 1, 71.47f, 0.88f},     // tune-01
        {"license01", 2, 53.39f, 13.38f}, // lisence
        {"dealer01", 3, 160.91f, 15.45f}, // dealer-01
        {"option01", 5, 43.69f, 0.05f},   // option
        {"gtmenu01", 7, 54.17f, 0.83f},   // mapmenu
        {"home01", 8, 109.75f, 12.53f},   // home2
    };
    static float piece_time(const Piece& p) {
        float t = p.length;
        while (t < 60) t += p.length - p.loop_at;
        return t;
    }
    void next_piece(App& app) {
        constexpr size_t n = std::size(kMix);
        if (mix_order_.empty()) {
            for (size_t i = 0; i < n; ++i) mix_order_.push_back(i);
            mix_i_ = n; // (shuffled below)
        }
        if (++mix_i_ >= n) { // a new round: shuffled, not starting with the piece just played
            const size_t last = mix_order_.back();
            std::shuffle(mix_order_.begin(), mix_order_.end(), mix_rng_);
            if (mix_order_.front() == last) std::swap(mix_order_.front(), mix_order_.back());
            mix_i_ = 0;
        }
        mix_t_ = 0;
        LOG_INFO("Menu music: %s", kMix[mix_order_[mix_i_]].name);
        app.audio().play_sequence(*app.vfs(), std::string(kMix[mix_order_[mix_i_]].name), bgm::kMenuVolume);
    }
    bool mix_playing(App& app) const {
        if (mix_order_.empty() || mix_i_ >= mix_order_.size()) return false;
        AudioEngine& a = app.audio();
        const int seq = a.replaced_sequence() >= 0 ? a.replaced_sequence() : a.sequencer().current();
        return a.sequence_playing() && seq == kMix[mix_order_[mix_i_]].sequence;
    }
    void music(App& app, double dt = 0) {
        if (!app.vfs()) return;
        if (intro_song_) { // the start screen's song still playing: the mix waits for its end
            AudioEngine& a = app.audio();
            if (a.bgm().current() == bgm::kCarGet && a.bgm().playing(a)) return;
            intro_song_ = false;
            music_tried_ = true;
            next_piece(app);
            return;
        }
        if (!music_tried_) { // (the menu shown again: its piece goes on if it still plays)
            music_tried_ = true;
            if (!mix_playing(app)) next_piece(app);
            return;
        }
        if (mix_order_.empty() || mix_i_ >= mix_order_.size()) return;
        mix_t_ += dt;
        // (stopped by something else, a race's music: the mix again; a second's grace for the piece to begin)
        if (mix_t_ >= piece_time(kMix[mix_order_[mix_i_]]) || (mix_t_ > 1 && !mix_playing(app))) next_piece(app);
    }
    std::vector<size_t> mix_order_;
    size_t mix_i_ = 0;
    double mix_t_ = 0;
    std::mt19937 mix_rng_{std::random_device{}()};
    std::string course_name(const std::string& label) const {
        if (db_ok_)
            for (const data::Course& c : db_.courses())
                if (c.label == label) return c.name.empty() ? c.label : ascii(game_name(c.name));
        return db_ok_ && !label.empty() ? game::missing_course_name(label) : label;
    }
    std::string car_name(const std::string& label) const {
        if (!db_ok_) return label;
        std::string base = label;
        if (const data::Car* c = db_.car(base)) return c->latin_name.empty() ? c->label : ascii(game_name(c->latin_name));
        if (const data::CarVariant* v = db_.variant(base); v && v->car != base) return car_name(v->car);
        for (const data::CarVariant& v : db_.arcade_cars())
            if (v.label == base && v.car != base && db_.car(v.car)) return car_name(v.car);
        return label.empty() ? label : game::missing_car_name(label);
    }
    RaceRow race_row(App& app, const IniDocument& cfg, const std::string& section) const {
        RaceRow r;
        r.section = section;
        r.name = ascii(cfg.get(section, "name").value_or(""));
        r.course = course_name(cfg.get(section, "course").value_or(""));
        r.car = car_name(cfg.get(section, "car").value_or(""));
        r.laps = std::max(1, std::atoi(cfg.get(section, "laps").value_or("3").c_str()));
        r.cars = int(OpponentGrid::labels(cfg, section).size()) + 1;
        if (cfg.get(section, "qualifying").value_or("off") == "on")
            r.qualifying = std::atoi(cfg.get(section, "qualifying_minutes").value_or("0").c_str());
        r.practice = std::atoi(cfg.get(section, "practice_minutes").value_or("0").c_str());
        r.tod = race::TimeOfDay::time_name(race::TimeOfDay::time_index(cfg.get(section, "time_of_day").value_or("track")));
        if (const std::string label = cfg.get(section, "course").value_or("");
            r.tod != race::TimeOfDay::time_name(0) && app.vfs() && course_own_time(*app.vfs(), label))
            r.tod = race::TimeOfDay::time_name(0); // (a course with its own time keeps it, whatever the race has saved)
        // (the player's group first; a multiclass race's others: its classes, or themes with Race by, game::group_key)
        const bool multi = cfg.get(section, "multiclass").value_or("off") == "on";
        const bool themes = multi && cfg.get(section, "multi_by").value_or("class") == "theme";
        std::vector<std::string> chosen;
        for (int k = 1; multi && k <= 4; ++k) chosen.push_back(cfg.get(section, (themes ? "theme" : "class") + std::to_string(k)).value_or(""));
        const std::string mine = game::group_key_in(cfg.get(section, "car").value_or(""), chosen, themes);
        if (!mine.empty()) r.classes.push_back(game::group_name(mine));
        if (multi && !mine.empty()) { // (as the Classes page has them: the player's group takes my_slot when no slot has it)
            std::array<std::string, 4> slot{};
            for (int k = 0; k < 4; ++k) {
                const std::string g = cfg.get(section, (themes ? "theme" : "class") + std::to_string(k + 1)).value_or("");
                const bool known = themes ? game::is_theme_key(g) && !game::is_dropped_group(g) : game::race_classes().find_class(g) != nullptr;
                if (known && std::find(slot.begin(), slot.end(), g) == slot.end()) slot[size_t(k)] = g;
            }
            if (std::find(slot.begin(), slot.end(), mine) == slot.end())
                slot[size_t(std::clamp(std::atoi(cfg.get(section, "my_slot").value_or("0").c_str()), 0, 3))] = mine;
            for (const std::string& g : slot)
                if (!g.empty() && g != mine) r.classes.push_back(game::group_name(g));
        }
        return r;
    }
    void read_data(App& app) {
        const IniDocument& cfg = app.config();
        races_.clear();
        if (cfg.get("quickrace_custom", "course")) {
            RaceRow r = race_row(app, cfg, "quickrace_custom");
            r.name = "Last custom race";
            r.request = "page=custom";
            races_.push_back(r);
        }
        for (const IniDocument::Section& sec : cfg.sections())
            if (sec.name.rfind("quickrace_race", 0) == 0) {
                RaceRow r = race_row(app, cfg, sec.name);
                if (r.name.empty()) continue;
                r.request = "race=" + r.name;
                races_.push_back(r);
            }
        champs_.clear();
        for (const IniDocument::Section& sec : cfg.sections())
            if (sec.name.rfind("quickrace_champ", 0) == 0) {
                game::QuickChampionship c;
                c.read(cfg, sec.name);
                ChampRow row;
                row.section = sec.name, row.name = ascii(c.name), row.done = c.done(), row.rounds = int(c.rounds.size());
                row.finished = c.finished();
                row.cars = int(OpponentGrid::labels(cfg, sec.name).size()) + 1;
                if (!row.finished && row.done < row.rounds)
                    row.next = "R" + std::to_string(row.done + 1) + " · " + course_name(c.rounds[size_t(row.done)].course);
                else row.next = "Finished";
                const std::vector<int> order = c.standings(row.cars, {}, "");
                const std::vector<std::string> labels = OpponentGrid::labels(cfg, sec.name);
                for (size_t i = 0; i < order.size(); ++i) {
                    const int e = order[i];
                    if (e == 0) row.my_place = int(i) + 1;
                    if (row.top.size() < 4)
                        row.top.emplace_back(e == 0 ? std::string("You")
                                                    : car_name(size_t(e - 1) < labels.size() ? labels[size_t(e - 1)] : ""),
                                             c.points_of(e));
                }
                champs_.push_back(std::move(row));
            }
        // The car in the top bar: the last custom race's.
        const std::string car = cfg.get("quickrace_custom", "car").value_or(cfg.get("quickrace", "car").value_or(""));
        car_name_ = car_name(car), car_class_.clear(), car_spec_.clear();
        if (const game::CarClassEntry* ce = game::race_classes().car(car))
            if (const game::RaceClass* k = game::race_classes().find_class(ce->class_id)) {
                car_class_ = k->name;
                if (car_class_.size() > 26) car_class_ = car_class_.substr(0, 24) + "..."; // (a mod's title, clear of the tabs)
            }
        if (db_ok_)
            if (const data::Car* c = db_.car(car)) {
                const data::CarDatabase::Summary sm = db_.summarize(*c);
                std::string spec = ascii(sm.drive);
                const Units units = language_units(app.vfs() ? app.vfs()->language() : Language::US);
                if (sm.power_ps) spec += (spec.empty() ? "" : " · ") + std::to_string(game::display_power(float(sm.power_ps), units)) + " " + game::power_unit(units);
                if (sm.weight_kg) spec += (spec.empty() ? "" : " · ") + std::to_string(sm.weight_kg) + " kg";
                car_spec_ = spec;
            }
        item_ = std::min(item_, std::max(0, item_count() - 1));
        grow_.assign(size_t(std::max(1, item_count())), Spring{});
    }
    void build_grids(App& app) {
        namespace I = sport_icons;
        settings_ = {
            {I::kPad, "Controls", "Wheel, pad and keyboard.", [](App& a) { a.push(make_settings_screen(kSettingsTabControls)); }},
            {I::kScreen, "Display", "Resolution, frame rate and detail.", [](App& a) { a.push(make_settings_screen(1)); }},
            {I::kSound, "Sound", "Volumes and music.", [](App& a) { a.push(make_settings_screen(2)); }},
            {I::kRace, "Game", "Units, language, saving.", [](App& a) { a.push(make_settings_screen(0)); }},
            {I::kDisc, "Discs", "Your GT3 disc, disc library and GT4 disc.", [](App& a) { a.push(make_settings_screen(kSettingsTabDisc)); }},
        };
        if (developer_options(app))
            settings_.push_back({I::kDev, "Developer options", "Viewers, test screens and tools.", [](App& a) { a.push(make_developer_screen()); }, true});
#if !defined(SDL_PLATFORM_IOS)
        settings_.push_back({I::kQuit, "Quit game", "Back to the desktop.", [](App& a) { a.quit(); }, true});
#endif
        extras_ = {
            {I::kDb, "Car database", "Every car with its race class and theme.", [](App& a) { if (auto s = registered("database")) a.push(std::move(s)); }},
            {I::kMusic, "Jukebox", "The soundtrack from your disc.", [](App& a) { if (auto s = registered("jukebox")) a.push(std::move(s)); }},
            {I::kReplay, "Replays", "Watch, rename or delete your saved replays.", [](App& a) { if (auto s = registered("replays")) a.push(std::move(s)); }},
        };
    }
    void load_art(App& app) {
        for (int i = 0; i < sport_icons::kCount; ++i) {
            std::vector<u8> rgba(size_t(sport_icons::kSize * sport_icons::kSize * 4), 255);
            for (int p = 0; p < sport_icons::kSize * sport_icons::kSize; ++p) rgba[size_t(p * 4 + 3)] = sport_icons::kData[i][p];
            for (auto* set : {&icons_, &big_icons_}) {
                SizedTexture& t = (*set)[size_t(i)];
                t.rgba = rgba, t.w = t.h = sport_icons::kSize;
            }
        }
        race_logo::make(logo_);
        // GT3's logo from the disc's title screen (arcade1.pmb, page ar/push_start: the 400 x 250 element).
        if (!app.vfs()) return;
        std::string lang = app.language();
        if (!app.vfs()->exists("menu/" + lang + "/arcade1.pmb")) lang = "US";
        try {
            const menu::MenuScene scene = menu::MenuScene::load(*app.vfs(), "menu/" + lang + "/arcade1.pmb");
            for (const menu::Page& pg : scene.file().pages) {
                if (pg.name != "ar/push_start") continue;
                for (const menu::Layer& l : pg.layers)
                    for (const menu::Element& e : l.elements)
                        if (e.image && std::fabs(e.w - 400) < 1 && std::fabs(e.h - 250) < 1 && e.image->image < scene.images().size()) {
                            const menu::MenuImage& img = scene.images()[e.image->image];
                            if (img.rgba.empty()) continue;
                            // The mark and its GRAN TURISMO 3 line (rows 0-216 of 250), without the A-spec line under them.
                            const int rows = std::min(int(img.height), int(img.height) * 217 / 250);
                            const u8* bytes = reinterpret_cast<const u8*>(img.rgba.data());
                            disc_logo_.rgba.assign(bytes, bytes + size_t(img.width) * size_t(rows) * 4);
                            disc_logo_.w = int(img.width), disc_logo_.h = rows;
                            disc_logo_w_ = float(img.width), disc_logo_h_ = float(rows);
                            return;
                        }
            }
            LOG_WARN("Home: GT3's logo not found on the disc");
        } catch (const std::exception& ex) {
            LOG_WARN("Home: GT3's logo: %s", ex.what());
        }
    }

    // --- the shard's targets (design units) ---
    static constexpr float kTabW = 124;
    float tab_x(int i) const { return 260 + float(i) * kTabW + (i >= kSettings ? 26 : 0); }
    void place_cursor(bool animate) {
        if (tab_ == kRace || tab_ == kChamp || tab_ == kTime || tab_ == kDay) scroll_to_item();
        else first_ = 0;
        // The tab's shard: behind the tab's label.
        {
            const Style st = tab_style(tab_);
            const float w = ui_font::width(st.face, st.em, kTabLabels[tab_]) + 30;
            const float q = Rng{u32(tab_ * 17 + 5) * 3 + 1}.next();
            tab_shard_.to(tab_x(tab_) + kTabW / 2 - w / 2, 52, w, 30, q * 3 - 4.5f, u32(tab_ * 17 + 5), animate);
        }
        UiRect b;
        float rot = 0;
        u32 seed = 0;
        if (!open_) {
            if (!focus_tiles_) return shard_.placed = false, void();
            b = tile_rect(tile_);
            seed = u32(900 + tile_ * 7 + 3);
            rot = Rng{seed * 3 + 1}.next() * 4 - 2.5f;
        } else if (tab_ == kSettings || tab_ == kExtras) {
            b = grid_rect(item_);
            seed = u32(tab_ * 101 + item_ * 7 + 3);
            rot = Rng{seed * 3 + 1}.next() * 4 - 2.5f;
        } else if (item_count() > 0) {
            const UiRect row = row_rect(item_);
            b = {row.x - 8, row.y + 7, 1244 * (tab_ == kTime || tab_ == kDay ? 0.62f : 0.55f), row.h - 12};
            seed = u32(tab_ * 101 + item_ * 7 + 3);
            rot = Rng{seed * 3 + 1}.next() * 2.4f - 1.6f;
        } else {
            shard_.placed = false;
            return;
        }
        shard_.to(b.x, b.y, b.w, b.h, rot, seed, animate && shard_.placed);
    }
    // Layout (design units).
    static constexpr float kPanelTop = 225, kRowH = 66, kHeadH = 40;
    float ex_ = 0, ey_ = 0; // the window's width and height past 1920 x 1080 (design units)
    float list_w() const { return 1244 + ex_; }
    float col(float c) const { return c >= 700 ? c + ex_ : c; } // a list column: the right-hand ones move right
    UiRect row_rect(int i) const { return {44, kPanelTop + kHeadH + float(i - first_) * kRowH, list_w(), kRowH}; }
    bool row_shown(int i) const { return i >= first_ && i < first_ + kRows; }
    void scroll_to_item() {
        const int n = item_count();
        if (item_ < first_) first_ = item_;
        if (item_ >= first_ + kRows) first_ = item_ - kRows + 1;
        first_ = std::clamp(first_, 0, std::max(0, n - kRows));
    }
    UiRect grid_rect(int i) const {
        const float w = (1400 + ex_ * 0.75f - 6) / 4.0f;
        return {44 + float(i % 4) * (w + 2), kPanelTop + float(i / 4) * 192, w, 190};
    }
    UiRect tile_rect(int i) const {
        const float fr = (1832 + ex_ - 4) / 3.25f, w0 = fr * 1.25f;
        const float x = i == 0 ? 44 : i == 1 ? 44 + w0 + 2 : 44 + w0 + fr + 4;
        return {x, 892 + ey_, i == 0 ? w0 : fr, 122};
    }
    Style tab_style(int i) const {
        Style s;
        s.em = 19, s.color = i == tab_ ? Color{255, 255, 255} : Color{200, 196, 192};
        s.heavy = true;
        return s;
    }
    void add_hit(float x, float y, float w, float h, int id) {
        const View& v = view_;
        hits_.push_back({{v.x(x), v.y(y), v.s(w), v.s(h)}, id});
    }

    // --- drawing ---
    // A still behind the menu (GT3R_HOME_BG=<png>: framing checks until the recorded scenes play), else none.
    SDL_Texture* still_ = nullptr;
    float still_w_ = 0, still_h_ = 0;
    bool still_tried_ = false;
    SDL_Texture* still(SDL_Renderer* r) {
        if (still_tried_) return still_;
        still_tried_ = true;
        const char* path = SDL_getenv("GT3R_HOME_BG");
        if (!path) return nullptr;
        try {
            const std::optional<Bytes> bytes = read_host_file(path);
            if (!bytes) throw std::runtime_error("cannot be read");
            const PngImage img = decode_png(*bytes);
            still_ = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, int(img.width), int(img.height));
            if (still_) {
                SDL_UpdateTexture(still_, nullptr, img.rgba.data(), int(img.width * 4));
                SDL_SetTextureScaleMode(still_, SDL_SCALEMODE_LINEAR);
                still_w_ = float(img.width), still_h_ = float(img.height);
            }
        } catch (const std::exception& e) {
            LOG_WARN("Home: background %s: %s", path, e.what());
        }
        return still_;
    }
    // The background scenes in turn (home_scene.h):
    // Tokyo R246, the C-West RAZO Silvia parked by the wall under the 200 m board's flashing arrows, seen low over its
    // right rear quarter, its lamps lit; focused on its tail, the course soft behind; a little more contrast and colour
    // than the race.
    // Seattle's first corner at sunset (framed with the free camera, screen_race_scene_edit.cpp): the Corvette C5R in
    // the run-off before the tyre wall, its lamps lit, seen long-lens from in front, the running chevrons and the
    // grandstand soft behind it; the same contrast and colour as R246.
    // Special Stage Route 11 at night (framed with the free camera): the Castrol Mugen NSX side-on, long-lens, the Ferris
    // wheel lit up and soft behind it; the same contrast and colour. The wheel is held still (it turns too slowly to
    // see, and never loops): its lights' own cycle, 10.5 s, loops.
    HomeScenes scene_{{
        {"r246_razo", "course=akasaka,car=razo_silvia_01,music=0,scene=1,scene_pos=3830:3.8,scene_f=1.0,scene_focus=1.4,"
                      "scene_lights=1,tod=13,scene_contrast=0.04:0.22,scene_saturation=1.2,"
                      "scene_cam=1.05:-0.3:3.2:-4.5:2.7:55:-6"},
        {"seattle_c5r", "course=seattle,car=corvette_cr5_00,music=0,scene=1,scene_pos=500.97:13.31:-69.85,scene_f=5.6,"
                        "scene_focus=9,scene_lights=1,tod=18,scene_contrast=0.04:0.22,scene_saturation=1.2,"
                        "scene_cam=4.24:-0.92:-9.72:-153.95:4.58:15:-0.01"},
        {"route11_nsx", "course=route11,car=castrol_nsx_00,music=0,scene=1,scene_still_parts=1,"
                        "scene_pos=4091.97:13.72:-66.03,scene_f=2.8,"
                        "scene_focus=24.3,scene_lights=1,scene_contrast=0.04:0.22,scene_saturation=1.2,"
                        "scene_cam=-23.71:-0.07:-5.41:100.49:1.19:15:-0.01"},
    }};
    // Each scene's caption (the mockup's, top right under the bar): its course (db label) and car (db label), the
    // moment and the place.
    struct Caption {
        const char *course, *car, *moment;
    };
    static constexpr Caption kCaptions[] = {
        {"akasaka", "razo_silvia_01", "Afternoon \xc2\xb7 under the 200 m board"},
        {"seattle", "corvette_cr5_00", "Sunset \xc2\xb7 turn one"},
        {"route11", "castrol_nsx_00", "Night \xc2\xb7 by the Ferris wheel"},
    };
    void draw_caption(Ui& ui, float alpha) {
        if (SDL_getenv("GT3R_HOME_SCENE")) return; // (tests: one scene of other keys)
        const View& v = view_;
        const HomeScenes::Shown sh = scene_.shown();
        auto one = [&](int i, float a) {
            if (i < 0 || size_t(i) >= std::size(kCaptions) || a < 0.01f) return;
            const Caption& c = kCaptions[size_t(i)];
            const float right = v.x(1876 + ex_);
            Style ts;
            ts.em = v.s(26), ts.color = with_alpha(kCream, a);
            const std::string title = course_name(c.course);
            label(ui, right - text_w(ts, title), v.y(140), title, ts);
            std::string sub = car_name(c.car) + " \xc2\xb7 " + c.moment;
            for (char& ch : sub) ch = char(std::toupper(u8(ch)));
            const float sw = ui_font::width(FontFace::Wide, v.s(11), sub);
            for (int k = 0; k < 4; ++k) // (a soft dark halo: legible over a bright picture)
                ui.text_face(FontFace::Wide, v.s(11), right - sw + v.s(k < 2 ? 1.5f : -0.5f), v.y(160) + v.s(k % 2 ? 1.5f : -0.5f),
                             sub, Color{0, 0, 0, u8(110 * a)});
            ui.text_face(FontFace::Wide, v.s(11), right - sw, v.y(160), sub, with_alpha(Color{226, 222, 218}, a));
        };
        one(sh.current, alpha * (1 - sh.fade));
        one(sh.next, alpha * sh.fade);
    }
    float aspect_ = 16.0f / 9.0f;
    bool shaped_ = false; // aspect_ is the window's (rendered once)
    void draw_scene(App& app, Ui& ui) {
        SDL_Renderer* r = ui.renderer();
        const float W = ui.width(), H = ui.height();
        bool shown = false;
        if (SDL_Texture* t = still(r)) { // (tests: GT3R_HOME_BG) covering the window, cropped to its shape
            const float k = std::max(W / still_w_, H / still_h_);
            const SDL_FRect d{(W - still_w_ * k) / 2, (H - still_h_ * k) / 2, still_w_ * k, still_h_ * k};
            SDL_RenderTexture(r, t, nullptr, &d);
            shown = true;
        } else {
            shown = scene_.draw(app, ui);
        }
        if (shown) { // darker under the bars
            quad(r, 0, 0, W, H * 0.22f, Color{0, 0, 0, 130}, Color{0, 0, 0, 130}, Color{0, 0, 0, 0}, Color{0, 0, 0, 0});
            quad(r, 0, H * 0.62f, W, H * 0.38f, Color{0, 0, 0, 0}, Color{0, 0, 0, 0}, Color{0, 0, 0, 170}, Color{0, 0, 0, 170});
            return;
        }
        // Placeholder until the recorded scenes (step 2): a dark warm gradient with GT3 red at the edges.
        quad(r, 0, 0, W, H, Color{34, 22, 20}, Color{22, 18, 20}, Color{10, 8, 9}, Color{16, 10, 9});
        quad(r, 0, 0, W * 0.45f, H, Color{120, 30, 6, 70}, Color{120, 30, 6, 0}, Color{120, 30, 6, 0}, Color{120, 30, 6, 50});
        quad(r, W * 0.6f, 0, W * 0.4f, H, Color{120, 30, 6, 0}, Color{120, 30, 6, 40}, Color{120, 30, 6, 30}, Color{120, 30, 6, 0});
        quad(r, 0, H * 0.7f, W, H * 0.3f, Color{0, 0, 0, 0}, Color{0, 0, 0, 0}, Color{0, 0, 0, 170}, Color{0, 0, 0, 170});
    }
    // A rectangle (render units) moved onto whole output pixels, so a texture made at its pixel size is not resampled.
    static SDL_FRect on_pixels(float x, float y, float w, float h) {
        const float px = g_pixel;
        return {std::round(x / px) * px, std::round(y / px) * px, std::round(w / px) * px, std::round(h / px) * px};
    }
    void icon(SDL_Renderer* r, int which, float cx, float cy, float size, Color c, bool big = false) {
        if (which < 0 || which >= sport_icons::kCount) return;
        SDL_Texture* t = (big ? big_icons_ : icons_)[size_t(which)].at(r, size / g_pixel, size / g_pixel);
        if (!t) return;
        SDL_SetTextureColorMod(t, c.r, c.g, c.b);
        SDL_SetTextureAlphaMod(t, c.a);
        const SDL_FRect d = on_pixels(cx - size / 2, cy - size / 2, size, size);
        SDL_RenderTexture(r, t, nullptr, &d);
    }
    void disc(SDL_Renderer* r, float cx, float cy, float rad, bool on, float scale) {
        const View& v = view_;
        const float R = v.s(rad * scale);
        const Color top = on ? Color{255, 122, 60} : Color{185, 185, 180}, mid = on ? kRed : kDisc, low = on ? Color{169, 42, 8} : Color{108, 108, 104};
        // A shaded disc: shadow, body (lighter on top), and a darker rim below.
        const int n = 72;
        std::vector<SDL_FPoint> p;
        std::vector<Color> c;
        for (int i = 0; i < n; ++i) {
            const float a = float(i) / float(n) * 6.2831853f;
            p.push_back({v.x(cx) + std::cos(a) * R, v.y(cy) + std::sin(a) * R + v.s(2)});
            c.push_back(Color{0, 0, 0, 120});
        }
        fan(r, p.data(), n, c.data());
        p.clear(), c.clear();
        for (int i = 0; i < n; ++i) {
            const float a = float(i) / float(n) * 6.2831853f;
            p.push_back({v.x(cx) + std::cos(a) * R, v.y(cy) + std::sin(a) * R});
            const float t = (std::sin(a) + 1) / 2; // 0 top, 1 bottom
            c.push_back(t < 0.5f ? mix(top, mid, t * 2) : mix(mid, low, (t - 0.5f) * 2));
        }
        fan(r, p.data(), n, c.data());
    }
    void draw_top(Ui& ui) {
        SDL_Renderer* r = ui.renderer();
        const View& v = view_;
        ui.fill(0, 0, ui.width(), v.y(88), Color{14, 12, 13, 77});
        quad(r, 0, v.y(87), v.x(250), v.s(2), kRed, kRed, kRed, kRed);
        quad(r, v.x(250), v.y(87), v.s(190), v.s(2), kRed, with_alpha(kRed, 0), with_alpha(kRed, 0), kRed);
        ui.fill(v.x(250), v.y(87), ui.width() - v.x(250), v.s(1), Color{255, 255, 255, 15});
        // GT3's logo from the disc (as on the start screen), RACE EDITION under it; the game's own mark on a disc without it.
        if (disc_logo_h_ > 0) {
            const float h = 68, w = h * disc_logo_w_ / disc_logo_h_;
            const SDL_FRect dst = on_pixels(v.x(24), v.y(3), v.s(w), v.s(h));
            if (SDL_Texture* t = disc_logo_.at(r, dst.w / g_pixel, dst.h / g_pixel)) SDL_RenderTexture(r, t, nullptr, &dst);
            Style under;
            under.em = v.s(17), under.color = kRedHi;
            label(ui, v.x(24 + w / 2) - text_w(under, race_logo::kUnder) / 2, v.y(84), race_logo::kUnder, under);
        } else if (logo_.ok) {
            const float k = 0.232f;
            const SDL_FRect dst = on_pixels(v.x(30), v.y(2), v.s(logo_.whole.w * k), v.s(logo_.whole.h * k));
            if (SDL_Texture* t = logo_.whole.tex.at(r, dst.w / g_pixel, dst.h / g_pixel)) SDL_RenderTexture(r, t, nullptr, &dst);
        }

        // Tabs.
        if (!covered_) tab_shard_.draw(r, v, 1);
        for (int i = 0; i < kTabs; ++i) {
            const float x = tab_x(i), cx = x + kTabW / 2;
            if (i == kSettings) ui.fill(v.x(x - 13), v.y(22), v.s(1), v.s(44), Color{255, 255, 255, 23});
            const float g = tab_grow_[size_t(i)].x;
            disc(r, cx, 31, 21, i == tab_, i == tab_ ? 1 + (g - 1) * 1.2f : 1);
            icon(r, kTabIcons[i], v.x(cx), v.y(31), v.s(26), Color{20, 20, 20});
            Style st = tab_style(i);
            st.em = v.s(st.em);
            st.scale = g;
            const float w = text_w(st, kTabLabels[i]);
            label(ui, v.x(cx) - w / 2, v.y(78), kTabLabels[i], st);
            add_hit(x, 0, kTabW, 88, i);
        }

        // The power button at the right end (closes the game), then the car and the clock.
        // Its key under it, as the tabs' names are under theirs (Triangle's prompt: Esc on the keyboard).
        // Only on the menu itself: with a panel open it fades back (unavailable).
        const float pcx = 1876 + ex_ - 21, pcy = 31, avail = covered_ ? 0.3f : 1 - 0.7f * std::clamp(open_t_.x, 0.0f, 1.0f);
        disc(r, pcx, pcy, 21, false, 1);
        icon(r, sport_icons::kQuit, v.x(pcx), v.y(pcy), v.s(24), Color{20, 20, 20});
        {
            const std::string key = Ui::expand_prompts("{Triangle}");
            const float kw = ui_font::width(FontFace::Wide, v.s(12), key);
            ui.text_face(FontFace::Wide, v.s(12), v.x(pcx) - kw / 2, v.y(78), key, Color{214, 210, 206});
        }
        if (avail < 0.99f) // (the bar's colour over it)
            ui.fill(v.x(pcx - 32), v.y(4), v.s(64), v.s(82), Color{14, 12, 13, u8(255 * (1 - avail) * 0.85f)});
        add_hit(pcx - 30, 0, 60, 88, kPowerHit);
        ui.fill(v.x(pcx - 47), v.y(22), v.s(1), v.s(44), Color{255, 255, 255, 30});
        const float right = pcx - 73; // the clock's right end
        if (covered_) { // (behind a page: the clock alone; the page shows the car)
            char clock[8];
            const std::time_t now = std::time(nullptr);
            std::strftime(clock, sizeof clock, "%H:%M", std::localtime(&now));
            Style cs;
            cs.em = v.s(30), cs.color = kAmber, cs.heavy = true;
            label(ui, v.x(right) - text_w(cs, clock), v.y(54), clock, cs);
            return;
        }
        char clock[8];
        const std::time_t now = std::time(nullptr);
        std::strftime(clock, sizeof clock, "%H:%M", std::localtime(&now));
        Style cs;
        cs.em = v.s(30), cs.color = kAmber, cs.heavy = true;
        const float cw = text_w(cs, clock);
        label(ui, v.x(right) - cw, v.y(54), clock, cs);
        float x = v.x(right) - cw - v.s(26);
        ui.fill(x, v.y(22), v.s(1), v.s(44), Color{255, 255, 255, 30});
        x -= v.s(26);
        Style ns;
        ns.em = v.s(20), ns.color = kInk;
        const float nw = text_w(ns, car_name_);
        const Style specs = plain(FontFace::Wide, v.s(13), kAmber);
        const float sw = ui_font::width(specs.face, specs.em, car_spec_);
        const float block = std::max(nw, sw);
        label(ui, x - block, v.y(42), car_name_, ns);
        ui.text_face(specs.face, specs.em, x - block, v.y(62), car_spec_, specs.color);
        if (!car_class_.empty()) {
            Style ks;
            ks.em = v.s(15), ks.color = Color{255, 255, 255}, ks.outline = false, ks.shadow = false;
            const float kw = text_w(ks, car_class_) + v.s(16);
            const float kx = x - block - v.s(14) - kw;
            ui.fill(kx, v.y(33), kw, v.s(22), kRed);
            label(ui, kx + v.s(8), v.y(50), car_class_, ks);
        }
    }
    void tag(Ui& ui, float x, float y, std::string_view s) { // a small tilted red tag, design units
        const View& v = view_;
        Style st = plain(FontFace::Wide, v.s(12), Color{255, 255, 255});
        const float w = ui_font::width(st.face, st.em, s) + v.s(18);
        const float X = v.x(x), Y = v.y(y), H = v.s(25), sk = v.s(5);
        poly(ui.renderer(), {{X + sk, Y - v.s(1)}, {X + w + sk, Y - v.s(3)}, {X + w - sk, Y + H - v.s(1)}, {X - sk, Y + H + v.s(1)}}, kRed);
        label(ui, X + v.s(9), Y + v.s(17), s, st);
    }
    void draw_tiles(Ui& ui, float alpha) {
        SDL_Renderer* r = ui.renderer();
        const View& v = view_;
        if (focus_tiles_ && !open_) shard_.draw(r, v, alpha);
        for (int i = 0; i < 3; ++i) {
            const UiRect t = tile_rect(i);
            const float X = v.x(t.x), Y = v.y(t.y), W = v.s(t.w), H = v.s(t.h), c1 = v.s(26), c2 = v.s(22);
            if (!(focus_tiles_ && i == tile_))
                poly(r, {{X, Y}, {X + W - c1, Y}, {X + W, Y + c1}, {X + W, Y + H}, {X + c2, Y + H}, {X, Y + H - c2}},
                     with_alpha(Color{18, 14, 15}, 0.5f * alpha));
            add_hit(t.x, t.y, t.w, t.h, 200 + i);
            std::string k, title, desc;
            float progress = -1;
            if (i == 0) {
                k = "CONTINUE CHAMPIONSHIP";
                const ChampRow* c = nullptr;
                for (const ChampRow& row : champs_)
                    if (!row.finished) { c = &row; break; }
                if (c) {
                    title = c->name + " · Round " + std::to_string(c->done + 1) + " of " + std::to_string(c->rounds);
                    desc = c->next.substr(c->next.find("· ") == std::string::npos ? 0 : c->next.find("· ") + 2);
                    if (c->my_place > 0 && c->done > 0) desc += " · You are " + std::to_string(c->my_place) + (c->my_place == 1 ? "st" : c->my_place == 2 ? "nd" : c->my_place == 3 ? "rd" : "th");
                    progress = c->rounds ? float(c->done) / float(c->rounds) : 0;
                } else {
                    title = "New championship", desc = "A series of your custom races, with points.";
                }
            } else if (i == 1) {
                k = "LAST RACE";
                if (!races_.empty()) {
                    const RaceRow& rr = races_.front();
                    title = rr.course;
                    desc = std::to_string(rr.cars) + " cars · " + std::to_string(rr.laps) + " laps · " + rr.tod;
                } else {
                    title = "Build a race", desc = "Any car, any grid, any course.";
                }
            } else {
                k = "TIME TRIAL";
                title = "Beat your ghost", desc = "Any car on any course, alone on track.";
            }
            const bool on = focus_tiles_ && i == tile_ && !open_;
            tag(ui, t.x + 22, t.y + 16, k);
            Style ts;
            ts.em = v.s(30), ts.color = with_alpha(kCream, alpha), ts.scale = on ? 1.06f : 1;
            label(ui, X + v.s(22), Y + v.s(74), title, ts);
            Style ds = plain(FontFace::Body, v.s(18), with_alpha(on ? Color{255, 255, 255} : kDim, alpha));
            ui.text_face(ds.face, ds.em, X + v.s(22), Y + v.s(98), desc, ds.color);
            if (progress >= 0) {
                ui.fill(X + v.s(22), Y + v.s(110), W - v.s(44), v.s(4), Color{255, 255, 255, 30});
                quad(r, X + v.s(22), Y + v.s(110), (W - v.s(44)) * progress, v.s(4), kRed, kAmber, kAmber, kRed);
            }
        }
    }
    void draw_prompts(Ui& ui) {
        const View& v = view_;
        std::string s = open_ ? "{Cross} Select    {Triangle} Back    {L1} {R1} Switch tab" : "{Cross} Select    {L1} {R1} Switch tab";
        ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + ey_), s, Color{214, 210, 206});
    }
    void heading(Ui& ui, float alpha) {
        SDL_Renderer* r = ui.renderer();
        const View& v = view_;
        const std::string name = kTabNames[tab_];
        std::string first = name, rest;
        if (size_t sp = name.find(' '); sp != std::string::npos) first = name.substr(0, sp), rest = name.substr(sp);
        Style h;
        h.em = v.s(70), h.color = with_alpha(kCream, alpha), h.rot = -3;
        std::string upper_first = first, upper_rest = rest;
        for (char& c : upper_first) c = char(std::toupper(c));
        for (char& c : upper_rest) c = char(std::toupper(c));
        const float x = v.x(48), base = v.y(190);
        const float w1 = text_w(h, upper_first), w = w1 + text_w(h, upper_rest);
        // The slash behind it: white-pink, then red, cutting up to the right.
        const float rad = -3 * 3.14159265f / 180, cs = std::cos(rad), sn = std::sin(rad);
        auto P = [&](float dx, float dy) -> SDL_FPoint { return {x + dx * cs - dy * sn, base + dx * sn + dy * cs}; };
        const float H = v.s(70) * 0.72f;
        poly(r, {P(-v.s(30), -H * 0.08f), P(w + v.s(110), -H * 0.7f), P(w + v.s(104), -H * 0.5f), P(-v.s(26), H * 0.1f)},
             with_alpha(Color{255, 225, 210}, alpha));
        poly(r, {P(-v.s(16), -H * 0.22f), P(w + v.s(80), -H * 0.62f), P(w + v.s(78), -H * 0.52f), P(-v.s(14), -H * 0.1f)},
             with_alpha(kRed, alpha));
        if (rest.empty()) {
            label(ui, x, base, upper_first, h);
        } else {
            Style h1 = h;
            h1.color = with_alpha(kRedHi, alpha);
            label(ui, x, base, upper_first, h1);
            label(ui, x + w1 * cs, base + w1 * sn, upper_rest, h);
        }
        ui.text_face(FontFace::Body, v.s(18), x + w + v.s(40), v.y(186), kTabHelp[tab_], with_alpha(kDim, alpha));
    }
    void draw_panel(Ui& ui, float alpha) {
        SDL_Renderer* r = ui.renderer();
        const View& v = view_;
        const float lift = (1 - alpha) * 14;
        (void)lift;
        heading(ui, alpha);
        if (tab_ == kSettings || tab_ == kExtras) {
            const auto& items = tab_ == kSettings ? settings_ : extras_;
            for (size_t i = 0; i < items.size(); ++i) {
                const UiRect g = grid_rect(int(i));
                const bool on = int(i) == item_;
                const float X = v.x(g.x), Y = v.y(g.y), W = v.s(g.w), H = v.s(g.h), c = v.s(22);
                if (!on) poly(r, {{X, Y}, {X + W - c, Y}, {X + W, Y + c}, {X + W, Y + H}, {X, Y + H}}, with_alpha(kGlass, alpha * 0.58f / 0.58f));
                add_hit(g.x, g.y, g.w, g.h, 100 + int(i));
            }
            shard_.draw(r, v, alpha);
            for (size_t i = 0; i < items.size(); ++i) {
                const UiRect g = grid_rect(int(i));
                const bool on = int(i) == item_;
                const float X = v.x(g.x), Y = v.y(g.y);
                disc(r, g.x + 24 + 27, g.y + 24 + 27, 27, false, 1);
                if (on) {
                    // A white disc on the red shard.
                    const int n = 72;
                    std::vector<SDL_FPoint> p;
                    for (int k = 0; k < n; ++k) {
                        const float a = float(k) / float(n) * 6.2831853f;
                        p.push_back({v.x(g.x + 51) + std::cos(a) * v.s(27), v.y(g.y + 51) + std::sin(a) * v.s(27)});
                    }
                    poly(r, p, Color{255, 246, 240});
                }
                icon(r, items[i].icon, v.x(g.x + 51), v.y(g.y + 51), v.s(30), Color{20, 20, 20}, true);
                Style ts;
                ts.em = v.s(28), ts.color = with_alpha(on ? Color{255, 255, 255} : items[i].quiet ? kDim : kCream, alpha);
                ts.scale = i < grow_.size() ? grow_[i].x : 1;
                label(ui, X + v.s(24), Y + v.s(150), items[i].title, ts);
                ui.text_face(FontFace::Body, v.s(14), X + v.s(24), Y + v.s(174), items[i].help,
                             with_alpha(on ? Color{255, 255, 255} : kDim, alpha));
            }
            return;
        }
        // A list on the left, a card on the right.
        const float LX = v.x(44), LY = v.y(kPanelTop);
        const int n = item_count();
        const int shown = std::min(n, kRows);
        const float list_h = kHeadH + float(std::max(1, shown)) * kRowH;
        ui.fill(LX, LY, v.s(list_w()), v.s(tab_ == kOnline || tab_ == kShop ? 0 : list_h), with_alpha(kGlass, alpha));
        const float CX = 1316 + ex_, CW = 560;
        auto row_text = [&](int i, float col, const std::string& s, bool name, Color c) {
            if (!row_shown(i)) return;
            const UiRect rr = row_rect(i);
            if (name) {
                Style st;
                st.em = v.s(23), st.color = c, st.scale = size_t(i) < grow_.size() ? grow_[size_t(i)].x : 1;
                label(ui, v.x(rr.x + this->col(col)), v.y(rr.y + 42), s, st);
            } else { // squeezed to its column (the next one starts 200 units on)
                Style st = plain(FontFace::Title, v.s(19), c);
                st.scale = std::min(1.0f, v.s(col >= 1100 ? 140 : 196) / std::max(1.0f, text_w(st, s)));
                label(ui, v.x(rr.x + this->col(col)), v.y(rr.y + 41), s, st);
            }
        };
        auto head = [&](std::initializer_list<std::pair<float, const char*>> cols) {
            ui.fill(LX, LY, v.s(list_w()), v.s(kHeadH), Color{0, 0, 0, u8(60 * alpha)});
            for (const auto& [x, t] : cols) ui.text_face(FontFace::Wide, v.s(12), v.x(44 + col(x)), v.y(kPanelTop + 26), t, with_alpha(kFaint, alpha));
            if (first_ > 0) ui.text_face(FontFace::Wide, v.s(11), v.x(44 + list_w() - 130), v.y(kPanelTop + 27), "MORE ABOVE", with_alpha(kAmber, alpha));
        };
        auto line = [&](int i) { ui.fill(LX, v.y(row_rect(i).bottom() - 1), v.s(list_w()), v.s(1), with_alpha(kLine, alpha)); };
        for (int i = first_; i < first_ + shown; ++i) add_hit(44, row_rect(i).y, list_w(), kRowH, 100 + i);
        if (first_ + kRows < n)
            ui.text_face(FontFace::Wide, v.s(11), v.x(44 + list_w() - 130), v.y(kPanelTop + list_h + 24), "MORE BELOW", with_alpha(kAmber, alpha));
        if (tab_ == kRace) {
            head({{24, "RACE"}, {740, "COURSE"}, {950, "FIELD"}, {1100, "LAPS"}});
            for (int i = first_; i < first_ + shown - 1; ++i) line(i);
            shard_.draw(r, v, alpha);
            for (int i = 0; i < int(races_.size()); ++i) {
                const RaceRow& rr = races_[size_t(i)];
                const bool on = i == item_;
                row_text(i, 24, rr.name, true, with_alpha(on ? Color{255, 255, 255} : kCream, alpha));
                row_text(i, 740, rr.course, false, with_alpha(on ? Color{255, 255, 255} : kDim, alpha));
                field(ui, i, rr.classes, rr.cars, alpha);
                laps(ui, i, std::to_string(rr.laps), alpha);
            }
            row_text(int(races_.size()), 24, "+ New race", true, with_alpha(item_ == int(races_.size()) ? Color{255, 255, 255} : kRedHi, alpha));
            card_race(ui, CX, CW, alpha);
        } else if (tab_ == kChamp) {
            head({{24, "CHAMPIONSHIP"}, {740, "NEXT ROUND"}, {950, "FIELD"}, {1100, "PROGRESS"}});
            for (int i = first_; i < first_ + shown - 1; ++i) line(i);
            shard_.draw(r, v, alpha);
            for (int i = 0; i < int(champs_.size()); ++i) {
                const ChampRow& c = champs_[size_t(i)];
                const bool on = i == item_;
                row_text(i, 24, c.name, true, with_alpha(on ? Color{255, 255, 255} : kCream, alpha));
                row_text(i, 740, c.next, false, with_alpha(on ? Color{255, 255, 255} : kDim, alpha));
                row_text(i, 950, std::to_string(c.cars) + " cars", false, with_alpha(kDim, alpha));
                const UiRect rr = row_rect(i);
                const float bx = v.x(rr.x + col(1100)), by = v.y(rr.y + 34), bw = v.s(120);
                ui.fill(bx, by, bw, v.s(3), Color{255, 255, 255, u8(36 * alpha)});
                const float p = c.rounds ? float(c.done) / float(c.rounds) : 0;
                quad(r, bx, by, bw * p, v.s(3), with_alpha(kRed, alpha), with_alpha(kAmber, alpha), with_alpha(kAmber, alpha), with_alpha(kRed, alpha));
            }
            row_text(int(champs_.size()), 24, "+ New championship", true,
                     with_alpha(item_ == int(champs_.size()) ? Color{255, 255, 255} : kRedHi, alpha));
            card_champ(ui, CX, CW, alpha);
        } else if (tab_ == kTime) {
            for (int i = first_; i < first_ + shown - 1; ++i) line(i);
            shard_.draw(r, v, alpha);
            row_text(0, 24, "Start a time trial", true, with_alpha(Color{255, 255, 255}, alpha));
            card(ui, CX, CW, alpha, "TIME TRIAL", "Alone on track",
                 {{"Cars", "Any car on the disc"}, {"Courses", "Any course"}, {"Ghost", "Your best lap"}, {"Replays", "Saved after each run"}},
                 "START TIME TRIAL");
        } else if (tab_ == kDay) {
            for (int i = first_; i < first_ + shown - 1; ++i) line(i);
            shard_.draw(r, v, alpha);
            row_text(0, 24, "Start a track day", true, with_alpha(Color{255, 255, 255}, alpha));
            card(ui, CX, CW, alpha, "TRACK DAY", "Open track, open pits",
                 {{"Cars", "You and up to 31 others"}, {"Courses", "Any course"}, {"Session", "No grid, no flag, no finish"}, {"Pits", "Change tyres, car or traffic"}},
                 "START A TRACK DAY");
        } else if (tab_ == kOnline) {
            card(ui, 44, 700, alpha, "COMING SOON", "Online",
                 {{"What", "Race other players online"}, {"Status", "Not ready yet"}}, "");
        } else if (tab_ == kShop) {
            card(ui, 44, 700, alpha, "FROM GTMODS.SITE", "Mod Shop",
                 {{"Cars", "Made by players"}, {"Tracks", "Made by players"}, {"Installed", "On, off, update or remove"}}, "OPEN THE MOD SHOP");
            const float h = 120 + 3 * 31 + 104;
            add_hit(44, kPanelTop, 700, h, kShopHit);
            supported_.draw(ui, view_, 44, kPanelTop + h + 24, false, alpha);
        }
    }
    // A small class chip (the player's red, others dark); returns its width (window units).
    float chip(Ui& ui, float x, float y, std::string s, bool mine, float alpha) {
        if (size_t p = s.find(" ("); p != std::string::npos) s.resize(p); // "Road S (supercars)": "Road S"
        const View& v = view_;
        Style st = plain(FontFace::Title, v.s(14), with_alpha(Color{255, 255, 255}, alpha));
        st.oblique = true;
        const float w = ui_font::width(st.face, st.em, s) + v.s(12);
        ui.fill(x, y, w, v.s(19), with_alpha(mine ? kRed : Color{70, 66, 66}, alpha));
        label(ui, x + v.s(6), y + v.s(15), s, st);
        return w;
    }
    void field(Ui& ui, int i, const std::vector<std::string>& classes, int cars, float alpha) {
        if (!row_shown(i)) return;
        const View& v = view_;
        const UiRect rr = row_rect(i);
        float x = v.x(rr.x + col(950));
        const float y = v.y(rr.y + 24);
        // (the player's class, then "+N" for a multiclass race's others: two names overran the laps column)
        if (!classes.empty()) {
            std::string first = classes[0];
            if (const size_t n = classes.size() > 1 ? 9 : 15; first.size() > 23) first = first.substr(0, first.find_last_not_of(' ', n) + 1) + "..."; // (a mod's title, clear of the laps)
            x += chip(ui, x, y, first, true, alpha) + v.s(5);
        }
        if (classes.size() > 1) x += chip(ui, x, y, "+" + std::to_string(classes.size() - 1), false, alpha) + v.s(5);
        ui.text_face(FontFace::Title, v.s(19), x + v.s(2), v.y(rr.y + 41), "x" + std::to_string(cars), with_alpha(kInk, alpha));
    }
    void laps(Ui& ui, int i, const std::string& s, float alpha) {
        if (!row_shown(i)) return;
        const View& v = view_;
        const UiRect rr = row_rect(i);
        Style st;
        st.em = v.s(24), st.color = with_alpha(kAmber, alpha);
        label(ui, v.x(rr.x + col(1100)), v.y(rr.y + 42), s, st);
    }
    void card(Ui& ui, float x, float w, float alpha, const std::string& k, const std::string& title,
              const std::vector<std::pair<std::string, std::string>>& rows, const std::string& button, bool table = false) {
        SDL_Renderer* r = ui.renderer();
        const View& v = view_;
        const float h = 120 + float(rows.size()) * 31 + (button.empty() ? 20 : 104);
        ui.fill(v.x(x), v.y(kPanelTop), v.s(w), v.s(h), with_alpha(kGlass, alpha));
        ui.text_face(FontFace::Wide, v.s(13), v.x(x + 28), v.y(kPanelTop + 40), k, with_alpha(kRedHi, alpha));
        Style ts;
        ts.em = v.s(36), ts.color = with_alpha(kCream, alpha);
        ts.scale = std::min(1.0f, v.s(w - 56) / std::max(1.0f, text_w(ts, title)));
        label(ui, v.x(x + 28), v.y(kPanelTop + 86), title, ts);
        float y = kPanelTop + 130;
        for (const auto& [a, b] : rows) {
            // table: a standings list, the values (points) at the right edge
            const float vx = table ? x + w - 28 - ui_font::width(FontFace::Title, 19, b) : x + 178;
            Style as = plain(FontFace::Title, v.s(19), with_alpha(table ? kInk : kDim, alpha));
            as.scale = std::min(1.0f, v.s(vx - x - 40) / std::max(1.0f, text_w(as, a)));
            label(ui, v.x(x + 28), v.y(y), a, as);
            Style bs = plain(FontFace::Title, v.s(19), with_alpha(table ? kAmber : kInk, alpha));
            bs.scale = std::min(1.0f, v.s(x + w - 28 - vx) / std::max(1.0f, text_w(bs, b)));
            label(ui, v.x(vx), v.y(y), b, bs);
            y += 31;
        }
        if (button.empty()) return;
        const float bx = v.x(x + 28), by = v.y(y + 12), bw = v.s(w - 56), bh = v.s(58), sk = v.s(16);
        poly(r, {{bx + sk, by + v.s(6)}, {bx + bw * 0.6f, by}, {bx + bw, by + v.s(2)}, {bx + bw - sk, by + bh}, {bx + bw * 0.4f, by + bh - v.s(4)}, {bx, by + bh}},
             with_alpha(kRed, alpha));
        Style bs;
        bs.em = v.s(28), bs.color = with_alpha(Color{255, 255, 255}, alpha);
        const float tw = text_w(bs, button);
        label(ui, bx + (bw - tw) / 2, by + v.s(40), button, bs);
    }
    void card_race(Ui& ui, float x, float w, float alpha) {
        if (item_ >= int(races_.size())) {
            card(ui, x, w, alpha, "NEW RACE", "Build a race",
                 {{"Grid", "1 to 32 cars"}, {"Classes", "Up to 4 in one race"}, {"Weekend", "Qualifying"}}, "BUILD A RACE");
            return;
        }
        const RaceRow& rr = races_[size_t(item_)];
        std::string weekend; // (no practice session: removed 2026-12-20)
        if (rr.qualifying >= 0)
            weekend += (weekend.empty() ? "" : " · ") + (rr.qualifying ? "Qualifying " + std::to_string(rr.qualifying) + " min" : std::string("Qualifying"));
        if (weekend.empty()) weekend = "Race only";
        card(ui, x, w, alpha, "CUSTOM RACE", rr.name,
             {{"Course", rr.course}, {"Your car", rr.car}, {"Field", std::to_string(rr.cars) + " cars · " + std::to_string(rr.laps) + " laps"},
              {"Weekend", weekend}, {"Time of day", rr.tod}},
             "RACE OPTIONS"); // (it opens the race's page, on Start race)
    }
    void card_champ(Ui& ui, float x, float w, float alpha) {
        if (item_ >= int(champs_.size())) {
            card(ui, x, w, alpha, "NEW CHAMPIONSHIP", "Start a series",
                 {{"Rounds", "2 to 12, any courses"}, {"Points", "25-20-16-13-11 ... top 15"}, {"Field", "Your last custom race's"}}, "CREATE");
            return;
        }
        const ChampRow& c = champs_[size_t(item_)];
        std::vector<std::pair<std::string, std::string>> rows;
        for (size_t i = 0; i < c.top.size(); ++i) rows.emplace_back(std::to_string(i + 1) + "  " + c.top[i].first, std::to_string(c.top[i].second) + " pts");
        if (rows.empty()) rows.emplace_back("Standings", "No rounds run yet");
        card(ui, x, w, alpha, c.finished ? "FINISHED" : "ROUND " + std::to_string(c.done + 1) + " OF " + std::to_string(c.rounds), c.name, rows,
             c.finished ? "VIEW" : "CHAMPIONSHIP OPTIONS", !c.top.empty()); // (it opens the series' page, on Start)
    }
};

} // namespace

std::unique_ptr<Screen> make_sport_home_screen() { return std::make_unique<SportHomeScreen>(); }

} // namespace gt3r
