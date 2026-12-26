#pragma once

// A Gran Turismo 4 car file (car/lod/<model>, the races' with the driver in; car/menu/<model>, the showroom's) as a mod
// car's models (docs/MODDING.md "Car models"), read with GT4 Revisited's car code (src/gt4r).

#include "base/bytes.h"
#include "scene/model.h"

#include <string>

namespace gt3r::gt4 {

// The body, standing on GT3's ground: `lift` its stock ride height (m), `lights` the evening's and night's (lit lenses).
// `pat` the paint file next to it (empty: none). Throws FormatError.
scene::Model car_body(ByteSpan car_file, ByteSpan pat, const std::string& model, u32 paint, float lift, bool lights);
Bytes car_body_glb(const scene::Model& body);
// The car's own rim for a tyre size ("290/35R18"); empty when the file has none.
Bytes car_rim_glb(ByteSpan car_file, const std::string& model, const std::string& tyre);

} // namespace gt3r::gt4
