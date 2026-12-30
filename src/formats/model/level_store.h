#pragma once

// The lighter copies of heavy mod cars (simplify::levels), kept in a folder of the game's cache so a model's are worked
// out once: one file per model, named by what it was made from. A file that is missing, of another version or damaged is
// made again. Any thread.

#include "base/bytes.h"
#include "scene/model.h"

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace gt3r::level_store {

using Levels = std::vector<std::vector<scene::Mesh>>;

// The folder (made when first written to); empty: nothing is kept (as at the start, and in the tests and tools).
void set_folder(std::string folder);

// The kept levels of the model with this hash, else make()'s, kept from then on.
Levels get(const std::array<u64, 2>& hash, const std::function<Levels()>& make);

// A file's bytes, and back (nullopt: not one of this version, or damaged). Only the geometry and each primitive's place
// in it: the rest is the model's own (gtm1::BuildCache::lighter).
Bytes pack(const Levels& levels);
std::optional<Levels> unpack(ByteSpan file);

// Oldest files first, until the folder's take no more than `keep` bytes (only this store's files).
void trim(const std::string& folder, u64 keep);

} // namespace gt3r::level_store
