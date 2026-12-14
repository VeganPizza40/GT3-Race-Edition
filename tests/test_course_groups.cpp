// Courses by game and by track (game/course_groups.h).

#include "test_framework.h"

#include "game/course_groups.h"

using namespace gt3r;

TEST(course_groups_tracks_and_layouts) {
    const std::vector<std::string> labels = {"trialmt",        "r_hongkong_gt4", "r_trialmt", "autumn_gt4", "hongkong_gt4",
                                             "laguna",         "r_mini_gt4",     "mini_gt4",  "r_autumn_gt4", "tahitimaze",
                                             "spa_2013"};
    const std::vector<std::string> names = {"Trial Mountain Circuit", "Hong Kong Reverse", "Trial Mountain Circuit II",
                                            "Autumn Ring",            "Hong Kong",         "Laguna Seca Raceway",
                                            "Autumn Ring Mini Reverse", "Autumn Ring Mini", "Autumn Ring Reverse",
                                            "Tahiti Maze",            "Spa"};
    const std::vector<game::CourseTrack> t = game::course_tracks(labels, names);
    CHECK(t.size() == 6);
    CHECK(t[0].key == "trialmt" && t[0].name == "Trial Mountain Circuit");
    CHECK(t[0].layouts == std::vector<int>({0, 2}));
    CHECK(t[1].key == "hongkong" && t[1].game == game::CourseGame::GT4 && t[1].name == "Hong Kong");
    CHECK(t[1].layouts == std::vector<int>({4, 1})); // the forward layout first
    CHECK(t[2].key == "autumn" && t[2].name == "Autumn Ring");
    CHECK(t[2].layouts == std::vector<int>({3, 8, 7, 6})); // full, its reverse, mini, its reverse
    CHECK(t[3].key == "laguna" && t[3].layouts.size() == 1);
    CHECK(t[4].key == "tahiti" && t[4].game == game::CourseGame::GT3);
    CHECK(t[5].game == game::CourseGame::Mod);
}

TEST(course_groups_gt4_tracks_not_in_gt3) {
    // GT4's Grand Valley East Section is its own track, not GT3's Grand Valley Speedway; Sarthe's two layouts and
    // Cathedral Rocks' two trails (and their reverses) are one track each.
    const std::vector<std::string> labels = {"grandvalley",        "grandvalley_east_gt4", "sarthe_old_gt4",
                                             "sarthe_gt4",         "yosemite_dirt_gt4",    "r_yosemite_dirt_short_gt4",
                                             "yosemite_dirt_short_gt4", "r_yosemite_dirt_gt4"};
    const std::vector<std::string> names = {"Grand Valley Speedway",        "Grand Valley East Section",
                                            "Circuit de la Sarthe (no chicanes)", "Circuit de la Sarthe",
                                            "Cathedral Rocks Trail I",       "Cathedral Rocks Trail II Reverse",
                                            "Cathedral Rocks Trail II",      "Cathedral Rocks Trail I Reverse"};
    const std::vector<game::CourseTrack> t = game::course_tracks(labels, names);
    CHECK(t.size() == 4);
    CHECK(t[0].game == game::CourseGame::GT3 && t[0].key == "grandvalley");
    CHECK(t[1].game == game::CourseGame::GT4 && t[1].key == "grandvalley_east");
    CHECK(t[2].key == "sarthe" && t[2].name == "Circuit de la Sarthe");
    CHECK(t[2].layouts == std::vector<int>({3, 2})); // the main layout first
    CHECK(t[3].key == "yosemite_dirt" && t[3].name == "Cathedral Rocks Trail");
    CHECK(t[3].layouts == std::vector<int>({4, 7, 6, 5})); // trail I, its reverse, trail II, its reverse
}
