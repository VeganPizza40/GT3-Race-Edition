#pragma once
// Race Edition's championships (docs/race-edition/PHASE5.md 5.4): a series of Quick race custom races with one field, MotoGP
// points for the top 15 (per class in multiclass), standings between rounds. Each is a [quickrace_champ<n>] section of
// config.ini: the series' custom race keys (the car, the field, the classes, the weekend ...) and its own: name, rounds,
// points, results.

#include <span>
#include <string>
#include <vector>

namespace gt3r {
class IniDocument;
}

namespace gt3r::game {

// MotoGP's points, 1st to 15th.
inline constexpr int kChampPoints[15] = {25, 20, 16, 13, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1};
inline constexpr int kChampMaxRounds = 12;
int champ_points(int place); // 0-based place in the class: its points (0 past 15th)

struct ChampRound {
    std::string course;
    int laps = 3;
    int tod = -1; // the time of day (race::TimeOfDay's named time index); -1: the series'
};

struct ChampResult {
    int player_place = 0; // 1-based in the player's class; 0 retired
    int winner = -1;      // the entrant who won the player's class
};

struct QuickChampionship {
    std::string name;
    std::vector<ChampRound> rounds;
    std::vector<int> points;          // by entrant: 0 the player, k + 1 the lineup's car k
    std::vector<ChampResult> results; // the rounds run, in order

    int done() const { return int(results.size()); }
    bool finished() const { return !rounds.empty() && done() >= int(rounds.size()); }
    bool started() const { return done() > 0; }
    void read(const IniDocument& cfg, const std::string& section);
    void write(IniDocument& cfg, const std::string& section) const;
    void restart() { points.clear(), results.clear(); }

    // A round run: `order` the entrants in finishing order, `cls` each entrant's class (by entrant; "" or empty: one class),
    // `player_out` the player retired (no points, no place). Each class's top 15 score kChampPoints.
    void score(std::span<const int> order, std::span<const std::string> cls, bool player_out);
    // The standings of one class ("" every entrant when `cls` is empty): entrants by points, ties by the most wins, then the
    // better best finish, then entrant order. `entrants`: how many there are.
    std::vector<int> standings(int entrants, std::span<const std::string> cls, const std::string& which) const;
    int points_of(int entrant) const { return entrant >= 0 && size_t(entrant) < points.size() ? points[size_t(entrant)] : 0; }

    // Per entrant, how many class wins and the best class finish (for ties); kept with the points.
    std::vector<int> wins, best;
};

} // namespace gt3r::game
