#pragma once

// Race Edition: the opponents of a race against chosen classes and mods (Quick race's Opponents' cars: Custom): the
// lineup's places shared between the groups, each filled with the group's own cars.

#include "base/bytes.h"

#include <string>
#include <vector>

namespace gt3r::game {

// What a race against chosen groups is set to.
struct OpponentMix {
    std::vector<std::string> groups; // group keys (race_classes.h: a class's or a mod's), with those not there now
    bool even = false;               // the places shared evenly, else by the groups' numbers of cars
    u32 seed = 0;                    // Shuffle's
};

struct MixedCar {
    int group = 0; // index into the groups
    int car = 0;
};

// The group of each of `places` places. By number of cars: every group one place (the bigger first), then in proportion to
// its cars, so the first n places are shared the same way for any n; `even`: in turn. Groups of no cars get none.
std::vector<int> share_places(const std::vector<int>& cars, int places, bool even);

// A lineup of `places` cars out of `groups` (each its cars), its first `racing` places in a random order of their own. No
// car twice while its group has one not yet in the lineup. The same seed, the same lineup; empty: no group has a car.
std::vector<MixedCar> mix_opponents(const std::vector<std::vector<int>>& groups, int racing, int places, bool even, u32 seed);

} // namespace gt3r::game
