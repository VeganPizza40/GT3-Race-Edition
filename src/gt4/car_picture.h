#pragma once

// A car's picture for the car lists' strip, drawn without the GPU (the GT4 cars are made on a thread of their own while
// the menus run): the car from the front left on the disc photos' flat grey.

#include "base/bytes.h"
#include "scene/model.h"

#include <vector>

namespace gt3r::gt4 {

constexpr int kCarPictureWidth = 256, kCarPictureHeight = 136; // about the disc photos' 1.88:1
// The models (in one frame: +Y up, the nose towards -Z) as a PNG; empty when they draw nothing.
Bytes car_picture(const std::vector<const scene::Model*>& parts);

} // namespace gt3r::gt4
