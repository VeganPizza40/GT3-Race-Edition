#pragma once

// "SUPPORTED BY" and GT Mod Manager's name, on the Mod Shop's pages and its card on the home menu.

#include "app/gtmm_logo.h"
#include "app/sport_widgets.h"

namespace gt3r::sport {

class SupportedBy {
public:
    static constexpr float kH = 54;
    // Its top left at x, y, or with `right` its top right (design units).
    void draw(Ui& ui, const View& v, float x, float y, bool right = false, float alpha = 1) {
        using namespace gtmm_logo;
        constexpr float gw = kGtW / 3.0f, gh = kGtH / 3.0f, nw = kNameW / 3.0f, nh = kNameH / 3.0f;
        constexpr float plate = 3 + 20 + gw + 14 + nw + 20;
        const float label = ui_font::width(FontFace::Wide, v.s(14), "SUPPORTED BY") / v.k;
        if (right) x -= label + 20 + plate;
        auto a = [&](Color c) { return c.a = u8(float(c.a) * alpha), c; };
        body(ui, v, FontFace::Wide, 14, x, y + kH / 2 + 5, "SUPPORTED BY", a(kDim));
        x += label + 20;
        ui.fill(v.x(x), v.y(y), v.s(plate), v.s(kH), a({20, 22, 31}));
        ui.fill(v.x(x), v.y(y), v.s(3), v.s(kH), a({66, 133, 255}));
        mark(ui, v, gt_, kGt, kGtW, kGtH, {x + 23, y + (kH - gh) / 2, gw, gh}, {91, 147, 255}, alpha);
        mark(ui, v, name_, kName, kNameW, kNameH, {x + 23 + gw + 14, y + (kH - nh) / 2, nw, nh}, {237, 240, 247}, alpha);
    }

private:
    static void mark(Ui& ui, const View& v, SizedTexture& t, const u8* cover, int w, int h, const UiRect& d, Color c, float alpha) {
        if (t.rgba.empty()) {
            t.w = w, t.h = h, t.rgba.resize(size_t(w) * size_t(h) * 4);
            for (size_t i = 0; i < size_t(w) * size_t(h); ++i)
                t.rgba[i * 4] = c.r, t.rgba[i * 4 + 1] = c.g, t.rgba[i * 4 + 2] = c.b, t.rgba[i * 4 + 3] = cover[i];
        }
        const SDL_FRect dst{v.x(d.x), v.y(d.y), v.s(d.w), v.s(d.h)};
        const float px = ui_font::pixels_per_unit(ui.renderer());
        if (SDL_Texture* s = t.at(ui.renderer(), dst.w * px, dst.h * px)) {
            SDL_SetTextureBlendMode(s, SDL_BLENDMODE_BLEND);
            SDL_SetTextureAlphaModFloat(s, alpha);
            SDL_RenderTexture(ui.renderer(), s, nullptr, &dst);
        }
    }
    SizedTexture gt_, name_;
};

} // namespace gt3r::sport
