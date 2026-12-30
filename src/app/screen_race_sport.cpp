// Gran Turismo 3: Sport's in-race screens (the mockup approved 2026-12-10): the race menu (GT3's yellow buttons kept as they
// are, the heading and the grid drawn new around them, the race behind sharp and untinted), its SETTING and OPTIONS pages
// (with the qualifying tyre and the race's tyre plan), the pause list, the results panel and the replay's tag and bar. The
// HUD is GT3's, untouched. (Race screen code map: docs/dev/RACE.md.)

#include "app/screen_race_impl.h"
#include "app/sport_look.h"
#include "game/race_classes.h"

#include "render/deferred_uploads.h"
#include <atomic>
#include <chrono>
#include <exception>
#include <system_error>
#include <thread>

namespace gt3r::race_screen {

namespace {

using namespace sport;

constexpr Color kYellow{255, 204, 0}, kInkDark{17, 17, 17};

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(u8(c)));
    return s;
}

// A tyre set's colour (F1's: soft red, medium yellow, hard white; Sports green, Stock grey).
Color tire_colour(int stage) {
    switch (stage) {
    case 7: return {232, 65, 44};
    case 5: return {255, 204, 0};
    case 3: return {244, 241, 238};
    case 1: return {92, 196, 106};
    default: return {154, 154, 150};
    }
}

std::string clock_text(double s) {
    if (s <= 0) return "";
    const int m = int(s / 60);
    char b[32];
    std::snprintf(b, sizeof b, "%d'%04.1f", m, s - m * 60.0);
    return b;
}

std::string fit(FontFace f, float em, std::string s, float w) {
    if (ui_font::width(f, em, s) <= w) return s;
    while (!s.empty() && ui_font::width(f, em, s + "...") > w) s.pop_back();
    return s + "...";
}

void text_right(Ui& ui, FontFace f, float em, float right, float baseline, const std::string& s, Color c) {
    ui.text_face(f, em, right - ui_font::width(f, em, s), baseline, s, c);
}

// A class chip: its name on a filled box; returns its width.
float chip(Ui& ui, const View& v, float x, float baseline, const std::string& s, Color fill, Color ink, float em = 18) {
    const float w = ui_font::width(FontFace::Heavy, v.s(em), s) + v.s(16);
    ui.fill(x, baseline - v.s(em * 0.95f), w, v.s(em * 1.25f), fill);
    ui.text_face(FontFace::Heavy, v.s(em), x + v.s(8), baseline, s, ink);
    return w;
}

} // namespace

// A row's car name as UTF-8, without the class and place a multiclass race puts before it (the grid shows the class).
std::string RaceScreen::sport_row_name(const ResultRow& r) {
    std::string n = text::game_text_to_utf8(r.name, hud_.fonts().jis());
    if (multiclass_.active())
        if (const size_t p = n.find("  "); p != std::string::npos) n = n.substr(p + 2);
    return n;
}

// --- what is drawn in the new look ---------------------------------------------------------------------------------

bool RaceScreen::sport_menus() const {
    return field_ && (!two_player_ || split_race_) && license_event_.empty() && !concept_menus() && !online_;
}

bool RaceScreen::sport_pause() const {
    return (!two_player_ || split_race_) && license_event_.empty() && !concept_menus() && !online_;
}

std::string RaceScreen::session_name() const {
    if (!free_run_ || replaying_) return "";
    return session_ == Session::Qualifying ? "Qualifying" : session_ == Session::Practice ? "Practice" : session_ == Session::TrackDay ? "Track day" : "Free run";
}

float RaceScreen::sport_dt() {
    const u64 now = SDL_GetTicksNS();
    const float dt = sport_ticks_ ? float(double(now - sport_ticks_) * 1e-9) : 0.0f;
    sport_ticks_ = now;
    return std::clamp(dt, 0.0f, 1.0f / 20);
}

// The torn cursor on row `key` at (x, y, w, h) design units; yellow on the race menu's pages, red elsewhere.
void RaceScreen::sport_cursor(Ui& ui, const sport::View& v, int key, float x, float y, float w, float h, bool yellow) {
    const float dt = sport_dt();
    if (yellow) {
        // The race menu's pages: a plain slanted yellow bar (the mockup's), sliding to the row; the text on it in black.
        if (key != sport_cur_key_) {
            sport_bar_y_.to = y;
            if (sport_cur_key_ < 0 || sport_cur_yellow_ != yellow) sport_bar_y_.snap();
            sport_cur_key_ = key;
        }
        sport_cur_yellow_ = true;
        sport_bar_y_.step(dt, 260, 26);
        const float X = v.x(x), Y = v.y(sport_bar_y_.x), W = v.s(w), H = v.s(h);
        const Color hi{255, 222, 80}, lo{255, 196, 0};
        const SDL_FPoint p[4] = {{X, Y + H * 0.08f}, {X + W, Y}, {X + W * 0.99f, Y + H}, {X + W * 0.01f, Y + H * 0.92f}};
        const Color c[4] = {hi, lo, lo, hi};
        fan(ui.renderer(), p, 4, c);
        poly(ui.renderer(), {{X + v.s(4), Y - v.s(1)}, {X + W, Y - v.s(4)}, {X + W, Y - v.s(2.5f)}, {X + v.s(4), Y + v.s(2)}}, Color{255, 255, 255, 230});
        return;
    }
    if (sport_cur_yellow_) {
        sport_cur_ = {};
        sport_cur_key_ = -1;
        sport_cur_yellow_ = false;
    }
    if (key != sport_cur_key_) {
        sport_cur_.to(x, y, w, h, 0, u32(key + 1) * 2654435761u, sport_cur_key_ >= 0);
        sport_cur_key_ = key;
    }
    sport_cur_.step(dt);
    sport_cur_.draw(ui.renderer(), v, 1);
}

std::string RaceScreen::sport_course() const {
    return text::game_text_to_utf8(course_name_, const_cast<RaceScreen*>(this)->hud_.fonts().jis());
}

std::string RaceScreen::sport_summary() const {
    std::string s = sport_course();
    if (race_laps_ > 0) s += (s.empty() ? "" : " \xc2\xb7 ") + std::to_string(race_laps_) + (race_laps_ == 1 ? " lap" : " laps");
    if (field_) s += " \xc2\xb7 " + std::to_string(field_->opponents() + (split_race_ ? 2 : 1)) + " cars";
    return s;
}

// A car's class for the grid: its class in a multiclass race, else its own class (none: "").
std::string RaceScreen::sport_class(int car) const {
    if (multiclass_.active()) {
        const int c = multiclass_.of_car(car);
        return c >= 0 ? multiclass_.name(c) : "";
    }
    const std::string label = car == -2 ? (preset_.car2.empty() ? car_.label : preset_.car2) : car < 0 ? car_.label : field_ && car < field_->opponents() ? field_->opponent_label(car) : "";
    if (label.empty()) return "";
    const game::CarClassEntry* e = game::race_classes().car(label);
    if (!e && label.rfind("ar_", 0) == 0) e = game::race_classes().car(std::string_view(label).substr(3)); // (an arcade car: its GT car's)
    std::string n = e ? game::group_name(game::group_key(*e, false)) : "";
    if (const size_t p = n.find(" ("); p != std::string::npos) n.resize(p); // ("Road S (supercars)": its class)
    return n;
}

// --- the race menu -------------------------------------------------------------------------------------------------

void RaceScreen::draw_sport_menu(App& app, Ui& ui, const SDL_FRect& dst) {
    g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
    float ex = 0;
    const View v = fit_view(ui, &ex);
    heading(ui, v, prerace_ ? "RACE MENU" : "RESULTS", sport_summary(), 1, kYellow, Color{255, 242, 184}, 120);
    quick_menu_.draw(ui.renderer(), dst); // GT3's buttons, as they are
    const std::vector<ResultRow>& rows = menu_rows_;
    if (rows.empty()) return;
    // The grid: lined up with the buttons, from under the heading to above them.
    SDL_FRect span{};
    const bool has_span = quick_menu_.items_span(dst, span);
    const float gx = has_span ? span.x : v.x(v.w / 2 - 509), gw = has_span ? span.w : v.s(1018);
    const float top = v.y(150), bottom = has_span ? span.y - v.s(14) : v.y(640);
    const float head = v.s(36), rh = v.s(72);
    const int fits = std::max(1, int((bottom - top - head) / rh));
    const int n = int(rows.size()), shown = std::min(n, fits);
    // The player's row kept in view; ↑ ↓ scroll (update_quick_menu).
    const int mine = int(std::find_if(rows.begin(), rows.end(), [](const ResultRow& r) { return r.player; }) - rows.begin());
    if (sport_grid_follow_ && mine < n) sport_grid_top_ = std::clamp(mine - shown / 2, 0, n - shown);
    sport_grid_top_ = std::clamp(sport_grid_top_, 0, n - shown);
    const float ch = head + float(shown) * rh;
    ui.fill(gx, top, gw, ch, kGlass);
    const float s = gw / v.s(1018); // (the grid's columns as the mockup's, in its width)
    auto cx = [&](float d) { return gx + v.s(d) * s; };
    ui.text_face(FontFace::Wide, v.s(11), cx(16), top + v.s(27), prerace_ ? "GRID" : "POS", kFaint);
    ui.text_face(FontFace::Wide, v.s(11), cx(240), top + v.s(27), "CAR", kFaint);
    bool classes = false;
    for (const ResultRow& r : rows) classes = classes || !sport_class(r.car).empty();
    if (classes) ui.text_face(FontFace::Wide, v.s(11), cx(700), top + v.s(27), "CLASS", kFaint);
    text_right(ui, FontFace::Wide, v.s(11), cx(994), top + v.s(27), prerace_ ? "QUALIFYING" : "TIME", kFaint);
    for (int k = 0; k < shown; ++k) {
        const int i = sport_grid_top_ + k;
        const ResultRow& r = rows[size_t(i)];
        const float y = top + head + float(k) * rh;
        ui.fill(gx, y + rh - v.s(1), gw, v.s(1), kLine);
        const float d = (rh / v.k - 78) / 2; // (the mockup's 78-unit row's parts, centred in this one)
        if (r.player)
            poly(ui.renderer(), {{gx + v.s(4), y + v.s(6)}, {gx + gw - v.s(4), y + v.s(3)}, {gx + gw - v.s(8), y + rh - v.s(3)}, {gx + v.s(8), y + rh - v.s(6)}},
                 kYellow);
        const Color ink = r.player ? kInkDark : kInk;
        Style ps;
        ps.em = v.s(52), ps.color = r.player ? kInkDark : kCream, ps.shadow = !r.player;
        label(ui, cx(16), y + v.s(58 + d), std::to_string(i + 1), ps);
        draw_car_icon(app, r.car, SDL_FRect{cx(92), y + v.s(6 + d), v.s(132), v.s(66)}, size_t(k), true);
        Style ns = ps;
        ns.em = v.s(34), ns.color = ink;
        const std::string name = fit(FontFace::Heavy, v.s(34), sport_row_name(r), cx(690) - cx(240));
        label(ui, cx(240), y + v.s(52 + d), name, ns);
        if (const std::string c = sport_class(r.car); !c.empty())
            chip(ui, v, cx(700), y + v.s(48 + d), c, r.player ? kInkDark : kYellow, r.player ? kYellow : kInkDark);
        std::string t = r.time == race::kNoTimeText ? "" : text::game_text_to_utf8(r.time, hud_.fonts().jis());
        if (t.empty() || t.find('?') != std::string::npos) t = r.player ? "You \xc2\xb7 not run" : "\xe2\x80\x94";
        text_right(ui, t.find('\'') != std::string::npos ? FontFace::Heavy : FontFace::Body, v.s(t.find('\'') != std::string::npos ? 28 : 20), cx(994),
                   y + v.s(50 + d), t, r.player ? kInkDark : kInk);
    }
    if (n > shown) { // more cars: where the list is, and how to scroll it
        const std::string more = std::to_string(sport_grid_top_ + 1) + "\xe2\x80\x93" + std::to_string(sport_grid_top_ + shown) + " of " +
                                 std::to_string(n) + "  \xc2\xb7  up / down to scroll";
        text_right(ui, FontFace::Wide, v.s(11), gx + gw, top - v.s(10), upper(more), kDim);
    }
}

// --- SETTING and OPTIONS -------------------------------------------------------------------------------------------

std::vector<RaceScreen::SetKey> RaceScreen::settings_keys() const {
    std::vector<SetKey> k{SetKey::Trans};
    if (!online_ && !two_player_) k.insert(k.end(), {SetKey::Asm, SetKey::Tcs}); // (Race Edition: the player's aids)
    if (race_free_tires_ && !player_tire_sets_.empty()) {
        if (launch_.request.qualifying) k.push_back(SetKey::Qual);
        k.insert(k.end(), {SetKey::Strategy, SetKey::Start, SetKey::Stop0, SetKey::Stop1, SetKey::Stop2});
    } else if (custom_race()) { // (tyres that are not chosen: shown, greyed)
        if (launch_.request.qualifying) k.push_back(SetKey::Qual);
        k.push_back(SetKey::Start);
    }
    return k;
}

int RaceScreen::qual_stage() const {
    if (qual_tire_ >= 0) return qual_tire_;
    int best = player_plan_.start;
    for (const race::TireSet& t : player_tire_sets_) best = std::max(best, t.stage); // (the softest: the highest stage)
    return best;
}

// The plan's stints: (first lap, last lap, set) by the sets' lives on this course; the last set kept to the flag when
// staying out costs less than a stop (race::stay_out_laps), as the race runs it.
std::vector<std::array<int, 3>> RaceScreen::plan_stints(const race::TirePlan& plan) const {
    std::vector<std::array<int, 3>> out;
    const int laps = std::max(1, race_spec_.laps);
    auto set_of = [&](int stage) -> const race::TireSet* {
        for (const race::TireSet& t : player_tire_sets_)
            if (t.stage == stage) return &t;
        return nullptr;
    };
    int lap = 0, stops = 0, stage = plan.start;
    while (lap < laps && out.size() < 8) {
        const race::TireSet* t = set_of(stage);
        const int life = t && t->life_m > 0 ? std::max(1, int(t->life_m / std::max(1.0f, race_spec_.lap_m))) : laps;
        const int next_stage = race::plan_set_after(plan, stops + 1);
        const race::TireSet* nt = set_of(next_stage < 0 ? stage : next_stage);
        const int stay = t && nt ? race::stay_out_laps(*t, *nt, race_spec_.lap_m) : 0;
        if (lap + life >= laps || laps - (lap + life) <= stay) {
            out.push_back({lap + 1, laps, stage});
            break;
        }
        out.push_back({lap + 1, lap + life, stage});
        lap += life, ++stops;
        stage = next_stage < 0 ? stage : next_stage;
    }
    return out;
}

const std::vector<race::TirePlan>& RaceScreen::leaning_plans() {
    if (leaning_plans_.empty() && !player_tire_sets_.empty()) {
        const auto ranked = race::ranked_tire_plans(player_tire_sets_, race_spec_.laps, race_spec_.lap_m, race::two_compound_plans(race_spec_));
        for (int l = 0; l < 3; ++l) {
            race::TirePlan p = l == 0 ? recommended_plan_ : race::leaning_plan(ranked, race::StrategyLeaning(l));
            if (p.start < 0) p = recommended_plan_;
            leaning_plans_.push_back(p);
        }
    }
    return leaning_plans_;
}

void RaceScreen::draw_sport_panel(App&, Ui& ui) {
    g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
    float ex = 0;
    const View v = fit_view(ui, &ex);
    const bool settings = panel_ == Panel::Settings;
    ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 150});
    heading(ui, v, settings ? "SETTING" : "OPTIONS", "Race menu \xe2\x80\xba " + std::string(settings ? "Setting" : "Options") + " \xc2\xb7 " + sport_summary(), 1,
            kYellow, Color{255, 242, 184}, 120);
    const std::vector<OptionRow> rows = option_rows();
    const std::vector<SetKey> keys = settings ? settings_keys() : std::vector<SetKey>{};
    const int n = int(rows.size());
    panel_sel_ = std::clamp(panel_sel_, 0, n - 1);
    // Section captions above the settings' groups.
    auto section = [&](int i) -> const char* {
        if (!settings || i >= int(keys.size())) return nullptr;
        if (i == 0) return "CAR";
        if (keys[size_t(i)] == SetKey::Qual) return "QUALIFYING";
        if (keys[size_t(i)] == SetKey::Strategy || (keys[size_t(i)] == SetKey::Start && !race_free_tires_)) return "RACE";
        return nullptr;
    };
    const float X0 = 44, W0 = 760, kRow = 56, kSec = 38, kHelp = 50, top0 = 170;
    std::vector<float> ys;
    float y = top0;
    for (int i = 0; i < n; ++i) {
        if (section(i)) y += kSec;
        ys.push_back(y);
        y += kRow;
    }
    ui.fill(v.x(X0), v.y(top0), v.s(W0), v.s(y + kHelp - top0), Color{18, 14, 15, 196});
    sport_rows_.clear();
    sport_cursor(ui, v, (settings ? 100 : 200) + panel_sel_, X0 + 6, ys[size_t(panel_sel_)] + 3, W0 - 12, kRow - 6, true);
    for (int i = 0; i < n; ++i) {
        const OptionRow& row = rows[size_t(i)];
        const bool on = i == panel_sel_;
        if (const char* sec = section(i))
            ui.text_face(FontFace::Wide, v.s(11), v.x(X0 + 22), v.y(ys[size_t(i)] - 12), sec, kYellow);
        const float X = v.x(X0), Y = v.y(ys[size_t(i)]), W = v.s(W0), H = v.s(kRow);
        ui.fill(X, Y + H - v.s(1), W, v.s(1), kLine);
        Style ns;
        ns.em = v.s(28), ns.scale = on ? 1.08f : 1, ns.shadow = !on;
        ns.color = row.greyed ? (on ? Color{0, 0, 0, 140} : kFaint) : on ? kInkDark : kCream;
        label(ui, X + v.s(22), Y + v.s(38), row.label, ns);
        const float vw = v.s(300), vx = X + W - v.s(22) - vw;
        const Color vc = row.greyed ? (on ? Color{0, 0, 0, 140} : kFaint) : on ? kInkDark : kInk;
        const float tw = ui_font::width(FontFace::Body, v.s(20), row.value);
        ui.text_face(FontFace::Body, v.s(20), vx + vw / 2 - tw / 2, Y + v.s(36), row.value, vc);
        if (on && !row.greyed) {
            ui.text_face(FontFace::Body, v.s(24), vx, Y + v.s(37), "\xe2\x80\xb9", vc);
            ui.text_face(FontFace::Body, v.s(24), vx + vw - v.s(10), Y + v.s(37), "\xe2\x80\xba", vc);
        }
        sport_rows_.push_back({X, Y, W, H});
    }
    // The help line: what the row does.
    std::string help;
    const std::string& lab = rows[size_t(panel_sel_)].label;
    if (rows[size_t(panel_sel_)].greyed && settings && !race_free_tires_)
        help = dirt_course() ? "Every car runs its dirt tyres here"
               : launch_.request.tire_wear == 1 ? "Controlled tyres are on: every car runs the same set"
                                                : "Tyre wear is off: every car runs its standard set";
    else if (rows[size_t(panel_sel_)].greyed && settings) help = "Turn Recommended strategy off to set your own tyres";
    else if (lab == "Transmission") help = "The gearbox for this race";
    else if (lab == "Stability (ASM)") help = "ON: your car's own stability control. OFF: none";
    else if (lab == "Traction (TCS)") help = "ON: your car's own traction control. OFF: none, the wheels can spin";
    else if (lab == "Qualifying tires") help = qualifying_done_ ? "Qualifying is over" : "The set you qualify on: fresh, and only for qualifying";
    else if (lab == "Recommended strategy") help = "The plan a CPU driver of that style takes. OFF: your own";
    else if (lab == "Start tires") help = "The set you start the race on";
    else if (lab.rfind("Pit stop", 0) == 0)
        help = race::two_compound_plans(race_spec_) ? "The set fitted at that stop (\xe2\x80\x94: the same again). Two compounds in the race"
                                                    : "The set fitted at that stop (\xe2\x80\x94: the same again)";
    else if (lab == "Camera") help = "Where you watch from. Select changes it while driving";
    else if (lab == "Music") help = "The race songs";
    else if (lab == "Vibration") help = "The pad's rumble";
    else if (lab == "Display") help = "The HUD on or off";
    else if (lab == "2P split") help = "How the screen is split";
    const float hy = v.y(y);
    ui.fill(v.x(X0), hy, v.s(W0), v.s(kHelp), Color{0, 0, 0, 77});
    ui.text_face(FontFace::Body, v.s(17), v.x(X0 + 22), hy + v.s(31), help, kDim);
    ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054), "{Cross} Change    {Circle} Back to the race menu", Color{214, 210, 206});

    // The card at the right.
    const float bx = X0 + W0 + 28, bw = v.w - 44 - bx;
    const SetKey key = settings && panel_sel_ < int(keys.size()) ? keys[size_t(panel_sel_)] : SetKey::Trans;
    const bool aid = key == SetKey::Asm || key == SetKey::Tcs;
    const float card_h = std::max(y + kHelp - top0, aid ? 600.0f : 300.0f);
    ui.fill(v.x(bx), v.y(top0), v.s(bw), v.s(card_h), Color{18, 14, 15, 196});
    auto titles = [&](const std::string& cap, const std::string& big, const std::string& note) {
        ui.text_face(FontFace::Wide, v.s(11), v.x(bx + 30), v.y(top0 + 40), upper(cap), kFaint);
        Style bs;
        bs.em = v.s(42), bs.color = kCream;
        label(ui, v.x(bx + 30), v.y(top0 + 92), big, bs);
        ui.text_face(FontFace::Body, v.s(17), v.x(bx + 30), v.y(top0 + 124), note, kDim);
    };
    if (aid) { // what the aid does, and ON against OFF (the one set lit)
        const bool is_asm = key == SetKey::Asm, on_now = is_asm ? player_asm() : player_tcs();
        titles("Driving aid", lab + ": " + rows[size_t(panel_sel_)].value,
               is_asm ? "Active Stability Management" : "Traction Control System");
        static const char* const kAsm[] = {
            "Watches how the car turns against how you steer. When the car starts to slide wide",
            "(understeer) or swing its tail out (oversteer), it brakes single wheels and trims the",
            "throttle to bring the car back in line."};
        static const char* const kTcs[] = {
            "Watches the driven wheels against the car's speed. When they start to spin under",
            "power, out of slow corners or on a wet or dirt surface, it cuts the engine's power",
            "until they grip again."};
        ui.text_face(FontFace::Wide, v.s(11), v.x(bx + 30), v.y(top0 + 178), "WHAT IT DOES", kFaint);
        for (int i = 0; i < 3; ++i)
            ui.text_face(FontFace::Body, v.s(19), v.x(bx + 30), v.y(top0 + 212 + float(i) * 28), is_asm ? kAsm[i] : kTcs[i], kCream);
        struct Side {
            const char* head;
            const char* lines[3];
        };
        const Side sides[2] = {
            {"ON", {is_asm ? "The car's own ASM, at the level" : "The car's own TCS, at the level",
                    is_asm ? "set on its settings page." : "set on its settings page.",
                    is_asm ? "Steadier, easier to catch a slide." : "Clean starts and exits."}},
            {"OFF", {is_asm ? "No stability help: the car goes" : "No traction help: full power",
                     is_asm ? "where its grip and your hands" : "whenever you ask for it, so the",
                     is_asm ? "take it. Quicker if you're precise." : "wheels can spin and step out."}}};
        const float sy = top0 + 330, sw = (bw - 60 - 20) / 2, sh = 170;
        for (int s = 0; s < 2; ++s) {
            const bool lit = (s == 0) == on_now;
            const float sx = bx + 30 + float(s) * (sw + 20);
            ui.fill(v.x(sx), v.y(sy), v.s(sw), v.s(sh), lit ? Color{255, 204, 0, 36} : Color{255, 255, 255, 8});
            if (lit) ui.fill(v.x(sx), v.y(sy), v.s(3), v.s(sh), kYellow);
            Style hs;
            hs.em = v.s(26), hs.color = lit ? kCream : kDim;
            label(ui, v.x(sx + 20), v.y(sy + 42), sides[s].head, hs);
            if (lit) ui.text_face(FontFace::Wide, v.s(10), v.x(sx + 20 + text_w(hs, sides[s].head) / v.k + 14), v.y(sy + 38), "SET", kYellow);
            for (int i = 0; i < 3; ++i)
                ui.text_face(FontFace::Body, v.s(18), v.x(sx + 20), v.y(sy + 82 + float(i) * 28), sides[s].lines[i], lit ? kCream : kDim);
        }
        ui.text_face(FontFace::Body, v.s(16), v.x(bx + 30), v.y(sy + sh + 40),
                     "Only your car: the CPU cars keep theirs. Lights on the HUD show which aids are on.", kDim);
        return;
    }
    if (!settings || key == SetKey::Trans || player_tire_sets_.empty()) {
        titles(settings ? "Your car for this race" : "How the race looks and sounds", lab + ": " + rows[size_t(panel_sel_)].value, help);
        return;
    }
    // A stint bar: each set as a block as long as its laps.
    auto stint_bar = [&](float x, float yy, float w, float h, const std::vector<std::array<int, 3>>& st, bool labels) {
        const int laps = std::max(1, race_spec_.laps);
        float at = x;
        for (const auto& s : st) {
            const float sw = w * float(s[1] - s[0] + 1) / float(laps);
            const float gap = labels ? v.s(4) : v.s(2);
            const Color c = tire_colour(s[2]);
            if (labels) {
                const float sk = v.s(8);
                poly(ui.renderer(), {{at + sk, yy}, {at + sw - gap, yy}, {at + sw - gap - sk, yy + h}, {at, yy + h}}, c);
                const std::string nm = race::tire_choice_name(s[2]);
                const std::string word = nm.rfind("Racing ", 0) == 0 ? nm.substr(7) : nm;
                if (sw > v.s(70)) {
                    ui.text_face(FontFace::Heavy, v.s(20), at + v.s(14), yy + v.s(24), fit(FontFace::Heavy, v.s(20), word, sw - v.s(24)), kInkDark);
                    ui.text_face(FontFace::Wide, v.s(9), at + v.s(14), yy + v.s(44),
                                 "LAPS " + std::to_string(s[0]) + "\xe2\x80\x93" + std::to_string(s[1]), Color{17, 17, 17, 200});
                }
            } else {
                ui.fill(at, yy, std::max(1.0f, sw - gap), h, c);
            }
            at += sw;
        }
    };
    if (key == SetKey::Qual) {
        const int q = qual_stage();
        titles("Qualifying", race::tire_choice_name(q) + " for qualifying",
               "A fresh set for qualifying only. The race starts on its own start tyres, fresh.");
        stint_bar(v.x(bx + 30), v.y(top0 + 156), v.s(bw - 60), v.s(54), {{1, std::max(1, race_spec_.laps), q}}, false);
        ui.text_face(FontFace::Heavy, v.s(20), v.x(bx + 44), v.y(top0 + 190), race::tire_choice_name(q), kInkDark);
        return;
    }
    static constexpr const char* kLeaning[] = {"Neutral", "Aggressive", "Conservative"};
    const auto st = plan_stints(player_plan_);
    const int stops = int(st.size()) - 1;
    const float est = race::plan_time_estimate(player_tire_sets_, player_plan_, race_spec_.laps, race_spec_.lap_m);
    titles(std::string("Your race plan \xc2\xb7 ") + (tires_recommended() ? kLeaning[std::clamp(tire_strategy_, 0, 2)] : "your own"),
           (stops == 0 ? std::string("No stops") : std::to_string(stops) + (stops == 1 ? " stop" : " stops")) +
               (est > 0 ? " \xc2\xb7 " + clock_text(est) + " estimated" : ""),
           "Stops are made as each set wears out, about every " +
               std::to_string(st.empty() ? 0 : st.front()[1] - st.front()[0] + 1) + " laps on the first set; a stop costs about 20 s.");
    stint_bar(v.x(bx + 30), v.y(top0 + 156), v.s(bw - 60), v.s(54), st, true);
    // The recommended plans and the player's own, the one in use lit.
    ui.text_face(FontFace::Wide, v.s(11), v.x(bx + 30), v.y(top0 + 256), "THE RECOMMENDED PLANS", kFaint);
    const std::vector<race::TirePlan>& lp = leaning_plans();
    for (int i = 0; i < 4; ++i) {
        const race::TirePlan& p = i < 3 ? (size_t(i) < lp.size() ? lp[size_t(i)] : player_plan_) : player_plan_;
        const bool lit = i < 3 ? tires_recommended() && tire_strategy_ == i : !tires_recommended();
        const float ry = top0 + 272 + float(i) * 52;
        if (ry + 52 > top0 + card_h) break;
        if (lit) {
            ui.fill(v.x(bx + 30), v.y(ry), v.s(bw - 60), v.s(52), Color{255, 204, 0, 36});
            ui.fill(v.x(bx + 30), v.y(ry), v.s(3), v.s(52), kYellow);
        }
        ui.fill(v.x(bx + 30), v.y(ry + 51), v.s(bw - 60), v.s(1), kLine);
        Style ps;
        ps.em = v.s(22), ps.color = lit ? kCream : kDim;
        label(ui, v.x(bx + 44), v.y(ry + 34), i < 3 ? kLeaning[i] : "Yours", ps);
        const auto ps_st = plan_stints(p);
        stint_bar(v.x(bx + 230), v.y(ry + 18), v.s(bw - 60 - 200 - 280), v.s(16), ps_st, false);
        const int pst = int(ps_st.size()) - 1;
        text_right(ui, FontFace::Wide, v.s(11), v.x(bx + bw - 160), v.y(ry + 31), std::to_string(pst) + (pst == 1 ? " STOP" : " STOPS"), kDim);
        const float pe = race::plan_time_estimate(player_tire_sets_, p, race_spec_.laps, race_spec_.lap_m);
        text_right(ui, FontFace::Heavy, v.s(22), v.x(bx + bw - 44), v.y(ry + 34), clock_text(pe), kAmber);
    }
}

int RaceScreen::sport_row_at(float x, float y) const {
    for (size_t i = 0; i < sport_rows_.size(); ++i) {
        const SDL_FRect& r = sport_rows_[i];
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return int(i);
    }
    return -1;
}

// --- the pause list ------------------------------------------------------------------------------------------------

void RaceScreen::draw_sport_pause(Ui& ui) {
    g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
    float ex = 0;
    const View v = fit_view(ui, &ex);
    // Darker at the left behind the list, the race (and its HUD) clear at the right.
    const float W = ui.width(), H = ui.height();
    quad(ui.renderer(), 0, 0, v.x(640), H, Color{8, 6, 7, 220}, Color{8, 6, 7, 180}, Color{8, 6, 7, 180}, Color{8, 6, 7, 220});
    quad(ui.renderer(), v.x(640), 0, v.x(1000) - v.x(640), H, Color{8, 6, 7, 180}, Color{8, 6, 7, 0}, Color{8, 6, 7, 0}, Color{8, 6, 7, 180});
    (void)W;
    std::string title = replaying_ ? (player_.done() ? "END OF REPLAY" : "REPLAY") : online_ ? "MENU" : "PAUSED";
    std::string sub;
    if (field_ && !replaying_) {
        const HudData d = const_cast<RaceScreen*>(this)->hud_data(0);
        if (race_laps_ > 0) sub = "Lap " + std::to_string(std::clamp(d.lap, 1, race_laps_)) + "/" + std::to_string(race_laps_);
        if (split_race_) {
            auto place = [](int p) { return std::to_string(p) + (p % 100 / 10 == 1 ? "th" : p % 10 == 1 ? "st" : p % 10 == 2 ? "nd" : p % 10 == 3 ? "rd" : "th"); };
            sub += (sub.empty() ? "" : " \xc2\xb7 ") + ("Player 1: " + place(d.position)) + ", Player 2: " +
                   place(const_cast<RaceScreen*>(this)->hud_data(1).position);
        } else if (d.position > 0) sub += (sub.empty() ? "" : " \xc2\xb7 ") + std::to_string(d.position) + (d.position == 1 ? "st" : d.position == 2 ? "nd" : d.position == 3 ? "rd" : "th");
    }
    if (online_) sub = "The race goes on";
    // A solo run (no race field): a time trial, practice, qualifying; its times under the list.
    std::vector<std::pair<std::string, std::string>> stats;
    if (!field_ && !replaying_ && !online_) {
        const HudData d = const_cast<RaceScreen*>(this)->hud_data(0);
        auto t = [](double s) {
            if (s <= 0) return std::string("--'--.---");
            const long long ms = std::llround(s * 1000);
            char b[32];
            std::snprintf(b, sizeof b, "%lld'%02lld.%03lld", ms / 60000, ms / 1000 % 60, ms % 1000);
            return std::string(b);
        };
        const std::string session = session_name();
        if (!session.empty()) {
            sub = session;
            if (session_limit_s_ > 0) {
                const int left = std::max(0, int(session_limit_s_ - race_time_));
                char b[32];
                std::snprintf(b, sizeof b, " \xc2\xb7 %d:%02d left", left / 60, left % 60);
                sub += b;
            }
        } else {
            sub = "Time trial";
            if (d.lap > 0) sub += " \xc2\xb7 Lap " + std::to_string(d.lap);
        }
        stats.push_back({session.empty() ? "Best lap" : "Your best", t(d.best_lap)});
        stats.push_back({"Last lap", t(d.last_lap)});
        // Qualifying: where its best lap puts the player on the grid so far, and the pole.
        if (session_ == Session::Qualifying && solo_field_) {
            const ExactBestLaps b = exact_best_laps(*solo_field_);
            if (!b.car.empty()) {
                size_t pole = 0;
                for (size_t k = 1; k < b.car.size(); ++k) if (b.car[k] < b.car[pole]) pole = k;
                if (b.car[0] != race::kPracticeNoTime) {
                    int place = 1;
                    for (size_t k = 1; k < b.car.size(); ++k) place += b.car[k] < b.car[0];
                    stats.push_back({"Grid place", std::to_string(place) + (place == 1 ? "st" : place == 2 ? "nd" : place == 3 ? "rd" : "th") +
                                                       " of " + std::to_string(b.car.size())});
                }
                if (b.car[pole] != race::kPracticeNoTime) {
                    const std::string who = pole == 0 ? "You" : car_display_name(solo_field_->opponent_label(int(pole) - 1));
                    stats.push_back({"Pole", t(double(b.car[pole]) / 1000.0) + " \xc2\xb7 " + who});
                }
            }
        } else if (session.empty()) {
            stats.push_back({"Laps", std::to_string(std::max(d.laps_recorded, 0))});
        }
    }
    if (day_ && !replaying_) { // (Race Edition: Track Day)
        stats = day_stats(const_cast<RaceScreen*>(this)->hud_data(0).last_lap);
        sub = day_sub();
        if (day_menu_) title = "IN THE PITS", ui.fill(0, 0, W, H, Color{6, 4, 4, 115});
        draw_day_board(ui, v, ex);
    }
    heading(ui, v, title, sub, 1, kRed, Color{255, 225, 210}, 120);
    const std::vector<std::string> items = pause_items();
    const int n = int(items.size());
    pause_sel_ = std::clamp(pause_sel_, 0, n - 1);
    const float X0 = 44, W0 = 560, kRow = 56, top = 170;
    sport_rows_.clear();
    ui.fill(v.x(X0), v.y(top), v.s(W0), v.s(kRow * float(n)), Color{18, 14, 15, 128});
    sport_cursor(ui, v, 300 + pause_sel_, X0 + 6, top + float(pause_sel_) * kRow + 3, W0 - 12, kRow - 6, false);
    for (int i = 0; i < n; ++i) {
        const bool on = i == pause_sel_;
        const float X = v.x(X0), Y = v.y(top + float(i) * kRow), Wd = v.s(W0), Hd = v.s(kRow);
        ui.fill(X, Y + Hd - v.s(1), Wd, v.s(1), kLine);
        std::string name = items[size_t(i)], value;
        if (name == "Camera") value = camera_.view_name();
        if (name == "Player 2 gearbox") value = controls2_.config().automatic ? "AT" : "MT";
        if (name == "Gearbox" || name == "Player 1 gearbox") value = controls_.config().automatic ? "AT" : "MT";
        if (day_menu_) value = day_value(name);
        const bool off = name == "Try again" && retry_locked_; // (greyed after a record, as GT3's RETRY)
        Style ns;
        ns.em = v.s(28), ns.scale = on ? 1.08f : 1;
        ns.color = off ? kFaint : on ? Color{255, 255, 255} : kCream;
        label(ui, X + v.s(22), Y + v.s(38), name, ns);
        if (!value.empty()) text_right(ui, FontFace::Body, v.s(20), X + Wd - v.s(28), Y + v.s(36), value, on ? Color{255, 255, 255} : kInk);
        sport_rows_.push_back({X, Y, Wd, Hd});
    }
    const char* resume = replaying_ ? "{Circle} Resume" : day_menu_ ? "{Left}{Right} Change    {Triangle} Head back out" : "{Triangle} Resume";
    ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054), std::string("{Cross} Choose    ") + resume, Color{214, 210, 206});
    float below = top + kRow * float(n) + 30;
    if (!stats.empty()) {
        const float sx = X0 + 22, sw = W0 - 50, kStat = 40;
        for (size_t i = 0; i < stats.size(); ++i) {
            const float y = below + float(i) * kStat;
            ui.fill(v.x(sx), v.y(y + kStat - 1), v.s(sw), v.s(1), kLine);
            ui.text_face(FontFace::Body, v.s(20), v.x(sx), v.y(y + 28), stats[i].first, kDim);
            const bool first = i == 0;
            if (first) {
                Style st;
                st.em = v.s(26), st.color = kAmber;
                const float w = text_w(st, stats[i].second);
                label(ui, v.x(sx + sw) - w, v.y(y + 30), stats[i].second, st);
            } else {
                text_right(ui, FontFace::Body, v.s(20), v.x(sx + sw), v.y(y + 28), stats[i].second, kInk);
            }
        }
        below += kStat * float(stats.size()) + 20;
    }
    if (const std::string& on = items[size_t(pause_sel_)]; on == "Customise camera" || on.ends_with(" custom camera")) {
        ui.fill(v.x(X0), v.y(below - 18), v.s(W0), v.s(78), Color{18, 14, 15, 190});
        ui.text_face(FontFace::Body, v.s(18), v.x(X0 + 22), v.y(below + 12), "Build your own view from right here. The race waits,", kDim);
        ui.text_face(FontFace::Body, v.s(18), v.x(X0 + 22), v.y(below + 40), "and your camera is kept for next time.", kDim);
        below += 80;
    }
    draw_song(ui, true, v.y(below));
    if (replaying_) draw_sport_replay_bar(ui);
}

// --- the results panel ---------------------------------------------------------------------------------------------

bool RaceScreen::result_scrolls() const {
    if (!sport_menus() || !players_done() || replaying_ || finish_menu_shown_ || !field_ || (two_player_ && !split_race_)) return false;
    const race::ResultPanelView pv = result_panel_.view(finish_wait_);
    return pv.t >= pv.delay && pv.alpha >= 1 && field_->opponents() + (split_race_ ? 2 : 1) > kResultFits;
}

void RaceScreen::scroll_results(int rows) {
    if (!result_scrolls()) return;
    result_scroll_ += rows;
    result_panel_.keep_open(); // (it does not turn the page on someone reading)
}

void RaceScreen::draw_sport_results(App& app, Ui& ui) {
    g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
    float ex = 0;
    const View v = fit_view(ui, &ex);
    const race::ResultPanelView pv = result_panel_.view(finish_wait_);
    // GT3's panel opens `delay` after the finish (the race results' 5 s); the rows unroll one by one from then.
    const double t = pv.t - pv.delay;
    if (t < 0) return;
    const float a = std::clamp(float(t / 0.3), 0.0f, 1.0f) * pv.alpha;
    const bool points = pv.page != race::ResultPage::Results;
    const bool total = pv.page == race::ResultPage::TotalPoints;
    std::vector<ResultRow> rows = result_panel_rows(pv.page);
    ui.fill(0, 0, ui.width(), ui.height(), with_alpha(Color{0, 0, 0, 90}, a));
    const float X = v.w / 2 - 630, Wd = 1260;
    View hv = v;
    hv.ox = v.x(X - 48); // (the heading over the panel)
    // (below the rear-view mirror, which the HUD keeps at the top)
    heading(ui, hv, total ? "STANDINGS" : points ? "POINTS" : "RACE RESULTS", sport_summary(), a, kRed, Color{255, 225, 210}, 262);
    const float top = kResultTop, head = kResultHead, rh = kResultRow;
    const int n = int(rows.size());
    const int shown = std::min(n, kResultFits);
    if (pv.page != result_page_) result_page_ = pv.page, result_follow_ = true, result_scroll_ = 0;
    int first = 0;
    const int mine = int(std::find_if(rows.begin(), rows.end(), [](const ResultRow& r) { return r.player; }) - rows.begin());
    if (mine < n && mine >= shown) first = std::min(n - shown, mine - shown / 2);
    if (result_scroll_ && n > shown) {
        if (std::exchange(result_follow_, false)) result_top_ = first;
        result_top_ = std::clamp(result_top_ + result_scroll_, 0, n - shown);
    }
    result_scroll_ = 0;
    if (!result_follow_) first = result_top_ = std::clamp(result_top_, 0, n - shown);
    std::vector<int> at; // (the rows shown; player 2's in place of the nearest end's when it is not among them)
    for (int k = 0; k < shown; ++k) at.push_back(first + k);
    if (split_race_ && result_follow_ && shown > 1) {
        const int other = int(std::find_if(rows.begin(), rows.end(), [](const ResultRow& r) { return r.car == -2; }) - rows.begin());
        if (other < first) at.front() = other;
        else if (other < n && other >= first + shown) at.back() = other;
    }
    ui.fill(v.x(X), v.y(top), v.s(Wd), v.s(head + float(shown) * rh + 50), with_alpha(kGlass, a));
    auto cap = [&](float x, const char* s, bool right = false) {
        if (right) text_right(ui, FontFace::Wide, v.s(11), v.x(X + x), v.y(top + 29), s, with_alpha(kFaint, a));
        else ui.text_face(FontFace::Wide, v.s(11), v.x(X + x), v.y(top + 29), s, with_alpha(kFaint, a));
    };
    cap(16, "POS");
    cap(220, "CAR");
    if (!points) cap(880, "CLASS");
    cap(Wd - 24, points ? (total ? "TOTAL" : "THIS RACE") : "TIME", true);
    for (int k = 0; k < shown; ++k) {
        const int i = at[size_t(k)];
        const double rt = t - 0.3 - 0.12 * k; // (each row a little after the one above)
        if (rt < 0) break;
        const float ra = std::clamp(float(rt / 0.2), 0.0f, 1.0f) * a;
        ResultRow r = rows[size_t(i)];
        const bool second = split_race_ && r.car == -2;
        const Color bar = second ? kBlue : kRed;
        r.player = r.player || second;
        const float y = top + head + float(k) * rh, slide = (1 - ra) * 40;
        const float Y = v.y(y), x0 = v.x(X + slide);
        ui.fill(v.x(X), Y + v.s(rh - 1), v.s(Wd), v.s(1), with_alpha(kLine, ra));
        if (r.player)
            poly(ui.renderer(), {{x0 + v.s(4), Y + v.s(6)}, {x0 + v.s(Wd - 4), Y + v.s(3)}, {x0 + v.s(Wd - 8), Y + v.s(rh - 3)}, {x0 + v.s(8), Y + v.s(rh - 6)}},
                 with_alpha(bar, ra));
        Style ps;
        ps.em = v.s(42), ps.color = with_alpha(r.player ? Color{255, 255, 255} : kCream, ra);
        label(ui, x0 + v.s(16), Y + v.s(48), std::to_string(i + 1), ps);
        if (ra >= 1) draw_car_icon(app, r.car, SDL_FRect{x0 + v.s(84), Y + v.s(5), v.s(108), v.s(54)}, size_t(k), true);
        Style ns = ps;
        ns.em = v.s(28), ns.color = with_alpha(r.player ? Color{255, 255, 255} : kInk, ra);
        label(ui, x0 + v.s(220), Y + v.s(42), fit(FontFace::Heavy, v.s(28), sport_row_name(r), v.s(split_race_ && r.player ? 500 : 640)), ns);
        if (split_race_ && r.player)
            text_right(ui, FontFace::Wide, v.s(13), x0 + v.s(856), Y + v.s(37), second ? "PLAYER 2" : "PLAYER 1", with_alpha(Color{255, 255, 255}, ra));
        const std::string tm = text::game_text_to_utf8(r.time, hud_.fonts().jis());
        if (points) {
            // POINTS: "+10pts" this race; TOTAL POINT: the total.
            text_right(ui, FontFace::Heavy, v.s(26), x0 + v.s(Wd - 24), Y + v.s(42), tm, with_alpha(r.player ? Color{255, 255, 255} : kAmber, ra));
        } else {
            if (const std::string c = sport_class(r.car); !c.empty())
                chip(ui, v, x0 + v.s(880), Y + v.s(40), c, with_alpha(r.player ? Color{255, 255, 255} : kRed, ra),
                     with_alpha(r.player ? bar : Color{255, 255, 255}, ra), 16);
            const bool run = tm.empty() || tm.find('\'') == std::string::npos && tm.find('+') == std::string::npos;
            text_right(ui, run ? FontFace::Body : FontFace::Heavy, v.s(run ? 18 : 26), x0 + v.s(Wd - 24), Y + v.s(42),
                       tm.empty() ? "Running\xe2\x80\xa6" : tm, with_alpha(r.player ? Color{255, 255, 255} : run ? kDim : kInk, ra));
        }
    }
    const float fy = top + head + float(shown) * rh;
    std::string foot = points ? (total ? "THE CHAMPIONSHIP SO FAR" : "POINTS FOR THIS RACE, THEN THE STANDINGS") : "";
    if (!points) {
        const double best = track_ ? track_->best_lap_time() : 0;
        const double best2 = split_race_ ? field_lap2().best : 0;
        if (split_race_) {
            auto t = [&](double s) { return s > 0 ? text::game_text_to_utf8(race::menu_time_text(s), hud_.fonts().jis()) : std::string("--"); };
            foot = "PLAYER 1 BEST  " + t(best) + "     PLAYER 2 BEST  " + t(best2);
        } else if (best > 0) foot = "YOUR BEST LAP  " + text::game_text_to_utf8(race::menu_time_text(best), hud_.fonts().jis());
    }
    ui.text_face(FontFace::Wide, v.s(11), v.x(X + 24), v.y(fy + 32), foot, with_alpha(kDim, a));
    std::string keys = "{Cross} CONTINUE";
    if (n > shown) { // more cars than rows: where the list is, and a bar down its right edge
        keys = std::to_string(first + 1) + "\xe2\x80\x93" + std::to_string(first + shown) + " OF " + std::to_string(n) + "    {Up}{Down} SCROLL    " + keys;
        const float bh = float(shown) * rh, th = bh * float(shown) / float(n);
        ui.fill(v.x(X + Wd - 5), v.y(top + head), v.s(5), v.s(bh), with_alpha(Color{255, 255, 255, 26}, a));
        ui.fill(v.x(X + Wd - 5), v.y(top + head + (bh - th) * float(first) / float(n - shown)), v.s(5), v.s(th), with_alpha(kCream, a));
    }
    text_right(ui, FontFace::Wide, v.s(11), v.x(X + Wd - 24), v.y(fy + 32), keys, with_alpha(kDim, a));
}

// --- the replay --------------------------------------------------------------------------------------------------

void RaceScreen::draw_sport_replay_tag(Ui& ui, float alpha) {
    if (alpha <= 0) return;
    g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
    const View v = fit_view(ui);
    Style s;
    s.em = v.s(40), s.color = with_alpha(Color{255, 255, 255}, alpha), s.shadow = false;
    const float w = text_w(s, "REPLAY");
    const float x = v.x(44), y = v.y(44);
    poly(ui.renderer(), {{x + v.s(10), y}, {x + w + v.s(40), y - v.s(4)}, {x + w + v.s(30), y + v.s(52)}, {x, y + v.s(54)}}, with_alpha(kRed, alpha));
    label(ui, x + v.s(16), y + v.s(42), "REPLAY", s);
    std::string info;
    if (field_ && race_laps_ > 0) {
        const HudData d = hud_data(0);
        info = "LAP " + std::to_string(std::clamp(d.lap, 1, race_laps_)) + "/" + std::to_string(race_laps_);
    }
    info += (info.empty() ? "" : " \xc2\xb7 ") + upper(camera_.view_name());
    ui.text_face(FontFace::Wide, v.s(13), x + w + v.s(60) + v.s(1.5f), y + v.s(34) + v.s(1.5f), info, with_alpha(Color{0, 0, 0}, alpha));
    ui.text_face(FontFace::Wide, v.s(13), x + w + v.s(60), y + v.s(34), info, with_alpha(Color{255, 255, 255}, alpha));
}

void RaceScreen::draw_sport_replay_bar(Ui& ui) {
    const View v = fit_view(ui);
    const float x = v.x(44), w = v.x(v.w - 44) - x, y = ui.height() - v.s(84 + 70), h = v.s(70);
    ui.fill(x, y, w, h, kGlass);
    const u32 ticks = replay_.ticks(), at = std::min(player_.tick(), ticks);
    const float p = ticks ? float(at) / float(ticks) : 0;
    const float tx = x + v.s(90), tw = w - v.s(90) - v.s(200), ty = y + h / 2 - v.s(3);
    // Paused: two bars (at its end: a square).
    if (player_.done()) ui.fill(x + v.s(30), y + h / 2 - v.s(11), v.s(22), v.s(22), Color{255, 255, 255});
    else ui.fill(x + v.s(30), y + h / 2 - v.s(12), v.s(8), v.s(24), Color{255, 255, 255}), ui.fill(x + v.s(44), y + h / 2 - v.s(12), v.s(8), v.s(24), Color{255, 255, 255});
    ui.fill(tx, ty, tw, v.s(6), Color{255, 255, 255, 46});
    quad(ui.renderer(), tx, ty, tw * p, v.s(6), kRed, kAmber, kAmber, kRed);
    for (int k = 1; k < race_laps_ && race_laps_ <= 50; ++k) // (lap marks, evenly: the replay's laps)
        ui.fill(tx + tw * float(k) / float(race_laps_), ty - v.s(6), v.s(2), v.s(18), Color{255, 255, 255, 128});
    text_right(ui, FontFace::Heavy, v.s(24), x + w - v.s(26), y + v.s(45), clock_text(double(at) / 60.0), kAmber);
}

// The loading screen while the CPU drivers practise (the mockup approved 2026-12-20): the course and its still, the player's
// car and grid place, the steps of the load and the practice's progress. Drawn between practice laps (App::draw_interim);
// a load that is over within 0.4 s shows none.
std::unique_ptr<RaceField> RaceScreen::create_field_shown(App& app, const FieldConfig& cfg, std::string* err) {
    const u64 t0 = SDL_GetTicksNS();
    const bool loading = load_step_ != LoadStep::None; // (the race's own load: shown from its start)
    load_car_ = cfg.exact.player.car.label;
    load_p_ = {};
    if (loading) load_step_ = LoadStep::Practice;
    sim::exact::set_pace_progress([&](const sim::exact::PaceProgress& p) {
        pump_opponents_ahead();
        const u64 now = SDL_GetTicksNS();
        if (!loading && now - t0 < 400'000'000ull) return;
        const bool new_car = p.entry != load_p_.entry || p.done != load_p_.done;
        if (!new_car && now - load_drawn_ns_ < 33'000'000ull) return; // (about 30 frames a second)
        load_drawn_ns_ = now;
        if (new_car) {
            const std::string l = p.entry >= 0 ? race::building_car_label(p.entry) : std::string();
            load_name_ = !l.empty() ? car_display_name(l) : p.entry >= 0 ? "car " + std::to_string(p.entry + 1) : std::string();
        }
        load_p_ = p;
        app.draw_interim([&](Ui& ui) { render_practice(app, ui); });
    });
    struct Unhook {
        ~Unhook() { sim::exact::set_pace_progress(nullptr); }
    } unhook;
    std::unique_ptr<RaceField> f = RaceField::create(*track_, db_, cfg, err);
    if (!f) return f;
    // The opponents' models still being built (screen_race_setup.cpp).
    if (loading) load_step_ = LoadStep::Grid;
    while (pump_opponents_ahead()) {
        if (loading || SDL_GetTicksNS() - t0 >= 400'000'000ull) draw_load_screen(app);
        SDL_Delay(2);
    }
    return f;
}

bool RaceScreen::own_load_screen() const { return from_menu_ && !online_ && !replaying_ && launch_.request.page == "quickrace" && (custom_race() || split_race_ || day_); }

// The course and car are known (init): the screen is up before any of the load.
void RaceScreen::begin_load_screen(App& app) {
    if (!own_load_screen() || courses_.empty() || cars_.empty()) return;
    course_name_ = courses_[size_t(course_sel_)].name, course_label_for_dirt_ = courses_[size_t(course_sel_)].label;
    load_car_ = launch_.request.car;
    load_p_ = {}, load_name_.clear();
    load_step_ = LoadStep::Track, load_drawn_ns_ = 0;
    draw_load_screen(app);
}

void RaceScreen::draw_load_screen(App& app) {
    const u64 now = SDL_GetTicksNS();
    if (now - load_drawn_ns_ < 33'000'000ull) return;
    load_drawn_ns_ = now;
    app.draw_interim([&](Ui& ui) { render_practice(app, ui); });
}

void RaceScreen::load_shown(App& app, const std::function<void()>& work) {
    if (load_step_ == LoadStep::None) return work();
    render::DeferredUploads uploads;
    std::exception_ptr failed;
    std::atomic<bool> done{false};
    std::thread thread;
    try {
        thread = std::thread([&] {
            render::DeferredUploads::Scope scope(uploads);
            try {
                work();
            } catch (...) {
                failed = std::current_exception();
            }
            done = true;
        });
    } catch (const std::system_error&) { // (no thread to give)
        return work();
    }
    while (!done) {
        draw_load_screen(app);
        SDL_Delay(2);
    }
    thread.join();
    if (failed) std::rethrow_exception(failed);
    uploads.run();
}

// Dark, warmer at the top left.
void RaceScreen::draw_load_backdrop(Ui& ui) {
    const float W = ui.width(), H = ui.height();
    ui.fill(0, 0, W, H, Color{6, 4, 4, 255});
    quad(ui.renderer(), 0, 0, W, H, Color{48, 20, 12, 255}, Color{14, 8, 8, 255}, Color{6, 4, 4, 255}, Color{18, 9, 8, 255});
}

void RaceScreen::render_practice(App& app, Ui& ui) {
    SDL_Renderer* r = ui.renderer();
    float ex = 0, ey = 0;
    const View v = fit_view(ui, &ex, &ey);
    draw_load_backdrop(ui);
    const sim::exact::PaceProgress& p = load_p_;
    const std::string course = sport_course();
    std::string sub = replaying_ ? "Replay" : day_ ? "Track Day" : session_name().empty() ? "Race" : session_name();
    if (race_laps_ > 0) sub += " \xc2\xb7 " + std::to_string(race_laps_) + (race_laps_ == 1 ? " lap" : " laps");
    const int field = p.cars > 0 ? p.cars : race_opponents_.empty() ? 0 : int(race_opponents_.size()) + (split_race_ ? 2 : 1);
    if (field > 0) sub += " \xc2\xb7 " + std::to_string(field) + " cars";
    heading(ui, v, upper(course.empty() ? std::string("Loading") : course), sub, 1);
    const Color kGlass{18, 14, 15, 196};
    if (!load_art_) load_art_ = std::make_unique<PickerArt>();
    // the course's still
    {
        const float X = v.x(60), Y = v.y(300), w = v.s(840), ph = v.s(342);
        if (load_art_->course_still(app, course_label_for_dirt_, SDL_FRect{X, Y, w, ph}, true))
            load_art_->course_logo(app, course_label_for_dirt_, SDL_FRect{X + v.s(18), Y + ph - v.s(80), v.s(240), v.s(70)});
        else ui.fill(X, Y, w, ph, Color{0, 0, 0, 120});
        ui.fill(X, Y + ph, w, v.s(108), kGlass);
        const std::string nm = course.empty() ? course_label_for_dirt_ : course;
        Style ns;
        ns.em = v.s(36), ns.color = kCream;
        label(ui, X + w / 2 - text_w(ns, nm) / 2, Y + ph + v.s(52), nm, ns);
        if (p.grid >= 0 && p.cars > 0) {
            const int place = p.grid + 1;
            const int m100 = place % 100, m10 = place % 10;
            const char* th = m100 >= 11 && m100 <= 13 ? "TH" : m10 == 1 ? "ST" : m10 == 2 ? "ND" : m10 == 3 ? "RD" : "TH";
            const std::string g = "YOU START " + std::to_string(place) + th + " OF " + std::to_string(p.cars);
            const float gw = ui_font::width(FontFace::Wide, v.s(15), g);
            ui.text_face(FontFace::Wide, v.s(15), X + w / 2 - gw / 2, Y + ph + v.s(88), g, kDim);
        }
    }
    // the player's car
    if (!load_car_.empty()) {
        const float X = v.x(60), Y = v.y(780), w = v.s(840), h = v.s(165);
        ui.fill(X, Y, w, h, kGlass);
        poly(r, {{X + v.s(26), Y}, {X + v.s(170), Y}, {X + v.s(160), Y + v.s(28)}, {X + v.s(16), Y + v.s(28)}}, kRed);
        ui.text_face(FontFace::Wide, v.s(15), X + v.s(36), Y + v.s(20), "YOUR CAR", Color{255, 255, 255});
        Style cs;
        cs.em = v.s(40), cs.color = kCream;
        label(ui, X + v.s(30), Y + v.s(92), car_display_name(load_car_), cs);
        load_art_->car_icon(app, load_car_, SDL_FRect{X + w - v.s(260), Y + v.s(22), v.s(240), v.s(126)});
    }
    // the load's steps
    {
        const float X = v.x(960), Y = v.y(300), w = v.s(900), row = v.s(66);
        const char* steps[4] = {"Track", "Cars", "CPU drivers practising", replaying_ ? "To the replay" : day_ ? "To the track" : "To the grid"};
        const bool practised = p.done >= p.total && p.total > 0;
        const int cur = load_step_ == LoadStep::Track ? 0 : load_step_ == LoadStep::Cars ? 1
                        : load_step_ == LoadStep::Grid || practised ? 3 : 2;
        for (int i = 0; i < 4; ++i) {
            const float y = Y + row * float(i);
            ui.fill(X, y + row - 1, w, 1, kLine);
            const float cx = X + v.s(16), cy = y + row / 2;
            if (i < cur) ui.fill(cx - v.s(8), cy - v.s(8), v.s(16), v.s(16), Color{90, 210, 120});
            else if (i == cur) {
                ui.fill(cx - v.s(12), cy - v.s(12), v.s(24), v.s(24), Color{255, 86, 38, 60});
                ui.fill(cx - v.s(8), cy - v.s(8), v.s(16), v.s(16), kRed);
            } else ui.fill(cx - v.s(7), cy - v.s(7), v.s(14), v.s(14), Color{85, 85, 85});
            ui.text_face(FontFace::Body, v.s(27), X + v.s(50), cy + v.s(10), steps[i], i == cur ? kInk : kFaint);
        }
    }
    // the practice's progress
    if (p.total > 0) {
        const float X = v.x(960), Y = v.y(600), w = v.s(900);
        Style ps;
        ps.em = v.s(45), ps.color = kInk;
        label(ui, X, Y + v.s(40), "Practice", ps);
        Style cs = ps;
        cs.color = kAmber;
        const std::string cnt = std::to_string(std::min(p.done + (p.entry >= 0 ? 1 : 0), p.total)) + " / " + std::to_string(p.total);
        label(ui, X + w - text_w(cs, cnt), Y + v.s(40), cnt, cs);
        const float by = Y + v.s(66), bh = v.s(21), sk = bh * 0.36f;
        const float frac = std::clamp((float(p.done) + (p.entry >= 0 ? std::min(float(p.lap), 8.0f) / 9.0f : 0.0f)) / float(p.total), 0.0f, 1.0f);
        poly(r, {{X + sk, by}, {X + w + sk, by}, {X + w, by + bh}, {X, by + bh}}, Color{255, 255, 255, 20});
        if (frac > 0) {
            const float fw = w * frac;
            quad(r, X + sk, by, fw, bh, kRedDeep, kRedHi, kRedHi, kRedDeep);
            poly(r, {{X, by + bh}, {X + sk, by}, {X + sk, by + bh}}, kRedDeep); // (the slanted start)
        }
        if (p.entry >= 0 && !load_name_.empty()) {
            const std::string what = "Learning the track: ";
            const float ww = ui_font::width(FontFace::Body, v.s(25), what);
            ui.text_face(FontFace::Body, v.s(25), X, by + bh + v.s(42), what, kDim);
            std::string car = load_name_;
            if (p.lap > 0) car += " \xc2\xb7 lap " + std::to_string(p.lap);
            ui.text_face(FontFace::Body, v.s(25), X + ww, by + bh + v.s(42), car, kInk);
        }
    }
    ui.text_face(FontFace::Body, v.s(22), v.x(60), v.y(1040 + ey),
                 "Each CPU driver runs practice laps alone first, to learn its car's limits on this track.", kFaint);
}

} // namespace gt3r::race_screen
