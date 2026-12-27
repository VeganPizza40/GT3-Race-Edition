#pragma once

// Gran Turismo 4's cars that Gran Turismo 3 lacks, made by the game on the player's machine from their own GT4 disc, as
// a mod's folder (docs/MODDING.md "Adding cars"): cars/<label>_gt4.ini, models/, wheels/, makers/, images/ (the car
// lists' pictures). Nothing of the disc is kept with the game. gt4_cars.ini lists them with what GT4's database does not
// say; docs/race-edition/GT4_CARS.md says what comes from where.

#include "base/bytes.h"

#include <functional>
#include <string>
#include <vector>

namespace gt3r::gt4 {

// The converter's version: cars made by another are made again.
constexpr int kCarsVersion = 4;
// The most paints a car gets of GT4's.
constexpr int kMaxPaints = 6;
// The id of the mod the cars are to the game's loaders.
constexpr const char* kCarsModId = "gt4_cars";

size_t car_count(); // the listed cars

// Called after each car: how many are done of how many, its label, why it failed ("" when made). False stops.
using CarProgress = std::function<bool(size_t done, size_t of, const std::string& label, const std::string& error)>;
// Makes the listed cars (or only those of `only`, by GT4's labels) into the folder `out`; one made there before by this
// converter from this disc is left. mod.ini is written last, once every car was tried. False when stopped, or when no
// car could be made. Throws FormatError for a disc that is not GT4's.
bool make_cars(const std::string& disc_path, const std::string& out, const std::vector<std::string>& only, const CarProgress& progress);

// The finished cars' folder in the GT4 cache folder ("" while there are none), a newly finished set (made by
// make_cars into cars_building(cache_dir)) taking the place of the one before. For the main thread: no race runs.
std::string cars_folder(const std::string& cache_dir);
std::string cars_building(const std::string& cache_dir);
// Whether cars_folder's set is this converter's, from this disc (else it is made again).
bool cars_made(const std::string& cache_dir, const std::string& disc_path);

} // namespace gt3r::gt4
