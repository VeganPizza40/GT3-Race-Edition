#include "app/text_keyboard.h"

#include "app/sport_look.h"

#include "app/app.h"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string_view>

namespace gt3r {

namespace {

// The character rows (letters lower case; Shift shows them in upper case).
const char* const kCharRows[] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm.:_"};

// As the page's own typing: printable ASCII, up to kMaxLength characters.
void add(std::string& text, std::string_view s) {
    for (char c : s)
        if (text.size() < TextKeyboard::kMaxLength && u8(c) >= 32 && u8(c) < 127) text += c;
}

} // namespace

void TextKeyboard::open(std::string title, std::string done, bool upper, Layout layout) {
    open_ = true, upper_ = upper;
    title_ = std::move(title);
    done_ = std::move(done);
    if (layout != layout_) caps_.clear(), layout_ = layout;
    auto cap = [&](Key key, char c, int row, float x, float w) {
        Cap k;
        k.key = key, k.c = c, k.row = row, k.x = x, k.w = w;
        caps_.push_back(k);
    };
    if (caps_.empty() && layout_ == Layout::Number) {
        // A keypad: 1 2 3 / 4 5 6 / 7 8 9 / Delete 0 Paste / Cancel Done, three columns wide.
        for (int d = 1; d <= 9; ++d) cap(kChar, char('0' + d), (d - 1) / 3, float((d - 1) % 3), 1);
        cap(kDelete, 0, 3, 0, 1);
        cap(kChar, '0', 3, 1, 1);
        cap(kPaste, 0, 3, 2, 1);
        cap(kCancel, 0, 4, 0, 1);
        cap(kDone, 0, 4, 1, 2);
        rows_ = 5, cols_ = 3;
    }
    if (caps_.empty()) {
        rows_ = 6, cols_ = 10;
        for (int row = 0; row < 4; ++row)
            for (int i = 0; kCharRows[row][i]; ++i) cap(kChar, kCharRows[row][i], row, float(i), 1);
        // Ten columns wide, as the character rows.
        cap(kShift, 0, 4, 0, 2);
        cap(kChar, '[', 4, 2, 1);
        cap(kChar, ']', 4, 3, 1);
        cap(kSpace, 0, 4, 4, 3);
        cap(kDelete, 0, 4, 7, 3);
        cap(kPaste, 0, 5, 0, 3);
        cap(kCancel, 0, 5, 3, 3);
        cap(kDone, 0, 5, 6, 4);
    }
    focus_ = int(caps_.size()) - 1; // the finishing key: a remembered text is one press away
}

TextKeyboard::Result TextKeyboard::press(int i, std::string& text) {
    const Cap& k = caps_[size_t(i)];
    switch (k.key) {
    case kChar: {
        const char c = upper_ ? char(std::toupper(u8(k.c))) : k.c;
        add(text, std::string_view(&c, 1));
        break;
    }
    case kShift: upper_ = !upper_; break;
    case kSpace: add(text, " "); break;
    case kDelete:
        if (!text.empty()) text.pop_back();
        break;
    case kPaste:
        if (char* clip = SDL_GetClipboardText()) {
            add(text, clip);
            SDL_free(clip);
        }
        break;
    case kCancel: return finish(Result::Cancel);
    case kDone: return finish(Result::Done);
    }
    return Result::None;
}

bool TextKeyboard::clickable(float x, float y) const {
    if (!open_) return false;
    for (const Cap& k : caps_)
        if (k.r.contains(x, y)) return true;
    return false;
}

int TextKeyboard::nearest(int row, float x) const {
    int best = 0;
    float best_d = 1e9f;
    for (size_t i = 0; i < caps_.size(); ++i) {
        if (caps_[i].row != row) continue;
        const float d = std::fabs(caps_[i].x + caps_[i].w / 2 - x);
        if (d < best_d) best = int(i), best_d = d;
    }
    return best;
}

TextKeyboard::Result TextKeyboard::update(const MenuInput& m, const std::vector<PointerInput::Action>& pointer,
                                          std::string& text) {
    if (!open_) return Result::None;
    using K = PointerInput::Action::Kind;
    for (const PointerInput::Action& a : pointer) {
        if (a.kind == K::Back) return finish(Result::Cancel);
        if (a.kind != K::Hover && a.kind != K::Click) continue;
        for (size_t i = 0; i < caps_.size(); ++i) {
            if (!caps_[i].r.contains(a.x, a.y)) continue;
            focus_ = int(i);
            if (a.kind == K::Click)
                if (Result r = press(int(i), text); r != Result::None) return r;
            break;
        }
    }
    // Up/Down to the nearest key of the next row, Left/Right along the row; both wrap around.
    const Cap& f = caps_[size_t(focus_)];
    if (int v = m.vertical()) {
        focus_ = nearest((f.row + v + rows_) % rows_, f.x + f.w / 2);
    } else if (int h = m.horizontal()) {
        std::vector<int> row;
        for (size_t i = 0; i < caps_.size(); ++i)
            if (caps_[i].row == f.row) row.push_back(int(i));
        const int at = int(std::find(row.begin(), row.end(), focus_) - row.begin());
        focus_ = row[size_t((at + h + int(row.size())) % int(row.size()))];
    }
    if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) return finish(Result::Cancel);
    if (m.pressed(PadButton::Start)) return finish(Result::Done);
    if (m.pressed(PadButton::Square) && !text.empty()) text.pop_back();
    if (m.pressed(PadButton::Cross)) return press(focus_, text);
    return Result::None;
}

void TextKeyboard::draw(Ui& ui, const std::string& text) {
    if (!open_) return;
    const bool touch = ui.touch();
    const float gap = 4, kh = touch ? 30 : 22;
    const float most = layout_ == Layout::Number ? (touch ? 80.0f : 64.0f) : (touch ? 54.0f : 40.0f); // (a keypad's keys bigger)
    const float kw = std::min(most, std::floor((ui.width() - 40 - float(cols_ - 1) * gap) / float(cols_)));
    const float gw = std::max(float(cols_) * kw + float(cols_ - 1) * gap, 200.0f), w = gw + 24;
    const float h = 52 + float(rows_) * kh + float(rows_ - 1) * gap + 12;
    const float x = std::floor((ui.width() - w) / 2), y = std::floor((ui.height() - 16 - h) / 2); // above the footer
    ui.fill(0, 0, ui.width(), ui.height(), Color{0, 0, 0, 120});
    ui.fill_round(x, y, w, h, 6, colors::kPanel);
    ui.frame_round(x, y, w, h, 6, 1, colors::kAccent);
    ui.text(x + 12, y + 10, title_, colors::kAccent);
    // The text, its end in view.
    const UiRect box{x + 12, y + 24, gw, 22};
    ui.fill_round(box.x, box.y, box.w, box.h, 4, colors::kBackground);
    ui.frame_round(box.x, box.y, box.w, box.h, 4, 1, colors::kAccent);
    std::string shown = text + "_";
    for (size_t from = 0; Ui::text_width(shown) > box.w - 16 && from < text.size();)
        shown = "..." + text.substr(++from) + "_";
    ui.text(box.x + 8, std::floor(box.y + (box.h - Ui::kChar) / 2), shown, colors::kText);
    const float gx = box.x + std::floor((gw - (float(cols_) * kw + float(cols_ - 1) * gap)) / 2), gy = box.bottom() + 8;
    for (size_t i = 0; i < caps_.size(); ++i) {
        Cap& k = caps_[i];
        k.r = {gx + k.x * (kw + gap), gy + float(k.row) * (kh + gap), k.w * kw + (k.w - 1) * gap, kh};
        std::string label;
        switch (k.key) {
        case kChar: label = std::string(1, upper_ ? char(std::toupper(u8(k.c))) : k.c); break;
        case kShift: label = "Shift"; break;
        case kSpace: label = "Space"; break;
        case kDelete: label = "Delete"; break;
        case kPaste: label = "Paste"; break;
        case kCancel: label = "Cancel"; break;
        case kDone: label = done_; break;
        }
        ui.button(k.r, label, int(i) == focus_, k.key == kShift && upper_, k.key == kDone);
    }
    ui.footer(std::string(layout_ == Layout::Number ? "{Cross}: type a digit" : "{Cross}: type") + "   {Square}: delete   {Start}: " + done_ +
              "   {Triangle}: cancel");
}

void TextKeyboard::draw_sport(Ui& ui, std::string_view title, std::string_view sub, const std::string& text,
                              std::string_view done) {
    using namespace sport;
    g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
    const View v = fit_view(ui);
    SDL_Renderer* r = ui.renderer();
    ui.fill(0, 0, ui.width(), ui.height(), Color{6, 4, 4, 190}); // (the page dimmed behind)
    const bool keys = open_ && !caps_.empty();
    const float kh = 58, gap = 8, kw = layout_ == Layout::Number ? 120.0f : 84.0f;
    const float grid_w = keys ? float(cols_) * kw + float(cols_ - 1) * gap : 0;
    const float W = std::max(1050.0f, grid_w + 120), H = keys ? 316 + float(rows_) * (kh + gap) + 76 : 420;
    const float X = std::floor((v.w - W) / 2), Y = std::floor((v.h - H) / 2);
    ui.fill(v.x(X - 2), v.y(Y - 2), v.s(W + 4), v.s(H + 4), Color{255, 255, 255, 20});
    ui.fill(v.x(X), v.y(Y), v.s(W), v.s(H), Color{18, 14, 15, 242});
    // The title, its red slash under it, the line saying what it names.
    Style ts;
    ts.em = v.s(54), ts.color = kCream;
    label(ui, v.x(X + 60), v.y(Y + 92), title, ts);
    const float tw = std::min(text_w(ts, title), v.s(W - 140));
    auto skew = [&](float x, float y, float w, float h, Color c) { // a slanted bar (design units)
        const float s = h * 0.36f;
        poly(r, {{v.x(x + s), v.y(y)}, {v.x(x + w + s), v.y(y)}, {v.x(x + w - s), v.y(y + h)}, {v.x(x - s), v.y(y + h)}}, c);
    };
    skew(X + 52, Y + 106, tw / v.k * 0.6f, 6, kRed);
    if (!sub.empty()) ui.text_face(FontFace::Body, v.s(21), v.x(X + 60), v.y(Y + 146), sub, kDim);
    // The text, its end in view, a caret after it.
    const float fx = X + 60, fy = Y + 170, fw = W - 120, fh = 86;
    ui.fill(v.x(fx), v.y(fy), v.s(fw), v.s(fh), Color{255, 255, 255, 13});
    ui.fill(v.x(fx), v.y(fy + fh - 4), v.s(fw), v.s(4), kRed);
    Style xs;
    xs.em = v.s(42), xs.color = kInk;
    std::string shown = text;
    for (size_t from = 0; text_w(xs, shown) > v.s(fw - 70) && from < text.size();) shown = "..." + text.substr(++from);
    label(ui, v.x(fx + 24), v.y(fy + 58), shown, xs);
    if ((SDL_GetTicks() / 500) % 2 == 0) ui.fill(v.x(fx + 30) + text_w(xs, shown), v.y(fy + 18), v.s(4), v.s(48), kAmber);
    char count[24];
    std::snprintf(count, sizeof count, "%zu / %zu", text.size(), kMaxLength);
    const float cw = ui_font::width(FontFace::Wide, v.s(15), count);
    ui.text_face(FontFace::Wide, v.s(15), v.x(fx + fw) - cw, v.y(fy + fh + 30), count, kFaint);
    float by = fy + fh + 60;
    if (keys) { // the keys, as slanted tiles; the focus red
        const float gx = X + std::floor((W - grid_w) / 2);
        for (size_t i = 0; i < caps_.size(); ++i) {
            Cap& k = caps_[i];
            const float x = gx + k.x * (kw + gap), y = by + float(k.row) * (kh + gap), w = k.w * kw + (k.w - 1) * gap;
            k.r = {v.x(x), v.y(y), v.s(w), v.s(kh)};
            const bool on = int(i) == focus_;
            const bool lit = (k.key == kShift && upper_) || k.key == kDone;
            skew(x, y, w, kh, on ? kRed : lit ? Color{138, 32, 6, 220} : Color{255, 255, 255, 18});
            std::string s;
            switch (k.key) {
            case kChar: s = std::string(1, upper_ ? char(std::toupper(u8(k.c))) : k.c); break;
            case kShift: s = "Shift"; break;
            case kSpace: s = "Space"; break;
            case kDelete: s = "Delete"; break;
            case kPaste: s = "Paste"; break;
            case kCancel: s = "Cancel"; break;
            case kDone: s = done_; break;
            }
            Style ks;
            ks.em = v.s(k.key == kChar ? 28 : 22), ks.color = on ? Color{255, 255, 255} : kInk, ks.shadow = false;
            label(ui, v.x(x + w / 2) - text_w(ks, s) / 2, v.y(y + kh / 2 + 10), s, ks);
        }
        done_r_ = cancel_r_ = {};
        ui.text_face(FontFace::Wide, v.s(16), v.x(X + 60), v.y(Y + H - 26),
                     std::string(layout_ == Layout::Number ? "{Cross} Type a digit" : "{Cross} Type") + "    {Square} Delete    {Start} " +
                         std::string(done) + "    {Triangle} Cancel",
                     Color{214, 210, 206});
        return;
    }
    // A real keyboard types: the buttons to finish or cancel with a click.
    by = Y + H - 104;
    const float bw = 200, bh = 64, bx = X + W - 60 - bw * 2 - 30;
    skew(bx, by, bw, bh, kRed);
    Style bs;
    bs.em = v.s(32), bs.color = Color{255, 255, 255};
    const std::string dn = [&] { std::string s(done); for (char& c : s) c = char(std::toupper(u8(c))); return s; }();
    label(ui, v.x(bx + bw / 2) - text_w(bs, dn) / 2, v.y(by + 44), dn, bs);
    const float cx = bx + bw + 30;
    skew(cx, by, bw, bh, Color{255, 255, 255, 30});
    skew(cx + 3, by + 3, bw - 6, bh - 6, Color{18, 14, 15, 255});
    bs.color = kDim;
    label(ui, v.x(cx + bw / 2) - text_w(bs, "CANCEL") / 2, v.y(by + 44), "CANCEL", bs);
    done_r_ = {v.x(bx), v.y(by), v.s(bw), v.s(bh)}, cancel_r_ = {v.x(cx), v.y(by), v.s(bw), v.s(bh)};
    ui.text_face(FontFace::Wide, v.s(16), v.x(X + 60), v.y(Y + H - 26), "Enter " + std::string(done) + "    Esc Cancel",
                 Color{214, 210, 206});
}

TextKeyboard::Result TextKeyboard::button_at(float x, float y) const {
    auto in = [&](const UiRect& r) { return r.w > 0 && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; };
    return in(done_r_) ? Result::Done : in(cancel_r_) ? Result::Cancel : Result::None;
}

TextKeyboard::Result text_field_event(const SDL_Event& e, std::string& s, bool pad_typing) {
    using R = TextKeyboard::Result;
    if (e.type == SDL_EVENT_TEXT_INPUT) {
        for (const char* c = e.text.text; *c; ++c)
            if (s.size() < TextKeyboard::kMaxLength && u8(*c) >= 32 && u8(*c) < 127) s += *c;
    } else if (e.type == SDL_EVENT_KEY_DOWN) {
        if (e.key.key == SDLK_BACKSPACE && !s.empty()) s.pop_back();
        else if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) return R::Done;
        else if (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK) return R::Cancel;
    } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && pad_typing) {
        static const std::string kChars = "0123456789.:abcdefghijklmnopqrstuvwxyz-_[]";
        auto cycle = [&](int d) {
            if (s.empty()) s += '0';
            size_t i = kChars.find(char(std::tolower(u8(s.back()))));
            i = i == std::string::npos ? 0 : (i + kChars.size() + size_t(d)) % kChars.size();
            s.back() = kChars[i];
        };
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: cycle(1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: cycle(-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: if (s.size() < TextKeyboard::kMaxLength) s += s.empty() ? '0' : s.back(); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: if (!s.empty()) s.pop_back(); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_START: return R::Done;
        case SDL_GAMEPAD_BUTTON_EAST: return R::Cancel;
        default: break;
        }
    }
    return R::None;
}

bool use_game_keyboard(App& app, bool via_pad) {
#if GT3R_XR
    if (app.xr()) return true;
#endif
    return via_pad || app.touch_ui();
}

void start_text_input(SDL_Window* window, bool game_keyboard, SDL_PropertiesID props) {
    if (!window) return;
    // SDL reads the hint as text input starts: "0" leaves the screen keyboard closed.
    if (game_keyboard) SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    else SDL_ResetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD);
    SDL_StartTextInputWithProperties(window, props);
}

void stop_text_input(SDL_Window* window) {
    if (window) SDL_StopTextInput(window);
}

} // namespace gt3r
