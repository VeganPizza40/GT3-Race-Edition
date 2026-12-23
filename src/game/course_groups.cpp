// Courses by game and by track (course_groups.h).

#include "game/course_groups.h"

#include "gt4/gt4_courses.h"

#include <algorithm>
#include <map>
#include <utility>

namespace gt3r::game {

namespace {

bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }
bool ends(const std::string& s, const std::string& x) { return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0; }

std::string forward(const std::string& label) { return starts(label, "r_") ? label.substr(2) : label; }

// Gran Turismo 3's courses (its course table, less the arcade's L_ courses and the render_ scenes).
const char* const kGt3[] = {"rome", "test", "test2", "test3", "round", "super", "route5", "laguna", "route11", "akasaka",
                            "apricot", "seattle", "trialmt", "midfield", "smtnorth", "smtsouth", "tahitidirt", "tahitimaze",
                            "tahitiroad", "grandvalley", "deepforest", "testcourse", "route5_dry", "slalom80r", "montecarlo",
                            "course_sample001", "course_sample002", "course_sample003"};

// A layout's track where it is not the label less its "r_" and "_gt4" (GT4's other layouts, GT3's dirt and dry ones).
const std::pair<const char*, const char*> kTrackOf[] = {
    {"route5_dry", "route5"},    {"tahitidirt", "tahiti"},     {"tahitimaze", "tahiti"},   {"tahitiroad", "tahiti"},
    {"smtnorth", "smokey"},      {"smtsouth", "smokey"},       {"suzuka_east", "suzuka"},  {"suzuka_west", "suzuka"},
    {"motegi_east", "motegi"},   {"motegi_west", "motegi"},    {"oval", "motegi"},         {"new_fisco_gt", "new_fisco"},
    {"fisco_old", "fisco"},      {"infineon_nascar", "infineon"}, {"tsukuba_wet", "tsukuba"}, {"mini", "autumn"},
    {"sarthe_old", "sarthe"},    {"yosemite_dirt_short", "yosemite_dirt"},
};

// A track's name where its main layout's is not it.
const std::pair<const char*, const char*> kTrackName[] = {
    {"tahiti", "Tahiti Road"}, {"smokey", "Smokey Mountain"}, {"motegi", "Twin Ring Motegi"},
    {"infineon", "Infineon Raceway"}, {"fisco", "Fuji Speedway 80's & 90's"},
    {"yosemite_dirt", "Cathedral Rocks Trail"},
};

} // namespace

CourseGame course_game(const std::string& label) {
    if (gt4::is_course(label)) return CourseGame::GT4;
    const std::string f = forward(label);
    for (const char* l : kGt3)
        if (f == l) return CourseGame::GT3;
    return CourseGame::Mod;
}

std::string course_track(const std::string& label) {
    std::string f = forward(label);
    if (ends(f, "_gt4")) f.resize(f.size() - 4);
    for (const auto& [from, to] : kTrackOf)
        if (f == from) return to;
    return f;
}

std::vector<CourseTrack> course_tracks(const std::vector<std::string>& labels, const std::vector<std::string>& names) {
    std::vector<CourseTrack> out;
    std::map<std::pair<int, std::string>, size_t> at; // (game, track) -> out's index
    for (size_t i = 0; i < labels.size(); ++i) {
        const CourseGame g = course_game(labels[i]);
        const auto key = std::make_pair(int(g), course_track(labels[i]));
        auto it = at.find(key);
        if (it == at.end()) {
            it = at.emplace(key, out.size()).first;
            out.push_back({key.second, {}, g, {}});
        }
        out[it->second].layouts.push_back(int(i));
    }
    for (CourseTrack& t : out) {
        // Each layout by where its forward one comes first in the list, its reverse after it; the track's own label first.
        std::map<std::string, int> first;
        for (int i : t.layouts) first.emplace(forward(labels[size_t(i)]), i);
        auto main_of = [&](int i) {
            std::string f = forward(labels[size_t(i)]);
            if (ends(f, "_gt4")) f.resize(f.size() - 4);
            return f == t.key;
        };
        std::stable_sort(t.layouts.begin(), t.layouts.end(), [&](int a, int b) {
            const std::string fa = forward(labels[size_t(a)]), fb = forward(labels[size_t(b)]);
            const bool ma = main_of(a), mb = main_of(b);
            if (fa != fb) return ma != mb ? ma : first[fa] < first[fb];
            return !starts(labels[size_t(a)], "r_") && starts(labels[size_t(b)], "r_");
        });
        t.name = names[size_t(t.layouts.front())];
        for (const auto& [k, n] : kTrackName)
            if (t.key == k) t.name = n;
        if (t.layouts.size() > 1)
            for (const char* suffix : {" Reverse", " (reverse)", " II"})
                if (ends(t.name, suffix)) t.name.resize(t.name.size() - std::string(suffix).size());
    }
    return out;
}

std::string missing_course_name(const std::string& label) {
    for (const gt4::CourseEntry& e : gt4::course_list())
        if (label == e.label) return e.name;
    return "Missing track";
}

std::string missing_car_name(const std::string& label) { return ends(label, "_gt4") ? "GT4 car" : "Missing car"; }

} // namespace gt3r::game
