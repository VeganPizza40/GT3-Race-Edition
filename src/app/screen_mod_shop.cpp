// The Mod Shop (its mockup approved 2026-12-29): the cars and tracks on gtmods.site, read live, with their pictures, to
// search, sort, install, update and remove (app/mod_shop.h). Its third tab, Installed, is the Mods page (screen_mods.cpp).

#include "app/app.h"
#include "app/mod_shop.h"
#include "app/online_pickers.h"
#include "app/screen_registry.h"
#include "app/sport_widgets.h"
#include "app/supported_by.h"
#include "app/text_keyboard.h"
#include "base/log.h"
#include "platform/windowless.h"

#include <SDL3/SDL_misc.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>

namespace gt3r {

namespace {

using namespace sport;
using net::ModSite;
using net::SiteMod;

std::string megabytes(u64 bytes) {
    char b[32];
    const double mb = double(bytes) / 1e6;
    std::snprintf(b, sizeof b, mb < 100 ? "%.1f MB" : "%.0f MB", mb);
    return b;
}

class ModShopPage : public Screen {
public:
    explicit ModShopPage(int tab) { s_tab = std::clamp(tab, 0, 1); }

    bool adaptive_ui() const override { return !keyboard_.is_open(); } // (the game's keyboard is laid out in the 640 x 360 space)
    TouchLayout touch_layout() const override { return TouchLayout::None; }
    bool clickable(float x, float y) const override {
        return keyboard_.is_open() ? keyboard_.clickable(x, y) : hits_.at(x, y) != nullptr;
    }
    void on_event(App& app, const SDL_Event& e) override {
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) via_pad_ = true;
        else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) via_pad_ = false;
        if (keyboard_.is_open()) {
            key_pointer_.event(e);
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key != SDLK_UP && e.key.key != SDLK_DOWN && e.key.key != SDLK_LEFT && e.key.key != SDLK_RIGHT)
                app.menu().suppress();
        } else {
            pointer_.event(e);
        }
        if (!typing_) return;
        if (e.type == SDL_EVENT_KEY_DOWN && !keyboard_.is_open()) app.menu().suppress(); // the keys typed are no menu input
        if (const TextKeyboard::Result r = text_field_event(e, s_search, false); r != TextKeyboard::Result::None) end_search(app, r == TextKeyboard::Result::Done);
        else filter(true);
    }

    void update(App& app, double dt) override {
        dt_ = float(dt);
        menu_music(app, dt);
        ModShop& shop = mod_shop();
        if (!asked_) asked_ = true, at_top_ = shop.site().state() != ModSite::State::Ready, shop.site().load(), shop.reread(), script_ = SDL_getenv("GT3R_MOD_SHOP") ? SDL_getenv("GT3R_MOD_SHOP") : "";
        shop.poll(app);
        if (seen_list_ != shop.site().revision() || seen_shop_ != shop.revision()) read(app);
        if (!script_.empty()) scripted(app);
        if (keyboard_.is_open()) {
            const TextKeyboard::Result r = keyboard_.update(app.menu(), key_pointer_.take(), s_search);
            if (r != TextKeyboard::Result::None) end_search(app, r == TextKeyboard::Result::Done);
            return;
        }
        if (pointer(app)) return;
        if (typing_) return;
        const MenuInput& m = app.menu();
        if (!shop.replaces().empty() || removing_) {
            if (m.horizontal()) yes_ = !yes_, picker_sound(app, "cursor");
            if (m.pressed(PadButton::Cross)) answer(app, yes_);
            else if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) answer(app, false);
            return;
        }
        if (m.pressed(PadButton::Triangle)) return leave(app);
        if (m.pressed(PadButton::L1)) return go_tab(app, (s_tab + 2) % 3);
        if (m.pressed(PadButton::R1)) return go_tab(app, s_tab + 1);
        if (m.pressed(PadButton::Square)) return begin_search(app);
        if (m.pressed(PadButton::Circle)) return next_sort(app);
        if (m.pressed(PadButton::Select)) return web_page(app);
        if (shown_.empty()) {
            if (m.pressed(PadButton::Cross) && shop.site().state() == ModSite::State::Failed) picker_sound(app, "ok"), shop.site().load(true);
            return;
        }
        if (const int d = m.horizontal() + m.vertical() * kCols) {
            const int n = int(shown_.size());
            int to = sel() + d;
            if (to >= n && d >= kCols && sel() / kCols < (n - 1) / kCols) to = n - 1; // (down into a shorter last row)
            if (to < 0 || to >= n) picker_sound(app, "disable");
            else picker_sound(app, "cursor"), at_top_ = false, sel() = to, follow();
        }
        if (m.pressed(PadButton::Cross)) act(app);
    }

    void render(App& app, Ui& ui) override {
        ui.clear();
        hits_.clear();
        g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
        v_ = fit_view(ui, &ex_, &ey_);
        const View& v = v_;
        page_back(app, ui, v, dt_, kModShopTab);
        ++frame_;
        ModShop& shop = mod_shop();
        const ModSite::State state = shop.site().state();
        heading(ui, v, "MOD SHOP", "Get cars and tracks made by players", 1);
        supported_.draw(ui, v, 1920 + ex_ - 44, 132, true);
        tabs(ui, v, 254, {"CARS", "TRACKS", "INSTALLED"}, s_tab, hits_, kTab);
        const char* what = s_tab ? "TRACK" : "CAR";
        std::string count = std::to_string(shown_.size()) + " " + what + (shown_.size() == 1 ? "" : "S");
        if (state == ModSite::State::Loading) count = shown_.empty() ? "GETTING THE LIST..." : count + " SO FAR...";
        body(ui, v, FontFace::Wide, 14, 434, 249, count, kDim);

        const float bottom = 1006 + ey_, dw = 614, dx = 1920 + ex_ - 44 - dw;
        grid_ = {44, 290, dx - 28 - 44, bottom - 290};
        const float gap = 16, cw = (grid_.w - gap * 2) / kCols, ch = 228;
        rows_ = std::max(1, int((grid_.h + gap + 1) / (ch + gap)));
        follow(false);

        // The order, and the search box.
        {
            const char* const names[] = {"Most downloaded", "Newest", "Name"};
            const float right = grid_.x + grid_.w, w = ui_font::width(FontFace::Title, v.s(20), names[s_sort]) / v.k;
            const UiRect r{right - 260, 222, 262, 44};
            body(ui, v, FontFace::Title, 20, right - w, 249, names[s_sort], hover(r) ? Color{255, 255, 255} : kInk);
            text_right(ui, v, FontFace::Wide, 13, right - w - 12, 248, "SORT", kRedHi);
            hits_.add(window_rect(v, r), kSort);
        }
        {
            const UiRect r{dx, 218, dw, 48};
            glass(ui, v, r);
            const Color line = typing_ ? kRedHi : hover(r) ? Color{255, 255, 255, 130} : Color{255, 255, 255, 70};
            const float t = typing_ ? 2 : 1;
            ui.fill(v.x(r.x), v.y(r.y), v.s(r.w), v.s(t), line), ui.fill(v.x(r.x), v.y(r.y + r.h - t), v.s(r.w), v.s(t), line);
            ui.fill(v.x(r.x), v.y(r.y), v.s(t), v.s(r.h), line), ui.fill(v.x(r.x + r.w - t), v.y(r.y), v.s(t), v.s(r.h), line);
            float w = 0;
            if (!s_search.empty()) w = body(ui, v, FontFace::Title, 21, r.x + 20, r.y + 32, s_search, kInk, r.w - 130);
            else if (!typing_) body(ui, v, FontFace::Title, 21, r.x + 20, r.y + 32, s_tab ? "Search tracks" : "Search cars", kFaint);
            if (typing_ && frame_ / 30 % 2 == 0) ui.fill(v.x(r.x + 21 + w), v.y(r.y + 12), v.s(2), v.s(24), kInk);
            if (!typing_) text_right(ui, v, FontFace::Wide, 13, r.x + r.w - 16, r.y + 30, Ui::expand_prompts("{Square}"), kDim);
            hits_.add(window_rect(v, r), kSearch);
        }

        if (shown_.empty()) {
            glass(ui, v, grid_);
            std::string head = "Nothing found", line = "No " + std::string(s_tab ? "track" : "car") + " on the site matches your search.";
            if (state == ModSite::State::Loading || state == ModSite::State::Idle) head = "Getting the list...", line = "Reading gtmods.site.";
            else if (state == ModSite::State::Failed) head = "The list could not be read", line = shop.site().error();
            title(ui, v, 38, grid_.x + 40, grid_.y + 90, head, kCream);
            const std::vector<std::string> all = wrap(v, FontFace::Body, 22, line, grid_.w - 80);
            for (size_t i = 0; i < all.size(); ++i) body(ui, v, FontFace::Body, 22, grid_.x + 40, grid_.y + 132 + float(i) * 30, all[i], kInk);
            if (state == ModSite::State::Failed) add_button(ui, {grid_.x + 38, grid_.y + 200, 300, 60}, "TRY AGAIN", true, kRetry);
        }
        for (int i = first() * kCols; i < std::min(int(shown_.size()), (first() + rows_) * kCols); ++i) {
            const int k = i - first() * kCols;
            render_card(ui, i, {grid_.x + float(k % kCols) * (cw + gap), grid_.y + float(k / kCols) * (ch + gap), cw, ch});
        }
        if (const int all = (int(shown_.size()) + kCols - 1) / kCols; all > rows_) {
            const float h = std::max(40.0f, grid_.h * float(rows_) / float(all)), y = grid_.y + (grid_.h - h) * float(first()) / float(all - rows_);
            ui.fill(v.x(grid_.x + grid_.w + 9), v.y(grid_.y), v.s(4), v.s(grid_.h), Color{255, 255, 255, 20});
            ui.fill(v.x(grid_.x + grid_.w + 9), v.y(y), v.s(4), v.s(h), Color{255, 255, 255, 110});
        }
        render_details(ui, {dx, 290, dw, bottom - 290});
        // (one line for what happened last, else the list's trouble)
        const bool list_bad = state == ModSite::State::Failed && !shown_.empty();
        if (!shop.message().empty() || list_bad)
            text_right(ui, v, FontFace::Body, 19, 1920 + ex_ - 44, 1053 + ey_, shop.message().empty() ? "Part of the list is missing. " + shop.site().error() : shop.message(),
                       shop.message().empty() || shop.message_bad() ? Color{255, 130, 110} : Color{120, 220, 120}, 860 + ex_);
        std::string act_name = "Install";
        if (const SiteMod* m = chosen()) {
            const auto& f = found_[size_t(shown_[size_t(sel())])];
            if (shop.busy() && shop.busy()->id == m->id) act_name = "Cancel";
            else if (f) act_name = f->update ? "Update" : "Remove";
        }
        prompts(ui, v, ey_, (shown_.empty() ? "" : "{Cross} " + act_name + "    ") + "{Square} Search    {Circle} Sort    {Select} Web page    {L1} {R1} Tab    {Triangle} Back");
        std::erase_if(art_, [&](const auto& a) { return frame_ - a.second.used > 240; });

        if (!shop.replaces().empty() || removing_) render_ask(ui);
        if (keyboard_.is_open()) keyboard_.draw_sport(ui, s_tab ? "SEARCH TRACKS" : "SEARCH CARS", "Part of the name, or what it is", s_search, "Done");
    }

private:
    static constexpr int kCols = 3;
    enum Hit { kTab = 1, kCard, kSort, kSearch, kAct, kWeb, kRetry, kYes, kNo };
    struct Art {
        SizedTexture tex;
        u64 used = 0;
    };

    int& sel() { return s_sel[s_tab]; }
    int& first() { return first_[s_tab]; }
    const SiteMod* chosen() { return shown_.empty() ? nullptr : &all_[size_t(shown_[size_t(sel())])]; }
    bool hover(const UiRect& d) const {
        float x, y;
        return pointer_.hover_pos(x, y) && window_rect(v_, d).contains(x, y);
    }
    void add_button(Ui& ui, const UiRect& d, std::string_view s, bool main, int id, bool lit = false) {
        button(ui, v_, d, s, main, lit || hover(d));
        hits_.add(window_rect(v_, d), id);
    }

    void read(App& app) { // the site's list, or what is installed, changed
        ModShop& shop = mod_shop();
        seen_list_ = shop.site().revision(), seen_shop_ = shop.revision();
        all_ = shop.site().mods();
        found_.clear(), keys_.clear();
        for (const SiteMod& m : all_) {
            found_.push_back(shop.find(app, m));
            keys_.push_back(" " + to_lower(m.name) + " " + to_lower(m.description) + " " + net::plain_name(m.name));
        }
        filter(false);
    }
    // The tab's mods that match the search, in order; the cursor stays on its mod unless `top`.
    void filter(bool top) {
        const std::string search = to_lower(s_search);
        if (top && search == filtered_) return;
        filtered_ = search;
        top = top || at_top_; // (the list still coming in, the cursor not moved yet)
        const s64 at = !top && chosen_ok() ? all_id_ : 0;
        std::vector<std::string> words;
        for (std::string_view w : split(search, ' '))
            if (!w.empty()) words.emplace_back(w);
        shown_.clear();
        for (size_t i = 0; i < all_.size(); ++i)
            if (all_[i].track == (s_tab == 1) &&
                std::all_of(words.begin(), words.end(), [&](const std::string& w) { return keys_[i].find(w) != std::string::npos; }))
                shown_.push_back(int(i));
        std::stable_sort(shown_.begin(), shown_.end(), [&](int a, int b) {
            const SiteMod &x = all_[size_t(a)], &y = all_[size_t(b)];
            if (!words.empty()) { // (a word in the name before one only in the description)
                auto in_name = [&](const SiteMod& m) {
                    const std::string n = to_lower(m.name) + " " + net::plain_name(m.name);
                    return std::all_of(words.begin(), words.end(), [&](const std::string& w) { return n.find(w) != std::string::npos; });
                };
                if (const bool p = in_name(x), q = in_name(y); p != q) return p;
            }
            if (s_sort == 0 && x.downloads != y.downloads) return x.downloads > y.downloads;
            if (s_sort == 1) return x.id > y.id;
            return to_lower(x.name) < to_lower(y.name);
        });
        int to = top ? 0 : sel();
        for (size_t i = 0; i < shown_.size() && at; ++i)
            if (all_[size_t(shown_[i])].id == at) to = int(i);
        sel() = std::clamp(to, 0, std::max(0, int(shown_.size()) - 1));
        if (top) first() = 0;
        follow();
    }
    bool chosen_ok() const { return all_id_ != 0; }
    void follow(bool to_cursor = true) {
        const int all = (int(shown_.size()) + kCols - 1) / kCols, row = sel() / kCols;
        if (to_cursor) first() = std::clamp(first(), row - rows_ + 1, row);
        first() = std::clamp(first(), 0, std::max(0, all - rows_));
        const SiteMod* m = chosen();
        all_id_ = m ? m->id : 0;
    }

    void go_tab(App& app, int t) {
        picker_sound(app, "cursor");
        if (t == 2) return app.pop(), app.push(make_mods_screen());
        if (t == s_tab) return;
        s_tab = t, all_id_ = 0;
        filter(false);
    }
    void next_sort(App& app) {
        picker_sound(app, "cursor");
        s_sort = (s_sort + 1) % 3;
        filtered_ = "\n", filter(true);
    }
    void leave(App& app) {
        picker_sound(app, "cancel");
        if (typing_) stop_text_input(app.window());
        app.pop();
    }
    void begin_search(App& app) {
        if (typing_) return;
        picker_sound(app, "ok");
        typing_ = true;
        const bool ours = use_game_keyboard(app, via_pad_);
        start_text_input(app.window(), ours);
        if (ours) keyboard_.open(s_tab ? "Search tracks" : "Search cars", "Done", false);
    }
    void end_search(App& app, bool keep) {
        if (!keep) s_search.clear();
        typing_ = false;
        keyboard_.close(), key_pointer_.clear();
        stop_text_input(app.window());
        app.menu().suppress();
        filter(true);
    }
    void web_page(App& app) {
        const SiteMod* m = chosen();
        if (!m) return picker_sound(app, "disable");
        picker_sound(app, "ok");
        const std::string url = ModSite::page(*m);
        LOG_INFO("Mod Shop: %s", url.c_str());
        if (!platform::windowless() && !SDL_OpenURL(url.c_str())) mod_shop().say("Your browser could not be opened.", true);
    }
    // The page's main button: install, update, cancel or remove.
    void act(App& app) {
        const SiteMod* m = chosen();
        if (!m) return;
        ModShop& shop = mod_shop();
        if (shop.busy()) {
            if (shop.busy()->id == m->id && shop.step() == ModShop::Step::Downloading) return picker_sound(app, "cancel"), shop.cancel();
            picker_sound(app, "disable");
            if (shop.busy()->id != m->id) shop.say("One download at a time: " + shop.busy()->name + " first.", true);
            return;
        }
        picker_sound(app, "ok");
        const auto& f = found_[size_t(shown_[size_t(sel())])];
        if (f && !f->update) removing_ = *m, yes_ = false;
        else shop.install(app, *m);
    }
    void answer(App& app, bool yes) {
        picker_sound(app, yes ? "ok" : "cancel");
        if (removing_) {
            const SiteMod m = *removing_;
            removing_.reset();
            if (yes) mod_shop().remove(app, m);
            return;
        }
        mod_shop().answer(app, yes);
    }

    bool pointer(App& app) { // true: the page was left
        using K = PointerInput::Action::Kind;
        for (const PointerInput::Action& a : pointer_.take()) {
            const HitArea* h = hits_.at(a.x, a.y);
            if (!mod_shop().replaces().empty() || removing_) {
                if (a.kind == K::Back) answer(app, false);
                else if (h && h->id == kYes && a.kind == K::Hover) yes_ = true;
                else if (h && h->id == kNo && a.kind == K::Hover) yes_ = false;
                else if (h && a.kind == K::Click && (h->id == kYes || h->id == kNo)) answer(app, h->id == kYes);
                continue;
            }
            if (a.kind == K::Back) return leave(app), true;
            if (a.kind == K::Wheel) {
                wheel_ -= a.wheel;
                const int k = int(wheel_);
                wheel_ -= float(k), first() += k, follow(false);
            }
            if (a.kind == K::Drag && a.finger) {
                if (drag_ < 0) drag_ = first();
                first() = drag_ + int((a.sy - a.y) / v_.s(244)), follow(false);
            }
            if (a.kind == K::DragEnd) drag_ = -1;
            if (a.kind != K::Click) continue;
            if (typing_ && (!h || h->id != kSearch)) { // (a click elsewhere: the search stays as typed)
                end_search(app, true);
                if (!h || h->id == kCard) continue;
            }
            if (!h) continue;
            switch (h->id) {
            case kTab: go_tab(app, h->arg); if (h->arg == 2) return true; break;
            case kCard:
                if (h->arg < int(shown_.size())) {
                    if (h->arg != sel()) picker_sound(app, "cursor");
                    at_top_ = false, sel() = h->arg, follow(false);
                }
                break;
            case kSort: next_sort(app); break;
            case kSearch: begin_search(app); break;
            case kAct: act(app); break;
            case kWeb: web_page(app); break;
            case kRetry: picker_sound(app, "ok"), mod_shop().site().load(true); break;
            default: break;
            }
            break; // (what was under the pointer may have changed)
        }
        return false;
    }

    // The mod's picture filling `d`, cropped.
    void picture(Ui& ui, const SiteMod& m, bool full, const UiRect& d) {
        glass(ui, v_, d, Color{40, 35, 36});
        const std::string key = (full ? "f" : "t") + std::to_string(m.id);
        auto it = art_.find(key);
        if (it == art_.end()) {
            std::shared_ptr<const WebPicture> p;
            const ModSite::Picture got = mod_shop().site().picture(m, full, p);
            if (got != ModSite::Picture::Here) {
                const std::string_view s = got == ModSite::Picture::None ? "NO PICTURE" : "...";
                const float em = full ? 16 : 13, w = ui_font::width(FontFace::Wide, v_.s(em), s) / v_.k;
                body(ui, v_, FontFace::Wide, em, d.x + (d.w - w) / 2, d.y + d.h / 2 + 5, s, kFaint);
                return;
            }
            // Cropped to the box: from the middle, a tall picture a little above it.
            const float want = d.w / d.h;
            int w = p->width, h = p->height;
            if (float(w) > float(h) * want) w = std::max(1, int(float(h) * want));
            else h = std::max(1, int(float(w) / want));
            const int x0 = (p->width - w) / 2, y0 = (p->height - h) / 2;
            Art& a = art_[key];
            a.tex.w = w, a.tex.h = h;
            a.tex.rgba.resize(size_t(w) * size_t(h) * 4);
            for (int y = 0; y < h; ++y)
                std::copy_n(&p->rgba[(size_t(y0 + y) * size_t(p->width) + size_t(x0)) * 4], size_t(w) * 4, &a.tex.rgba[size_t(y) * size_t(w) * 4]);
            it = art_.find(key);
        }
        it->second.used = frame_;
        const SDL_FRect dst{v_.x(d.x), v_.y(d.y), v_.s(d.w), v_.s(d.h)};
        if (SDL_Texture* t = it->second.tex.at(ui.renderer(), dst.w / g_pixel, dst.h / g_pixel)) SDL_RenderTexture(ui.renderer(), t, nullptr, &dst);
    }

    void render_card(Ui& ui, int i, const UiRect& d) {
        const View& v = v_;
        const SiteMod& m = all_[size_t(shown_[size_t(i)])];
        const auto& f = found_[size_t(shown_[size_t(i)])];
        const bool on = i == sel();
        const float ph = 148;
        if (on) ui.fill(v.x(d.x - 4), v.y(d.y - 4), v.s(d.w + 8), v.s(d.h + 8), kRedHi);
        picture(ui, m, false, {d.x, d.y, d.w, ph});
        const UiRect low{d.x, d.y + ph, d.w, d.h - ph};
        if (on) quad(ui.renderer(), v.x(low.x), v.y(low.y), v.s(low.w), v.s(low.h), kRedHi, kRedHi, kRed, kRed);
        else glass(ui, v, low, hover(d) ? Color{44, 37, 38, 235} : Color{18, 14, 15, 225});
        title(ui, v, 25, d.x + 16, d.y + ph + 33, m.name, Color{255, 255, 255}, d.w - 32);
        const std::string size = megabytes(m.size);
        const float sw = ui_font::width(FontFace::Wide, v.s(13), size) / v.k;
        text_right(ui, v, FontFace::Wide, 13, d.x + d.w - 16, d.y + ph + 62, size, on ? Color{255, 235, 226} : kDim);
        if (const std::optional<net::SiteDetails> s = mod_shop().site().details(m); s && !s->user.empty())
            body(ui, v, FontFace::Title, 17, d.x + 16, d.y + ph + 62, "by " + s->user, on ? Color{255, 255, 255} : kDim, d.w - 48 - sw);
        if (f) {
            const char* s = f->update ? "UPDATE" : "INSTALLED";
            const float w = ui_font::width(FontFace::Wide, v.s(13), s) / v.k + 20;
            const UiRect b{d.x + d.w - w - 10, d.y + 10, w, 27};
            ui.fill(v.x(b.x), v.y(b.y), v.s(b.w), v.s(b.h), f->update ? Color{214, 140, 16} : Color{26, 122, 62});
            body(ui, v, FontFace::Wide, 13, b.x + 10, b.y + 19, s, Color{255, 255, 255});
        }
        const ModShop& shop = mod_shop();
        if (shop.busy() && shop.busy()->id == m.id) {
            ui.fill(v.x(d.x), v.y(d.y + ph - 6), v.s(d.w), v.s(6), Color{30, 26, 27});
            ui.fill(v.x(d.x), v.y(d.y + ph - 6), v.s(d.w * progress()), v.s(6), kAmber);
        }
        hits_.add(window_rect(v, d), kCard, i);
    }
    static float progress() {
        ModShop& shop = mod_shop();
        if (!shop.busy()) return 0;
        if (shop.step() == ModShop::Step::Installing) return 1;
        return std::clamp(float(double(shop.downloaded()) / double(shop.busy()->size)), 0.0f, 1.0f);
    }

    void render_details(Ui& ui, const UiRect& d) {
        const View& v = v_;
        glass(ui, v, d);
        const SiteMod* m = chosen();
        if (!m) return;
        ModShop& shop = mod_shop();
        const float ph = 318, x = d.x + 28, w = d.w - 56, by = d.y + d.h - 126;
        picture(ui, *m, true, {d.x, d.y, d.w, ph});
        float y = d.y + ph;
        title(ui, v, 38, x, y + 50, m->name, kCream, w);
        const std::string dot = " \xc2\xb7 ";
        body(ui, v, FontFace::Wide, 14, x, y + 80, (m->version.empty() ? "" : "VERSION " + capitals(m->version) + dot) + capitals(megabytes(m->size)) + dot +
                                                        std::to_string(m->downloads) + (m->downloads == 1 ? " DOWNLOAD" : " DOWNLOADS"), kAmber, w);
        y += 114;
        const std::optional<net::SiteDetails> s = shop.site().details(*m);
        body(ui, v, FontFace::Wide, 13, x, y, "MADE BY", kRedHi);
        body(ui, v, FontFace::Title, 20, x, y + 24, !s ? "..." : s->user.empty() ? "See its web page" : s->user, kInk, w);
        y += 62;
        std::vector<std::string> lines = wrap(v, FontFace::Title, 18.5f, m->description, w);
        const size_t most = size_t(std::max(1.0f, std::floor((by - 16 - y) / 26) + 1));
        if (lines.size() > most) lines.resize(most), lines.back() += "...";
        for (const std::string& l : lines) body(ui, v, FontFace::Title, 18.5f, x, y, l, Color{222, 218, 214}, w), y += 26;

        const auto& f = found_[size_t(shown_[size_t(sel())])];
        const bool mine = shop.busy() && shop.busy()->id == m->id;
        if (mine) {
            const bool unpacking = shop.step() == ModShop::Step::Installing;
            const float p = unpacking ? shop.unpacked() : progress();
            body(ui, v, FontFace::Title, 20, x, by + 12, unpacking ? "Installing..." : "Downloading... " + megabytes(shop.downloaded()) + " of " + megabytes(m->size), kInk);
            text_right(ui, v, FontFace::Title, 20, x + w, by + 12, std::to_string(int(p * 100)) + "%", kAmber);
            ui.fill(v.x(x), v.y(by + 24), v.s(w), v.s(10), Color{52, 46, 47});
            ui.fill(v.x(x), v.y(by + 24), v.s(w * p), v.s(10), kRedHi);
            if (!unpacking) add_button(ui, {x + w - 180, by + 42, 180, 42}, "CANCEL", false, kAct);
        } else {
            add_button(ui, {x - 4, by, w * 0.645f, 64}, f ? (f->update ? "UPDATE" : "REMOVE") : "INSTALL", !(f && !f->update), kAct);
            add_button(ui, {x + w * 0.665f, by, w * 0.335f + 4, 64}, "WEB PAGE", false, kWeb);
        }
        body(ui, v, FontFace::Title, 16, x, d.y + d.h - 26, "From gtmods.site. Made by players and not tested by us.", kFaint, w);
    }

    void render_ask(Ui& ui) {
        const View& v = v_;
        std::string head, yes = "REMOVE";
        std::vector<std::string> lines;
        if (removing_) {
            head = "Remove " + removing_->name + "?";
            lines = {"It is deleted from your mods folder. You can install it again from here."};
        } else {
            const std::vector<std::string>& r = mod_shop().replaces();
            head = "Replace what you have?", yes = "REPLACE";
            std::string names;
            for (const std::string& s : r) names += (names.empty() ? "" : ", ") + s;
            lines = {names + (r.size() == 1 ? " is" : " are") + " already in your mods folder.", "Replacing deletes the installed copy, with any changes made to it."};
        }
        hits_.clear();
        const UiRect d = dialog(ui, v, head, lines, 90);
        const float w = 300, y = d.y + d.h - 104;
        add_button(ui, {d.x + d.w - 74 - w * 2, y, w, 64}, yes, yes_, kYes, yes_);
        add_button(ui, {d.x + d.w - 60 - w, y, w, 64}, "CANCEL", !yes_, kNo, !yes_);
    }

    // Tests: GT3R_MOD_SHOP="step;step..." once the list is there: tab=<0..2>, search=<text>, sort=<n>, find=<slug> (the cursor
    // on it), act (its main button), yes, no, wait (until nothing is downloaded or installed), type (the search box open).
    void scripted(App& app) {
        ModShop& shop = mod_shop();
        const ModSite::State state = shop.site().state();
        if (state != ModSite::State::Ready && state != ModSite::State::Failed) return;
        while (!script_.empty()) {
            const size_t end = std::min(script_.find(';'), script_.size());
            const std::string step = script_.substr(0, end);
            const size_t eq = step.find('=');
            const std::string k = step.substr(0, eq), a = eq == std::string::npos ? "" : step.substr(eq + 1);
            if (k == "wait" && shop.step() != ModShop::Step::None) return;
            script_.erase(0, end + 1);
            LOG_INFO("Mod Shop script: %s", step.c_str());
            if (k == "tab") return go_tab(app, std::clamp(std::atoi(a.c_str()), 0, 2));
            if (k == "search") s_search = a, filter(true);
            else if (k == "sort") s_sort = std::clamp(std::atoi(a.c_str()), 0, 2) - 1 + 3, s_sort %= 3, next_sort(app);
            else if (k == "type") begin_search(app);
            else if (k == "act") return act(app);
            else if (k == "yes" || k == "no") return answer(app, k == "yes");
            else if (k == "find") {
                bool there = false;
                for (size_t i = 0; i < shown_.size(); ++i)
                    if (all_[size_t(shown_[i])].slug == a) at_top_ = false, sel() = int(i), there = true, follow();
                if (!there) LOG_WARN("Mod Shop script: no %s", a.c_str());
            }
        }
    }

    View v_;
    UiRect grid_{};
    float ex_ = 0, ey_ = 0, dt_ = 0, wheel_ = 0;
    HitList hits_;
    SupportedBy supported_;
    PointerInput pointer_, key_pointer_;
    TextKeyboard keyboard_;
    bool at_top_ = false; // the list came in while the page was open: its cursor stays on the first until it is moved
    bool asked_ = false, typing_ = false, via_pad_ = false, yes_ = false;
    std::optional<SiteMod> removing_;
    int seen_list_ = -1, seen_shop_ = -1, rows_ = 3, drag_ = -1;
    int first_[2] = {0, 0};
    s64 all_id_ = 0; // the cursor's mod
    std::vector<SiteMod> all_;
    std::vector<std::optional<net::FoundMod>> found_; // by all_
    std::vector<std::string> keys_;                   // what the search looks in, by all_
    std::vector<int> shown_;                          // the tab's, indices into all_
    std::string filtered_, script_;
    std::map<std::string, Art> art_;
    u64 frame_ = 0;
    static inline int s_tab = 0, s_sort = 0, s_sel[2] = {0, 0};
    static inline std::string s_search;
};

} // namespace

std::unique_ptr<Screen> make_mod_shop_screen(int tab) { return std::make_unique<ModShopPage>(tab); }

GT3R_REGISTER_PLAYER_SCREEN(mod_shop, "modshop", "Mod Shop", "Get cars and tracks made by players.", 4,
                            [] { return make_mod_shop_screen(0); });

} // namespace gt3r
