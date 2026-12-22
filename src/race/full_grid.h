#pragma once
// Ours: the 32 starting places of our own bigger fields (FieldConfig::made_grid) on every course: two columns down the road
// behind the course's first place, in its painted boxes where it has them, each checked to be whole on the road (tools/full_grid).
// GT3's own races read the course's grid table.

#include <array>
#include <string_view>

namespace gt3r::race {

struct GridPlace {
    float x, y, z, yaw; // the road file's coordinates: the car's nose, facing yaw
};
using FullGrid = std::array<GridPlace, 32>;

// The course's places by its label; null for a course without them (a mod's: its grid made along its main line).
const FullGrid* full_grid(std::string_view course);

} // namespace gt3r::race
