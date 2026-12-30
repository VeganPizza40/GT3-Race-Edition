#pragma once

// The driver sitting in a Gran Turismo 4 race car (GT4 Revisited: docs/formats/model.md "The driver in the car"), still:
// hands on the wheel, looking ahead, in the car's own frame.

#include "base/bytes.h"
#include "scene/model.h"

#include <functional>
#include <string>

namespace gt3r::gt4 {

// The file of the disc a car without a driver of its own takes its figure from ("character/..."); empty: the car has its own, or
// GT4 draws none in it.
std::string car_driver_file(ByteSpan car_file);
// The figure posed. `figure`: that file (empty: none). No meshes when the car has no driver. Throws FormatError.
scene::Model car_driver(ByteSpan car_file, ByteSpan figure, const std::string& name);

} // namespace gt3r::gt4
