#pragma once

// Pieces of the pages in Gran Turismo 3: Sport's look (sport_look.h) that several of them draw: the backdrop, tabs, tags,
// slanted buttons, dialogs and the prompts' line. Everything is placed in the 1920x1080 design space; the rectangles that
// come back are in window units (hits).

#include "app/app.h"
#include "app/sport_look.h"

#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gt3r::sport {

inline constexpr Color kPanelGlass{18, 14, 15, 196};

inline UiRect window_rect(const View& v, const UiRect& d) { return {v.x(d.x), v.y(d.y), v.s(d.w), v.s(d.h)}; }

inline std::string capitals(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::toupper(u8(c)));
    return out;
}

// Behind a page: the home scene with the top bar's `tab` lit, or a dark backdrop of its own.
inline void page_back(App& app, Ui& ui, const View& v, double dt, int tab) {
    if (!draw_backdrop(app, ui, dt, tab))
        quad(ui.renderer(), 0, 0, ui.width(), ui.height(), Color{34, 22, 20}, Color{22, 18, 20}, Color{10, 8, 9}, Color{16, 10, 9});
    ui.fill(0, v.y(100), ui.width(), ui.height() - v.y(100), Color{0, 0, 0, 60});
}

inline void glass(Ui& ui, const View& v, const UiRect& d, Color c = kPanelGlass) { ui.fill(v.x(d.x), v.y(d.y), v.s(d.w), v.s(d.h), c); }

// Text in `face` at `em` (design units), smaller when wider than `room` (0: any width); returns its width (design units).
inline float body(Ui& ui, const View& v, FontFace face, float em, float x, float baseline, std::string_view s, Color c, float room = 0) {
    float e = v.s(em);
    float w = ui_font::width(face, e, s);
    if (room > 0 && w > v.s(room)) e *= v.s(room) / w, w = v.s(room);
    ui.text_face(face, e, v.x(x), v.y(baseline), s, c);
    return w / v.k;
}
inline void text_right(Ui& ui, const View& v, FontFace face, float em, float right, float baseline, std::string_view s, Color c, float room = 0) {
    float w = ui_font::width(face, v.s(em), s) / v.k;
    if (room > 0) w = std::min(w, room);
    body(ui, v, face, em, right - w, baseline, s, c, room);
}
// The same in GT3's slanted type with its shadow.
inline float title(Ui& ui, const View& v, float em, float x, float baseline, std::string_view s, Color c, float room = 0) {
    Style st;
    st.em = v.s(em), st.color = c;
    float w = text_w(st, s);
    if (room > 0 && w > v.s(room)) st.em *= v.s(room) / w, w = v.s(room);
    label(ui, v.x(x), v.y(baseline), s, st);
    return w / v.k;
}
inline float title_w(const View& v, float em, std::string_view s) {
    Style st;
    st.em = v.s(em);
    return text_w(st, s) / v.k;
}

// A row of tab names at (48, baseline), the lit one underlined; adds each to `hits` as `id` with its index.
inline void tabs(Ui& ui, const View& v, float baseline, const std::vector<std::string>& names, int lit, HitList& hits, int id) {
    float x = 48;
    for (size_t i = 0; i < names.size(); ++i) {
        const bool on = int(i) == lit;
        const float w = title(ui, v, 27, x, baseline, names[i], on ? Color{255, 255, 255} : kDisc);
        if (on)
            poly(ui.renderer(), {{v.x(x - 2), v.y(baseline + 12)}, {v.x(x + w + 10), v.y(baseline + 12)}, {v.x(x + w + 7), v.y(baseline + 17)}, {v.x(x - 5), v.y(baseline + 17)}}, kRed);
        hits.add(window_rect(v, {x - 14, baseline - 32, w + 28, 52}), id, int(i));
        x += w + 56;
    }
}

// A slanted tag; returns its width (design units).
inline float tag(Ui& ui, const View& v, float x, float y, std::string_view s, Color bg) {
    const float w = title_w(v, 21, s) + 32;
    poly(ui.renderer(), {{v.x(x + 8), v.y(y)}, {v.x(x + w + 8), v.y(y)}, {v.x(x + w), v.y(y + 32)}, {v.x(x), v.y(y + 32)}}, bg);
    title(ui, v, 21, x + 18, y + 23, s, Color{255, 255, 255});
    return w + 8;
}

// A slanted button: the page's main one red, the others dark; `lit` (focus, pointer) brighter.
inline void button(Ui& ui, const View& v, const UiRect& d, std::string_view s, bool main, bool lit) {
    const Color top = main ? (lit ? Color{255, 120, 72} : kRedHi) : lit ? Color{86, 74, 74} : Color{50, 44, 45};
    const Color low = main ? (lit ? kRedHi : kRed) : lit ? Color{66, 56, 56} : Color{38, 33, 34};
    const SDL_FPoint p[4] = {{v.x(d.x + d.w * 0.035f), v.y(d.y + d.h * 0.07f)}, {v.x(d.x + d.w), v.y(d.y)},
                             {v.x(d.x + d.w * 0.965f), v.y(d.y + d.h)}, {v.x(d.x), v.y(d.y + d.h)}};
    const Color c[4] = {top, top, low, low};
    fan(ui.renderer(), p, 4, c);
    const float em = std::min(32.0f, d.h * 0.46f), w = std::min(title_w(v, em, s), d.w - 40);
    title(ui, v, em, d.x + (d.w - w) / 2, d.y + d.h / 2 + em * 0.36f, s, main || lit ? Color{255, 255, 255} : Color{214, 210, 206}, d.w - 40);
}

// An on / off switch, 62 x 28.
inline void toggle(Ui& ui, const View& v, float x, float cy, bool on, bool on_red) {
    const Color back = on ? (on_red ? kRedDeep : kRed) : Color{74, 67, 67};
    ui.fill_round(v.x(x), v.y(cy - 14), v.s(62), v.s(28), v.s(14), back);
    ui.fill_circle(v.x(on ? x + 48 : x + 14), v.y(cy), v.s(11), on ? Color{255, 255, 255} : kDim);
}

// `s` split at its spaces into lines at most `w` (design units) wide.
inline std::vector<std::string> wrap(const View& v, FontFace face, float em, const std::string& s, float w) {
    std::vector<std::string> out;
    std::string line, word;
    auto flush = [&] {
        if (word.empty()) return;
        const std::string both = line.empty() ? word : line + " " + word;
        if (!line.empty() && ui_font::width(face, v.s(em), both) > v.s(w)) out.push_back(line), line = word;
        else line = both;
        word.clear();
    };
    for (char c : s)
        if (c == ' ' || c == '\n') flush();
        else word += c;
    flush();
    if (!line.empty()) out.push_back(line);
    return out;
}

// A dialog over the dimmed page, `extra` design units of room under its lines; returns its box (design units).
inline UiRect dialog(Ui& ui, const View& v, std::string_view head, const std::vector<std::string>& lines, float extra) {
    ui.fill(0, 0, ui.width(), ui.height(), Color{6, 4, 4, 190});
    const float W = 1000;
    std::vector<std::string> all;
    for (const std::string& l : lines)
        for (std::string& k : wrap(v, FontFace::Body, 24, l, W - 120)) all.push_back(std::move(k));
    const float H = 170 + float(all.size()) * 36 + extra, X = std::floor((v.w - W) / 2), Y = std::floor((v.h - H) / 2);
    ui.fill(v.x(X - 2), v.y(Y - 2), v.s(W + 4), v.s(H + 4), Color{255, 255, 255, 20});
    ui.fill(v.x(X), v.y(Y), v.s(W), v.s(H), Color{18, 14, 15, 246});
    const float tw = title(ui, v, 46, X + 60, Y + 88, head, kCream, W - 120);
    ui.fill(v.x(X + 58), v.y(Y + 103), v.s(std::min(tw * 0.6f, 400.0f)), v.s(5), kRed);
    float y = Y + 156;
    for (const std::string& l : all) body(ui, v, FontFace::Body, 24, X + 60, y, l, kInk), y += 36;
    return {X, Y, W, H};
}

// The prompts' line at the page's bottom.
inline void prompts(Ui& ui, const View& v, float ey, std::string_view s) {
    ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + ey), s, Color{214, 210, 206});
}

} // namespace gt3r::sport
