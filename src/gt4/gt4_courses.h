#pragma once

// The GT4 courses a player with both discs races in Gran Turismo 3: Sport. The player names their Gran Turismo 4 disc
// ([gt4] disc in the config); each course of the list below is then in the game as a mod's course would be (Vfs
// generated files: its definition and its course file), the course file made from the GT4 disc (course_import.h) the
// first time the game reads it and kept in <data dir>/gt4/ from then on. Nothing of either disc ships.

#include <functional>
#include <string>
#include <thread>
#include <memory>
#include <atomic>
#include <vector>

#include "base/bytes.h"

namespace gt3r {
class Vfs;
class Volume;
}

namespace gt3r::gt4 {

struct CourseEntry {
    const char* crs;   // GT4's course file (crs/<crs>)
    const char* label; // the GT3 course label
    const char* name;  // the menus' name
    const char* art = nullptr; // the GT4 course whose map and video stand in for a layout without its own (a reverse's)
    bool dirt = false;         // a loose-surface course (GT4's dirt and snow): GT3's dirt physics, tyres and drivers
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
// (<data dir>/gt4). An empty path takes them out. Cheap: no disc is read until a course file is. `made_only`: only the
// courses whose files are made (the game's: its lists read every course file, and would wait for each to be made; a
// Prebuild makes the others, and attaching again brings them in).
void attach(Vfs& vfs, const std::string& disc_path, const std::string& cache_dir, bool made_only = false);

// The course file of `label` (a course_list() label) for `vfs`'s GT3 disc: the cached one when it was made by this
// converter from this disc, else made now and cached. "" when it cannot be (logged). For attach's files and tests.
std::string course_file(Vfs& vfs, const std::string& label, const std::string& disc_path, const std::string& cache_dir);

// A GT4 Revisited mod's course: courses/<label>.ini with GT4's own files at files/crs/<label> and <label>.ad (one with a
// GT3 course file too races with that). The game races it as it does the disc's: attach() gives its course file, made from
// those two (no GT4 disc needed) and kept in <cache_dir>/mod_files.
struct ModCourse {
    std::string label;
    std::string file; // the host path of files/crs/<label>; "": put together from its recipe, `ini` ([course] base, [parts])
    std::string ini, root; // its definition and its mod's folder
};
std::vector<ModCourse> mod_courses(const Vfs& vfs);
// `disc_path`: the GT4 disc ("": none), for the parts a recipe takes from it.
bool mod_course_made(const ModCourse& c, const std::string& disc_path, const std::string& cache_dir);
std::string mod_course_file(Vfs& vfs, const ModCourse& c, const std::string& disc_path, const std::string& cache_dir); // "" when it cannot be made (logged)

// Makes the mods' GT4 courses, the listed courses, then the cars (gt4_cars.h), that are not cached yet on a thread of its own, one after another, so that the menus need
// not wait for them (a course asked for meanwhile waits only for the one being made; course_file's lock). Destroying
// it stops after the course being made. It keeps `vfs` alive meanwhile; the disc's reads are locked (File::read_at).
class Prebuild {
public:
    Prebuild(std::shared_ptr<Vfs> vfs, std::string disc_path, std::string cache_dir);
    ~Prebuild();
    Prebuild(const Prebuild&) = delete;
    Prebuild& operator=(const Prebuild&) = delete;

    // While there is something to make: how many courses and cars are done, of how many.
    bool busy() const { return busy_; }
    size_t done() const { return done_; }
    size_t total() const { return total_; }
    // Courses (after the last of them) or cars (after them) were made that the game has not taken in yet: attach again,
    // and take in cars_folder(cache_dir).
    bool ready() const { return ready_; }
    bool running() const { return running_; } // (busy, or making the mods' courses)
    void take() { ready_ = false; }

private:
    std::atomic<bool> stop_{false}, busy_{false}, ready_{false}, running_{false};
    std::atomic<size_t> done_{0};
    size_t total_ = 0;
    std::thread thread_;
};

// A listed course's video on the GT4 disc (mpeg/main/<crs>.pss, the one Gran Turismo 4 plays behind its course
// page), read straight from the disc: `read(offset, out, len)` and its size. False when the label is no listed
// course or the disc has no video. The reader keeps a handle on the disc of its own and may be called from any thread.
bool course_movie(const std::string& label, const std::string& disc_path,
                  std::function<void(u64 offset, void* out, size_t len)>& read, u64& size);
// Whether `label` is a listed GT4 course.
bool is_course(const std::string& label);

// A picture of the GT4 disc (a Tex1 file such as piece/crs_logo/<crs>.img, or a menu pack's,
// "projects/arcade/US/TopRoot.gpb:image/arcade/top/GT4_logo.png") as a PNG; empty when it has none.
// `aspect` > 0: cropped about its middle to that width over height.
Bytes picture_png(Volume& gt4, const std::string& path, float aspect = 0);


// The menus' pictures of a listed course from the GT4 disc: its logo (piece/crs_logo, also its small tile, as GT3's
// courses' tiles are their logos) and map (piece/crs_map), made into <cache_dir>/pictures/<label>_{logo,map,icon}.png when missing.
// The fields of its course definition that name those there are ("logo = pictures/..."), one a line.
std::string course_pictures(const CourseEntry& e, const std::string& disc_path, const std::string& cache_dir);

// The converter's version: a cached course made by another is made again.
constexpr int kConverterVersion = 30;

} // namespace gt3r::gt4
