#pragma once

// Lighter copies of a heavy model (ours): mod cars' glTF bodies and rims come at one level of detail, 100,000 to 500,000
// triangles where GT3's own cars have a few thousand, and a race draws up to 32 of them.

#include "scene/model.h"

#include <iterator>
#include <vector>

namespace gt3r::simplify {

// How far (metres) each lighter copy's surface may lie from the model's, finest first. A race draws the coarsest one whose
// distance is under a pixel where the car is (race::body_level).
inline constexpr float kErrors[] = {0.002f, 0.006f, 0.02f, 0.05f};
inline constexpr int kLevels = int(std::size(kErrors));
// A model with fewer triangles than this is drawn as it is.
inline constexpr size_t kHeavy = 12000;

// The triangles of the model's primitives, those drawn more than once (a reflection pass over its paint) counted once.
size_t triangles(const std::vector<scene::Mesh>& meshes);

// `mesh` with edges collapsed onto their own vertices while the surface stays within `error` metres: texture seams, hard
// edges and open borders keep their place, and separate parts smaller than the error go. The primitives keep their number,
// order and state (one may be left with no triangles); passes over the same triangles still share them.
scene::Mesh mesh(const scene::Mesh& mesh, float error);

// Each level's meshes of `meshes`, every one made from the one before.
std::vector<std::vector<scene::Mesh>> levels(const std::vector<scene::Mesh>& meshes);

} // namespace gt3r::simplify
