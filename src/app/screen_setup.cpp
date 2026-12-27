// First-run screen (asks for the user's own Gran Turismo 3 disc image, or
// offers the recent ones when the remembered disc is gone), the home menu
// under the game (player screens) and Developer options (every other tool). Both lay out to the whole window (Screen::adaptive_ui) with
// finger-sized targets on phones.

#include "app/app.h"
#include "app/race_logo.h"
#include "base/edition.h"
#include "app/screen_registry.h"
#include "app/sport_widgets.h"
#include "app/updates.h"

#include "base/file.h"
#include "gt3r_version.h"
#include "platform/recent_discs.h"

#include <algorithm>
#include <cmath>

namespace gt3r {

namespace {

// iOS apps do not quit themselves (Apple's guidelines; the app switcher closes them): no Quit
// item there, and Triangle on these top screens stays where it is.
#if defined(SDL_PLATFORM_IOS)
constexpr bool kCanQuit = false;
#else
constexpr bool kCanQuit = true;
#endif

bool disc_available(const std::string& path) {
    return path.find("://") != std::string::npos || host_path_exists(path); // URIs can't be checked cheaply
}

constexpr const char* kVersion = "v" GT3R_VERSION;

// Top bar shared by both screens; returns its bottom edge. When a newer release exists (or this
// version is too old for online play), a small badge beside the version opens the update dialog
// (app/updates.h): `badge` gets its rect (empty: none) for taps; `badge_focused` highlights it.
float title_bar(Ui& ui, std::string_view subtitle, UiRect* badge = nullptr, bool badge_focused = false,
                bool badge_pressed = false) {
    const UiRect& S = ui.safe();
    const float h = ui.touch() ? 30.0f : 22.0f;
    ui.fill(0, 0, ui.width(), S.y + h, colors::kPanel);
    ui.fill(0, S.y + h, ui.width(), 1, colors::kOutline);
    const float ty = std::floor(S.y + (h - Ui::kChar) / 2);
    ui.text(S.x + 12, ty, edition::kTitleBar, colors::kAccent);
    if (!subtitle.empty()) ui.text(S.x + 12 + Ui::text_width(edition::kTitleBar) + 12, ty, subtitle, colors::kDim);
    ui.text_right(S.right() - 12, ty, kVersion, colors::kDim);
    if (badge) *badge = {};
    if (std::string b = updates().badge_text(); !b.empty() && badge) {
        const bool req = updates().required();
        const float bw = Ui::text_width(b) + 16, bh = h - (ui.touch() ? 6 : 6);
        const UiRect r{std::floor(S.right() - 12 - Ui::text_width(kVersion) - 10 - bw), std::floor(S.y + (h - bh) / 2), bw, bh};
        *badge = r;
        const Color c = req ? colors::kBad : colors::kAccent;
        ui.fill_round(r.x, r.y, r.w, r.h, r.h / 2, badge_pressed ? Color{62, 70, 100} : badge_focused ? colors::kHighlight
                                                                                      : Color{c.r, c.g, c.b, 40});
        ui.frame_round(r.x, r.y, r.w, r.h, r.h / 2, 1, badge_focused ? colors::kText : c);
        ui.text_center_in(r.x, r.w, ty, b, c);
    }
    return S.y + h + 1;
}

// The Welcome page, in the home menu's look (mockup approved 2026-12-28): the logo on a dark backdrop with a red glow
// (ours: without a disc there is none of the game's own to show), and a panel to choose the disc image, with the disc
// that did not open and the library's others when there are any.
class SetupScreen : public Screen {
public:
    bool clickable(float x, float y) const override { return item_at(x, y) >= 0; }

    void on_event(App& app, const SDL_Event& e) override {
        if (e.type == SDL_EVENT_DID_ENTER_FOREGROUND) library_.clear(); // the images looked for again
        if (float x, y; xr_hover(e, x, y)) // the VR pointer focuses what it is over (ui.h)
            if (int i = item_at(x, y); i >= 0) sel_ = i;
        switch (gesture_.feed(e)) {
        case Gesture::Result::Down: pressed_ = item_at(gesture_.x(), gesture_.y()); break;
        case Gesture::Result::Tap: {
            int i = pressed_;
            pressed_ = -1;
            if (i >= 0 && i == item_at(gesture_.x(), gesture_.y())) {
                sel_ = i;
                activate(app);
            }
            break;
        }
        case Gesture::Result::DragStart:
        case Gesture::Result::Up: pressed_ = -1; break;
        default: break;
        }
    }

    void update(App& app, double) override {
        rebuild(app);
        const MenuInput& m = app.menu();
        const int n = int(items_.size()), browse = recent_count_, settings = browse + 1;
        sel_ = std::clamp(sel_, 0, n - 1);
        if (int v = m.vertical()) { // the discs, the main button, then Settings and Quit side by side
            if (v > 0) sel_ = sel_ >= settings ? 0 : sel_ + 1;
            else sel_ = sel_ > settings ? browse : sel_ == 0 ? settings : sel_ - 1;
        }
        if (int h = m.horizontal(); h && sel_ >= settings) sel_ = std::clamp(sel_ + h, settings, n - 1);
        if (m.pressed(PadButton::Cross) || m.pressed(PadButton::Start)) activate(app);
        if (m.pressed(PadButton::Triangle) && kCanQuit) app.quit();
    }

    void render(App& app, Ui& ui) override {
        using namespace sport;
        rebuild(app);
        SDL_Renderer* r = ui.renderer();
        g_pixel = 1.0f / ui_font::pixels_per_unit(r);
        float ex = 0, ey = 0;
        const View v = fit_view(ui, &ex, &ey);
        rects_.assign(items_.size(), UiRect{});

        ui.fill(0, 0, ui.width(), ui.height(), Color{13, 11, 12});
        glow(r, v.x(470 + ex / 4), v.y(432 + ey / 2), v.s(806), v.s(454));
        if (!logo_.ok) race_logo::make(logo_);
        if (logo_.ok) {
            const float k = 1.18f;
            const SDL_FRect dst{v.x(180 + ex / 4), v.y(250 + ey / 2), v.s(logo_.whole.w * k), v.s(logo_.whole.h * k)};
            if (SDL_Texture* t = logo_.whole.tex.at(r, dst.w / g_pixel, dst.h / g_pixel)) SDL_RenderTexture(r, t, nullptr, &dst);
        }

        // The panel: its parts from the top down, then centred.
        const bool discs = recent_count_ > 0, failed = !app.failed_disc_path().empty() || !app.last_error().empty();
        const float W = 820, in = W - 88, X = 1010 + ex * 0.75f, L = X + 44;
        const std::vector<std::string> intro = discs ? std::vector<std::string>{}
            : wrap(v, FontFace::Body, 27, "The cars, tracks and music come from your own copy of Gran Turismo 3 A-Spec. Choose its disc image to start.", in - 120);
        std::vector<std::string> why;
        if (failed) why = wrap(v, FontFace::Body, 21, reason(app), in - 56);
        if (why.size() > 3) why.resize(3), why[2] += "...";
        const float fail_h = failed ? 68 + (app.failed_disc_path().empty() ? 0 : 30) + 30 * float(why.size()) : 0;
        const float main_h = discs ? 80 : 92;
        const float H = 128 + 38 * float(intro.size()) + (failed ? fail_h + 26 : 0) + (discs ? 94 * float(recent_count_) + 46 : failed ? 26 : 38) + main_h +
                        70 + 28 + 62 + 44;
        const float Y = std::floor((1000 + ey - H) / 2) + 14;
        ui.fill(v.x(X), v.y(Y), v.s(W), v.s(H), Color{18, 15, 16, 240});
        ui.fill(v.x(X), v.y(Y), v.s(W), v.s(5), kRed);
        body(ui, v, FontFace::Wide, 14, L, Y + 52, discs ? "YOUR DISCS" : "WELCOME", kRedHi);
        title(ui, v, 64, L, Y + 116, discs ? "CHOOSE A DISC" : "ADD YOUR GT3 DISC", kCream, in);
        float y = Y + 128;
        for (const std::string& l : intro) y += 38, body(ui, v, FontFace::Body, 27, L, y, l, Color{214, 210, 206});
        if (failed) {
            y += 26;
            ui.fill(v.x(L), v.y(y), v.s(in), v.s(fail_h), Color{58, 21, 12});
            ui.fill(v.x(L), v.y(y), v.s(6), v.s(fail_h), kRedHi);
            title(ui, v, 28, L + 28, y + 40, "THAT DISC DIDN'T OPEN", kCream);
            float ly = y + 42;
            if (!app.failed_disc_path().empty())
                ly += 30, body(ui, v, FontFace::Body, 21, L + 28, ly, cut(v, FontFace::Body, 21, platform::disc_file_name(app.failed_disc_path()), in - 56), kCream);
            for (const std::string& l : why) ly += 30, body(ui, v, FontFace::Body, 21, L + 28, ly, l, Color{201, 185, 178});
            y += fail_h;
        }
        y += discs || failed ? 26 : 38;
        for (int i = 0; i < recent_count_; ++i, y += 94) row(app, ui, v, size_t(i), {L, y, in, 86});
        if (discs) y += 20;
        const size_t browse = size_t(recent_count_);
        place(ui, v, browse, {L, y, in, main_h}, discs ? "CHOOSE ANOTHER DISC IMAGE" : "CHOOSE DISC IMAGE", !discs);
        y += main_h;
#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
        if (!ui.touch()) {
            const std::string drop = discs ? "or drop the file onto this window" : "or drop the file onto this window. It can be an .iso or a .chd.";
            body(ui, v, FontFace::Body, 22, L + (in - ui_font::width(FontFace::Body, v.s(22), drop) / v.k) / 2, y + 36, drop, Color{155, 149, 145});
        }
#endif
        y += 70;
        ui.fill(v.x(L), v.y(y), v.s(in), std::max(g_pixel, v.s(1)), Color{58, 51, 52});
        y += 28;
        place(ui, v, browse + 1, {L, y, 210, 62}, "SETTINGS", false);
        if (kCanQuit) place(ui, v, browse + 2, {L + 226, y, 160, 62}, "QUIT", false);
        if (!discs) {
            body(ui, v, FontFace::Body, 20, L + 420, y + 24, "Got Gran Turismo 4 too?", Color{155, 149, 145});
            body(ui, v, FontFace::Body, 20, L + 420, y + 52, "You can add it next.", Color{155, 149, 145});
        }

        if (!ui.touch()) prompts(ui, v, ey, kCanQuit ? "{Cross} Select    {Up/Down} Choose    {Triangle} Quit" : "{Cross} Select    {Up/Down} Choose");
        const float right = 1876 + ex;
        text_right(ui, v, FontFace::Wide, 12, right, 1030 + ey, "A fan project. Not affiliated with Sony or Polyphony Digital.", Color{143, 138, 134});
        text_right(ui, v, FontFace::Wide, 12, right, 1054 + ey, kVersion, Color{143, 138, 134});
    }

    TouchLayout touch_layout() const override { return TouchLayout::None; } // buttons are tapped directly
    bool adaptive_ui() const override { return true; }
    bool update_prompts() const override { return true; }

private:
    struct Item {
        enum Kind { Recent, Browse, Settings, Quit } kind;
        std::string path;
    };

    int item_at(float x, float y) const {
        for (size_t i = 0; i < rects_.size() && i < items_.size(); ++i)
            if (rects_[i].w > 0 && rects_[i].contains(x, y)) return int(i);
        return -1;
    }

    // A soft red ellipse, clear at its edge.
    static void glow(SDL_Renderer* r, float cx, float cy, float rx, float ry) {
        constexpr int kN = 96;
        std::vector<SDL_Vertex> p;
        std::vector<int> idx;
        const Color c = sport::kRed;
        p.push_back({{cx, cy}, sport::fcol(Color{c.r, c.g, c.b, 87}), {0, 0}});
        for (int i = 0; i < kN; ++i) {
            const float a = float(i) * 6.2831853f / kN;
            p.push_back({{cx + std::cos(a) * rx, cy + std::sin(a) * ry}, sport::fcol(Color{c.r, c.g, c.b, 0}), {0, 0}});
            idx.insert(idx.end(), {0, 1 + i, 1 + (i + 1) % kN});
        }
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_RenderGeometry(r, nullptr, p.data(), int(p.size()), idx.data(), int(idx.size()));
    }

    // Why the disc did not open, in plain words where the reason is a common one.
    static std::string reason(const App& app) {
        std::string err = app.last_error();
        if (err.rfind("File not found", 0) == 0) return "The file isn't there any more. Is its drive connected?";
        if (err.rfind("This does not look like", 0) == 0) return "It isn't a Gran Turismo 3 disc image. The game needs that one first.";
        if (const std::string& fp = app.failed_disc_path(); !fp.empty()) // (disc errors often repeat the path)
            if (size_t at = err.find(fp); at != std::string::npos) err = err.substr(0, at) + "the file" + err.substr(at + fp.size());
        return err;
    }

    // `s` cut to `w` design units, whole UTF-8 characters.
    static std::string cut(const sport::View& v, FontFace face, float em, std::string s, float w) {
        if (ui_font::width(face, v.s(em), s) <= v.s(w)) return s;
        while (!s.empty() && ui_font::width(face, v.s(em), s + "...") > v.s(w)) {
            while (s.size() > 1 && (u8(s.back()) & 0xC0) == 0x80) s.pop_back();
            s.pop_back();
        }
        return s + "...";
    }

    void place(Ui& ui, const sport::View& v, size_t i, const UiRect& d, std::string_view s, bool big) {
        const bool lit = int(i) == sel_ || (int(i) == pressed_ && gesture_.active());
        const SDL_FPoint p[4] = {{v.x(d.x + 18), v.y(d.y + 4)}, {v.x(d.x + d.w), v.y(d.y)}, {v.x(d.x + d.w - 18), v.y(d.y + d.h)}, {v.x(d.x), v.y(d.y + d.h)}};
        const Color c = lit ? sport::kRed : Color{42, 37, 38}, cs[4] = {c, c, c, c};
        sport::fan(ui.renderer(), p, 4, cs);
        const float em = big ? 42 : d.h > 70 ? 34 : 27, w = sport::title_w(v, em, s);
        sport::title(ui, v, em, d.x + (d.w - w) / 2, d.y + d.h / 2 + em * 0.35f, s, lit ? Color{255, 255, 255} : sport::kCream);
        rects_[i] = sport::window_rect(v, d);
    }

    // A disc of the library: its file's name, the folder, and what it is (platform::DiscRecord).
    void row(App& app, Ui& ui, const sport::View& v, size_t i, const UiRect& d) {
        using namespace sport;
        const bool lit = int(i) == sel_ || (int(i) == pressed_ && gesture_.active());
        if (lit)
            poly(ui.renderer(), {{v.x(d.x - 14), v.y(d.y + 8)}, {v.x(d.x + d.w + 10), v.y(d.y)}, {v.x(d.x + d.w - 10), v.y(d.y + d.h)}, {v.x(d.x - 2), v.y(d.y + d.h - 2)}}, kRed);
        else ui.fill(v.x(d.x), v.y(d.y + d.h), v.s(d.w), std::max(g_pixel, v.s(1)), Color{58, 51, 52});
        const std::string& path = items_[i].path;
        const std::string name = platform::disc_file_name(path);
        std::string dir = path.size() >= name.size() ? path.substr(0, path.size() - name.size()) : "";
        while (dir.size() > 1 && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
        if (const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME)) { // the player's own folder, short
            std::string h = home;
            while (h.size() > 1 && (h.back() == '/' || h.back() == '\\')) h.pop_back();
            if (h.size() > 1 && dir.rfind(h, 0) == 0 && (dir.size() == h.size() || dir[h.size()] == '/' || dir[h.size()] == '\\')) dir = "~" + dir.substr(h.size());
        }
        const std::optional<platform::DiscRecord> rec = app.disc_record(path);
        std::string what = rec ? platform::disc_record_label(*rec) : std::string();
        if (rec && rec->known && !rec->modified) // GT3's own releases in plain words (their keys: docs/COMPATIBILITY.md)
            what = rec->key == "us" ? "GT3, US" : rec->key == "eu" ? "GT3, Europe" : rec->key == "jp" ? "GT3, Japan" : what;
        const float ww = what.empty() ? 0 : ui_font::width(FontFace::Body, v.s(21), what) / v.k + 30;
        title(ui, v, 29, d.x + 24, d.y + 39, cut(v, FontFace::Heavy, 29, name, d.w - 56 - ww), kCream);
        body(ui, v, FontFace::Body, 19, d.x + 24, d.y + 68, cut(v, FontFace::Body, 19, dir.empty() ? "(picked file)" : dir, d.w - 56),
             lit ? Color{255, 225, 210} : Color{143, 138, 134});
        if (!what.empty()) text_right(ui, v, FontFace::Body, 21, d.x + d.w - 28, d.y + 36, what, lit ? Color{255, 255, 255} : Color{201, 196, 191});
        rects_[i] = window_rect(v, d);
    }

    void rebuild(App& app) {
        items_.clear();
        // Library images that are there (the failed one is shown above). Looked for once, not on
        // every frame: a drive that is not connected can take seconds to answer.
        if (std::vector<std::string> library = app.recent_discs(); library != library_) {
            library_ = std::move(library);
            there_.clear();
            for (const std::string& p : library_) {
                if (std::count(there_.begin(), there_.end(), 1) > 4) break; // four, besides a failed one
                there_.push_back(disc_available(p));
            }
        }
        const int most = app.failed_disc_path().empty() ? 4 : 3; // (what the page has room for)
        for (size_t i = 0; i < there_.size(); ++i)
            if (int(items_.size()) < most && there_[i] && !platform::same_disc_path(library_[i], app.failed_disc_path()))
                items_.push_back({Item::Recent, library_[i]});
        recent_count_ = int(items_.size());
        items_.push_back({Item::Browse, ""});
        items_.push_back({Item::Settings, ""});
        if (kCanQuit) items_.push_back({Item::Quit, ""});
    }

    void activate(App& app) {
        if (sel_ < 0 || sel_ >= int(items_.size())) return;
        const Item& it = items_[size_t(sel_)];
        switch (it.kind) {
        case Item::Recent: app.request_disc(it.path); break;
        case Item::Browse: app.show_open_dialog(); break;
        case Item::Settings: app.push(make_settings_screen()); break;
        case Item::Quit: app.quit(); break;
        }
    }

    race_logo::Logo logo_;
    std::vector<Item> items_;
    std::vector<UiRect> rects_; // last frame's, for taps
    std::vector<std::string> library_; // App::recent_discs() as of the last look
    std::vector<char> there_;          // per image of library_ (as far as looked): found
    int recent_count_ = 0;
    int sel_ = 0;
    int pressed_ = -1;
    Gesture gesture_;
};

// Home (developer_ false): the player screens, change disc, Developer
// options and Quit; the title bar's update badge (Up from the top row, or a
// tap) opens the update dialog. Developer options: the tools, and Back.
class HubScreen : public Screen {
public:
    explicit HubScreen(bool developer) : developer_(developer) {
        std::vector<const ScreenEntry*> entries;
        for (const ScreenEntry& e : screen_registry())
            if (e.player != developer && (developer || !edition::hidden_screen(e.id))) entries.push_back(&e);
        std::stable_sort(entries.begin(), entries.end(), [](auto* a, auto* b) { return a->order < b->order; });
        for (const ScreenEntry* e : entries) items_.push_back({e->title, e->help, Item::Screen, e});
        if (developer) {
            items_.push_back({"Back", "Return to the main menu.", Item::Back});
        } else {
            items_.push_back({"Discs...", "Your disc library: switch to another disc, or add one.", Item::Disc});
            items_.push_back({"Developer options", "Viewers, test screens and other tools for working on the game.",
                              Item::Developer});
            if (kCanQuit) items_.push_back({"Quit", "Leave the game.", Item::Quit});
        }
    }

    bool clickable(float x, float y) const override {
        return item_at(x, y) >= 0 || (badge_.w > 0 && badge_.contains(x, y));
    }

    void on_event(App&, const SDL_Event& e) override {
        if (e.type == SDL_EVENT_MOUSE_WHEEL) {
            scroll_ -= e.wheel.y * (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f) * cell_h_;
            follow_sel_ = false;
            return;
        }
        if (float x, y; xr_hover(e, x, y)) { // the VR pointer focuses what it is over (ui.h)
            if (int i = item_at(x, y); i >= 0) sel_ = i, badge_focus_ = false;
            else if (badge_.w > 0 && badge_.contains(x, y)) badge_focus_ = true;
        }
        switch (gesture_.feed(e)) {
        case Gesture::Result::Down:
            pressed_ = item_at(gesture_.x(), gesture_.y());
            badge_pressed_ = badge_.w > 0 && badge_.contains(gesture_.x(), gesture_.y());
            press_scroll_ = scroll_;
            break;
        case Gesture::Result::DragStart:
        case Gesture::Result::Drag:
            if (list_.contains(gesture_.start_x(), gesture_.start_y())) {
                scroll_ = press_scroll_ - (gesture_.y() - gesture_.start_y());
                follow_sel_ = false;
            }
            pressed_ = -1;
            badge_pressed_ = false;
            break;
        case Gesture::Result::Tap:
            if (pressed_ >= 0 && pressed_ == item_at(gesture_.x(), gesture_.y())) {
                sel_ = pressed_;
                badge_focus_ = false;
                tapped_ = true;
            }
            if (badge_pressed_ && badge_.contains(gesture_.x(), gesture_.y())) updates().open_dialog();
            pressed_ = -1;
            badge_pressed_ = false;
            break;
        case Gesture::Result::Up:
            pressed_ = -1;
            badge_pressed_ = false;
            break;
        default: break;
        }
    }

    void update(App& app, double) override {
        const MenuInput& m = app.menu();
        const int n = count();
        const bool badge = !developer_ && !updates().badge_text().empty();
        if (!badge) badge_focus_ = false;
        if (badge_focus_) { // the title bar's update badge
            if (m.vertical() > 0) badge_focus_ = false;
            else if (m.pressed(PadButton::Cross)) updates().open_dialog();
            if (m.pressed(PadButton::Triangle) && kCanQuit) app.quit();
            return;
        }
        if (int v = m.vertical(); v < 0 && badge && sel_ < cols_) { // up from the top row
            badge_focus_ = true;
            return;
        }
        if (int v = m.vertical()) {
            int to = sel_ + v * cols_;
            sel_ = to < 0 ? (sel_ % cols_ + ((n - 1 - sel_ % cols_) / cols_) * cols_) : to >= n ? sel_ % cols_ : to;
            follow_sel_ = true;
        }
        if (int h = m.horizontal()) {
            sel_ = (sel_ + h + n) % n;
            follow_sel_ = true;
        }
        if (m.pressed(PadButton::Triangle)) {
            if (developer_) app.pop();
            else if (kCanQuit) app.quit();
            return;
        }
        if (!m.pressed(PadButton::Cross) && !tapped_) return;
        tapped_ = false;
        const Item& it = items_[size_t(sel_)];
        switch (it.kind) {
        case Item::Screen: app.push(it.entry->factory()); break;
        case Item::Disc: app.push(make_settings_screen(kSettingsTabDisc)); break;
        case Item::Developer: app.push(make_developer_screen()); break;
        case Item::Back: app.pop(); break;
        case Item::Quit: app.quit(); break;
        }
    }

    void render(App& app, Ui& ui) override {
        const UiRect& S = ui.safe();
        const bool touch = ui.touch();
        float y = title_bar(ui, developer_ ? "Developer options" : "", developer_ ? nullptr : &badge_, badge_focus_,
                            badge_pressed_ && gesture_.active());

        // Disc line.
        const DiscInfo& d = app.disc()->info();
        const float line_h = touch ? 22.0f : 18.0f;
        ui.fill(0, y, ui.width(), line_h, Color{20, 22, 29});
        const float ty = std::floor(y + (line_h - Ui::kChar) / 2);
        ui.text(S.x + 12, ty, "Disc", colors::kDim);
        std::string extra = d.serial + "  v" + d.version + "  " + d.video;
        const float ex = S.right() - 12 - Ui::text_width(extra);
        ui.text(S.x + 12 + 48, ty, Ui::elide(d.problem.empty() ? d.description : d.problem, ex - S.x - 72),
                !d.problem.empty() ? colors::kBad : d.verified || d.reported ? colors::kGood : colors::kAccent);
        ui.text(ex, ty, extra, colors::kDim);
        y += line_h + 6;

        // Grid of tools.
        const float bottom_h = (touch ? 30.0f : 26.0f) + (touch ? 0.0f : 16.0f);
        list_ = {S.x + 8, y, S.w - 16, S.bottom() - bottom_h - y - 4};
        cols_ = std::max(1, int(list_.w / 196));
        cell_h_ = touch ? 34.0f : 20.0f;
        const float cw = std::floor((list_.w - 6) / float(cols_));
        const int n = count(), rows = (n + cols_ - 1) / cols_;
        const float content = float(rows) * cell_h_;
        if (follow_sel_) {
            float top = float(sel_ / cols_) * cell_h_;
            if (top < scroll_) scroll_ = top;
            if (top + cell_h_ > scroll_ + list_.h) scroll_ = top + cell_h_ - list_.h;
        }
        scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, content - list_.h));
        cells_.assign(size_t(n), UiRect{});
        SDL_Rect clip{int(list_.x), int(list_.y), int(std::ceil(list_.w)), int(list_.h)};
        SDL_SetRenderClipRect(ui.renderer(), &clip);
        for (int i = 0; i < n; ++i) {
            UiRect r{list_.x + float(i % cols_) * cw, list_.y + float(i / cols_) * cell_h_ - scroll_, cw - 6, cell_h_ - 4};
            cells_[size_t(i)] = r;
            if (r.bottom() < list_.y || r.y > list_.bottom()) continue;
            const bool s = i == sel_ && !badge_focus_, pressed = i == pressed_ && gesture_.active();
            const Item& it = items_[size_t(i)];
            const bool primary = it.entry && std::string_view(it.entry->id) == "boot";
            const char* title = it.title;
            ui.fill_round(r.x, r.y, r.w, r.h, touch ? 5.0f : 3.0f,
                          pressed ? Color{62, 70, 100} : s ? colors::kHighlight : Color{24, 26, 34});
            if (s) ui.fill_round(r.x, r.y + 3, 3, r.h - 6, 1.5f, colors::kAccent);
            Color c = s ? colors::kAccent : primary ? colors::kGood : it.kind != Item::Screen ? colors::kDim : colors::kText;
            ui.text(r.x + 12, std::floor(r.y + (r.h - Ui::kChar) / 2), Ui::clip(title, r.w - 18), c); // keep the start
        }
        SDL_SetRenderClipRect(ui.renderer(), nullptr);
        ui.scrollbar({list_.x, list_.y, list_.w + 6, list_.h}, content, scroll_);

        // Help for the highlighted entry, and engine status.
        const float by = list_.bottom() + 4;
        ui.fill(0, by, ui.width(), ui.height() - by, Color{22, 24, 31});
        ui.fill(0, by, ui.width(), 1, colors::kOutline);
        const float tw = S.w - 24;
        ui.text(S.x + 12, by + 5,
                Ui::clip(badge_focus_ ? std::string("Opens the update dialog: download the new version, or later.")
                                      : std::string(items_[size_t(sel_)].help),
                         tw),
                colors::kText);
        const auto& mods = app.vfs()->mods();
        std::string status = "Mods loaded: " + std::to_string(std::count_if(mods.begin(), mods.end(), [](const ModInfo& m) {
                                 return m.active();
                             }));
        if (developer_)
            if (std::string more = status + "    Tools for developers; not part of the game"; Ui::text_width(more) <= tw)
                status = more;
        ui.text(S.x + 12, by + 16, status, colors::kDim);
        if (!touch)
            ui.footer(developer_ ? "{Arrows}: select    {Cross}: open    {Triangle}: back"
                                 : "{Arrows}: select    {Cross}: open    {Triangle}: quit");
    }

    TouchLayout touch_layout() const override { return TouchLayout::None; }
    bool adaptive_ui() const override { return true; }
    bool update_prompts() const override { return !developer_; }

private:
    UiRect badge_; // the update badge (last frame's)
    bool badge_pressed_ = false, badge_focus_ = false;
    struct Item {
        const char* title;
        const char* help;
        enum Kind { Screen, Disc, Developer, Back, Quit } kind;
        const ScreenEntry* entry = nullptr;
    };

    int count() const { return int(items_.size()); }
    int item_at(float x, float y) const {
        if (!list_.contains(x, y)) return -1;
        for (size_t i = 0; i < cells_.size(); ++i)
            if (cells_[i].contains(x, y)) return int(i);
        return -1;
    }

    bool developer_;
    std::vector<Item> items_;
    std::vector<UiRect> cells_; // last frame's, for taps
    UiRect list_;
    int cols_ = 2;
    float cell_h_ = 20, scroll_ = 0, press_scroll_ = 0;
    bool follow_sel_ = true;
    int sel_ = 0;
    int pressed_ = -1;
    bool tapped_ = false;
    Gesture gesture_;
};

} // namespace

std::unique_ptr<Screen> make_setup_screen() { return std::make_unique<SetupScreen>(); }
std::unique_ptr<Screen> make_hub_screen() {
    if (edition::kSportHome) return make_sport_home_screen();
    return std::make_unique<HubScreen>(false);
}
std::unique_ptr<Screen> make_developer_screen() { return std::make_unique<HubScreen>(true); }

std::vector<ScreenEntry>& screen_registry() {
    static std::vector<ScreenEntry> r;
    return r;
}

} // namespace gt3r
