#pragma once

// The GT4 courses a player with both discs races in Gran Turismo 3: Sport. The player names their Gran Turismo 4 disc
// ([gt4] disc in the config); each course of the list below is then in the game as a mod's course would be (Vfs
// generated files: its definition and its course file), the course file made from the GT4 disc (course_import.h) the
// first time the game reads it and kept in <data dir>/gt4/ from then on. Nothing of either disc ships.

#include <string>
#include <vector>

namespace gt3r {
class Vfs;
}

namespace gt3r::gt4 {

struct CourseEntry {
    const char* crs;   // GT4's course file (crs/<crs>)
    const char* label; // the GT3 course label
    const char* name;  // the menus' name
};
// The GT4 courses the game offers (each one raced and its AI checked before it is listed).
const std::vector<CourseEntry>& course_list();

// A GT4 disc image as the settings show it.
struct DiscCheck {
    bool ok = false;
    std::string description; // "Gran Turismo 4 (SCUS_973.28 v2.00)"
    std::string error;       // for the player, when not ok
};
DiscCheck check_disc(const std::string& path);

// Puts the GT4 courses into `vfs` (its disc GT3's), from the GT4 disc at `disc_path`, cache in `cache_dir`
// (<data dir>/gt4). An empty path takes them out. Cheap: no disc is read until a course file is.
void attach(Vfs& vfs, const std::string& disc_path, const std::string& cache_dir);

// The course file of `label` (a course_list() label) for `vfs`'s GT3 disc: the cached one when it was made by this
// converter from this disc, else made now and cached. "" when it cannot be (logged). For attach's files and tests.
std::string course_file(Vfs& vfs, const std::string& label, const std::string& disc_path, const std::string& cache_dir);

// The converter's version: a cached course made by another is made again.
constexpr int kConverterVersion = 2;

} // namespace gt3r::gt4
