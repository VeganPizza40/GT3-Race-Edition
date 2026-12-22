// The starting places of our own bigger fields; see full_grid.h.

#include "race/full_grid.h"

namespace gt3r::race {

namespace {
struct Course {
    std::string_view label;
    FullGrid at;
};
constexpr Course kCourses[] = {
#include "race/full_grid.inc"
};
} // namespace

const FullGrid* full_grid(std::string_view course) {
    for (const Course& c : kCourses)
        if (c.label == course) return &c.at;
    return nullptr;
}

} // namespace gt3r::race
