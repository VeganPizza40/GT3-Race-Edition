#pragma once

// Race Edition's course picker: the courses by game (Gran Turismo 3's, Gran Turismo 4's, mods') and by track, each
// track with its layouts (a reverse, a short course, a wet or dirt one) together.

#include <string>
#include <vector>

namespace gt3r::game {

enum class CourseGame { GT3 = 0, GT4 = 1, Mod = 2 };
constexpr int kCourseGames = 3;

// The game a course label is from: a Gran Turismo 4 course (gt4::is_course), one of Gran Turismo 3's disc, else a mod's.
CourseGame course_game(const std::string& label);
// The track a course is a layout of ("r_suzuka_east_gt4" -> "suzuka"; "r_tahitimaze" -> "tahiti").
std::string course_track(const std::string& label);

// What the menus call a saved race's course or car that is not there now (a GT4 disc or a mod taken away): a GT4 course's
// own name; else "GT4 car", "Missing car", "Missing track".
std::string missing_course_name(const std::string& label);
std::string missing_car_name(const std::string& label);

struct CourseTrack {
    std::string key, name; // "suzuka", "Suzuka Circuit"
    CourseGame game = CourseGame::GT3;
    std::vector<int> layouts; // indices into the course list: the main layout first, each layout followed by its reverse
};
// The tracks of a course list (labels and names as the picker lists them), in the list's order.
std::vector<CourseTrack> course_tracks(const std::vector<std::string>& labels, const std::vector<std::string>& names);

} // namespace gt3r::game
