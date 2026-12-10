#pragma once

// Ours (not GT4 Revisited's): a GT4 model set's animated models (the flags, banners, turning signs and people that
// AnimatedModels plays by the set's scripts) made into the shared engine's moving parts (gtm1::MovingParts), which a
// GT3 course file's glTF scenery carries and the race plays: each model's scripts are run for a while with no car
// near, the loop its pose repeats in is found, and the loop is kept as a wave (animator type 7) whose pieces are its
// poses, each morphing into the next. docs/race-edition/GT4_COURSES.md "Animated models".

#include "formats/model/gtm1.h"
#include "gt4r/base/types.h"

#include <string>
#include <vector>

namespace gt4r::race {

struct BakeStats {
    size_t models = 0;   // animated models baked
    size_t looped = 0;   // of them: a loop found
    size_t unlooped = 0; // no loop within the time played: the last stretch played, joined end to start
    size_t still = 0;    // a pose that does not change (kept as one, posed as the scripts leave it)
    size_t pieces = 0;   // poses kept
    std::string report;  // a line per model
};

// `set`: a model set (MDLS); `color_scale` and `decode`: as its still scenery is decoded. The pictures the parts draw
// with are appended to `textures` (the parts' texture indices are into it); `baked` receives the set's model numbers
// baked, ascending, to leave out of the still scenery. Empty when the set has no script or no model it can play.
gt3r::gtm1::MovingParts bake_animated_models(ByteSpan set, float color_scale, const gt3r::gtm1::Options& decode,
                                             std::vector<gt3r::scene::Texture>& textures, std::vector<u32>& baked,
                                             BakeStats* stats = nullptr);

} // namespace gt4r::race
