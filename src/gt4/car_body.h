#pragma once

// A Gran Turismo 4 car file (car/lod/<model>, the races' with the driver in; car/menu/<model>, the showroom's) as a mod
// car's models (docs/MODDING.md "Car models"), read with GT4 Revisited's car code (src/gt4r).

#include "base/bytes.h"
#include "scene/model.h"

#include <string>
#include <vector>

namespace gt3r::gt4 {

// The body, standing on GT3's ground: `lift` its stock ride height (m), `lights` the evening's and night's (lit lenses).
// `pat` the paint file next to it (empty: none). `driver` sits in it (car_driver.h; no meshes: nobody). Throws FormatError.
scene::Model car_body(ByteSpan car_file, ByteSpan pat, const std::string& model, u32 paint, float lift, bool lights,
                      const scene::Model& driver = {});
// The body's textures in another paint, in car_body's order: a paint changes nothing else (its patches are texture data).
std::vector<scene::Texture> car_body_textures(ByteSpan car_file, ByteSpan pat, const std::string& model, u32 paint, bool lights,
                                             const scene::Model& driver = {});
// `paints`: the body's textures in its other paints (GlbExportOptions::paints).
Bytes car_body_glb(const scene::Model& body, const std::vector<std::vector<scene::Texture>>& paints = {});
u32 car_paint_count(ByteSpan car_file, ByteSpan pat);
// The car's own rim for a tyre size ("290/35R18") in a paint; empty when the file has none.
Bytes car_rim_glb(ByteSpan car_file, const std::string& model, const std::string& tyre, u32 paint = 0);
// Whether the rim looks different in the two paints (many cars' differ by a few steps of grey, which nobody sees).
bool car_rim_differs(ByteSpan car_file, u32 paint, u32 other);

} // namespace gt3r::gt4
