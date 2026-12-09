// Race Edition's championships (game/quick_championship.h): MotoGP points, per class, retirements, standings, storage.

#include "test_framework.h"

#include "base/config.h"
#include "game/quick_championship.h"

using namespace gt3r;
using namespace gt3r::game;

TEST(champ_points_motogp) {
    CHECK(champ_points(0) == 25 && champ_points(1) == 20 && champ_points(2) == 16 && champ_points(14) == 1);
    CHECK(champ_points(15) == 0 && champ_points(-1) == 0);
}

TEST(champ_score_one_class) {
    QuickChampionship c;
    c.rounds = {{"a", 3, -1}, {"b", 2, -1}};
    const std::vector<int> o1{2, 0, 1};
    c.score(o1, {}, false);
    CHECK(c.points_of(2) == 25 && c.points_of(0) == 20 && c.points_of(1) == 16);
    CHECK(c.results.back().player_place == 2 && c.results.back().winner == 2);
    const std::vector<int> o2{0, 1, 2};
    c.score(o2, {}, true); // the player retired: no points, the others move up
    CHECK(c.points_of(0) == 20 && c.points_of(1) == 16 + 25 && c.points_of(2) == 25 + 20);
    CHECK(c.results.back().player_place == 0 && c.results.back().winner == 1);
    CHECK(c.finished());
    const std::vector<int> st = c.standings(3, {}, "");
    CHECK(st == (std::vector<int>{2, 1, 0}));
}

TEST(champ_score_multiclass) {
    QuickChampionship c;
    c.rounds = {{"a", 3, -1}};
    const std::vector<std::string> cls{"gt300", "gt500", "gt500", "gt300"};
    const std::vector<int> order{1, 2, 3, 0}; // GT500, GT500, GT300, the player (GT300)
    c.score(order, cls, false);
    CHECK(c.points_of(1) == 25 && c.points_of(2) == 20 && c.points_of(3) == 25 && c.points_of(0) == 20);
    CHECK(c.results.back().player_place == 2 && c.results.back().winner == 3);
    CHECK(c.standings(4, cls, "gt300") == (std::vector<int>{3, 0}));
}

TEST(champ_ties_and_storage) {
    QuickChampionship c;
    c.name = "Test series";
    c.rounds = {{"trialmt", 5, 2}, {"seattle", 3, -1}};
    c.score(std::vector<int>{1, 0}, {}, false); // 1 wins
    c.score(std::vector<int>{0, 1}, {}, false); // 0 wins: 45 each, one win each, best 1st each
    CHECK(c.points_of(0) == 45 && c.points_of(1) == 45);
    CHECK(c.standings(2, {}, "") == (std::vector<int>{0, 1})); // (entrant order)
    IniDocument cfg;
    c.write(cfg, "quickrace_champ1");
    QuickChampionship d;
    d.read(cfg, "quickrace_champ1");
    CHECK(d.name == "Test series" && d.rounds.size() == 2 && d.rounds[0].course == "trialmt" && d.rounds[0].laps == 5 &&
          d.rounds[0].tod == 2 && d.rounds[1].tod == -1);
    CHECK(d.points == c.points && d.wins == c.wins && d.best == c.best && d.done() == 2);
    CHECK(d.results[0].winner == 1 && d.results[1].player_place == 1);
}
