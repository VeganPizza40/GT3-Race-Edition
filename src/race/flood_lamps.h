#pragma once

// Ours: the floodlight towers of Gran Turismo 4's Motegi and La Sarthe, lit when the time of day is night
// (race/time_of_day.h). Neither course file lists its lamps: the places are measured from the towers' models.

#include "race/lamp_glows.h"
#include "render/view3d.h"

#include <string>
#include <vector>

namespace gt3r::race {

// The course's floodlights at full strength; empty: it has none.
std::vector<render::DrawOptions::Flood> flood_lamps(const std::string& course);
// Those that light a view from `eye`, at most DrawOptions::kMaxFloods: the nearest, each faded out before a nearer
// one takes its place. `strength`: 0 by day, 1 at night.
std::vector<render::DrawOptions::Flood> near_floods(const std::vector<render::DrawOptions::Flood>& all,
                                                    const render::Vec3& eye, float strength);
// Their glows.
std::vector<Lamp> flood_glows(const std::vector<render::DrawOptions::Flood>& all);
LampType flood_glow_type();

} // namespace gt3r::race
