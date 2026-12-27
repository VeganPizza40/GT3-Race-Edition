#pragma once

// Race Edition's own logo (approved 2026-12-27, "A"): RACE in the menu's heavy type, cut by its red blade, with EDITION
// under it. Drawn here from the font compiled into the game: nothing comes from a disc.
//
// Units: the type is 300 high per em; a letter's origin is at x = letter_x, its baseline at y = kBaseline.

#include "app/sport_look.h"

#include <array>

namespace gt3r::race_logo {

inline constexpr float kBaseline = 250;
inline constexpr float kLeft = -60, kHeight = 345; // the whole mark's box: x from kLeft, y from 0
inline constexpr float kGap = 7, kShift = 13;      // the cut halves apart: the upper up and right, the lower down and left

// A part as a picture, white, to be coloured where it is drawn.
struct Part {
    sport::SizedTexture tex;
    float x = 0, y = 0, w = 0, h = 0; // where it goes
};
struct Logo {
    float width = 0; // RACE's advance width
    std::array<Part, 4> letters;
    Part upper, lower;       // RACE, cut along the blade
    Part whole;              // all of it, coloured (the menu's corner)
    std::array<float, 4> letter_x{};
    bool ok = false;
    float box_width() const { return width + 130; }
};
// Fills `logo` (once; some milliseconds).
void make(Logo& logo);

struct Blade {
    std::vector<SDL_FPoint> pale, red;
};
Blade blade(float width, float cut); // `cut` 0..1 across

} // namespace gt3r::race_logo
