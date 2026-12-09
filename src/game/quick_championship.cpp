#include "game/quick_championship.h"

#include "base/config.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <numeric>

namespace gt3r::game {

int champ_points(int place) { return place >= 0 && place < int(std::size(kChampPoints)) ? kChampPoints[place] : 0; }

namespace {
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    if (s.empty()) return out;
    size_t at = 0;
    for (;;) {
        size_t e = s.find(sep, at);
        out.push_back(s.substr(at, e == std::string::npos ? std::string::npos : e - at));
        if (e == std::string::npos) break;
        at = e + 1;
    }
    return out;
}
std::vector<int> ints(const std::string& s) {
    std::vector<int> v;
    for (const std::string& x : split(s, ',')) v.push_back(std::atoi(x.c_str()));
    return v;
}
std::string join(const std::vector<int>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + std::to_string(v[i]);
    return s;
}
} // namespace

void QuickChampionship::read(const IniDocument& cfg, const std::string& section) {
    *this = QuickChampionship{};
    name = cfg.get(section, "name").value_or("");
    for (const std::string& r : split(cfg.get(section, "rounds").value_or(""), ';')) { // course:laps:tod
        const std::vector<std::string> f = split(r, ':');
        if (f.empty() || f[0].empty()) continue;
        ChampRound c;
        c.course = f[0];
        if (f.size() > 1) c.laps = std::clamp(std::atoi(f[1].c_str()), 1, 99);
        if (f.size() > 2) c.tod = std::atoi(f[2].c_str());
        rounds.push_back(c);
        if (int(rounds.size()) >= kChampMaxRounds) break;
    }
    points = ints(cfg.get(section, "points").value_or(""));
    wins = ints(cfg.get(section, "wins").value_or(""));
    best = ints(cfg.get(section, "best").value_or(""));
    for (const std::string& r : split(cfg.get(section, "results").value_or(""), ';')) { // place:winner
        const std::vector<std::string> f = split(r, ':');
        if (f.size() == 2) results.push_back({std::atoi(f[0].c_str()), std::atoi(f[1].c_str())});
    }
}

void QuickChampionship::write(IniDocument& cfg, const std::string& section) const {
    cfg.set(section, "name", name);
    std::string r;
    for (const ChampRound& c : rounds) r += (r.empty() ? "" : ";") + c.course + ":" + std::to_string(c.laps) + ":" + std::to_string(c.tod);
    cfg.set(section, "rounds", r);
    cfg.set(section, "points", join(points));
    cfg.set(section, "wins", join(wins));
    cfg.set(section, "best", join(best));
    std::string res;
    for (const ChampResult& x : results) res += (res.empty() ? "" : ";") + std::to_string(x.player_place) + ":" + std::to_string(x.winner);
    cfg.set(section, "results", res);
}

void QuickChampionship::score(std::span<const int> order, std::span<const std::string> cls, bool player_out) {
    auto class_of = [&](int e) { return e >= 0 && size_t(e) < cls.size() ? cls[size_t(e)] : std::string(); };
    int most = 0;
    for (int e : order) most = std::max(most, e + 1);
    for (std::vector<int>* v : {&points, &wins, &best})
        if (int(v->size()) < most) v->resize(size_t(most), v == &best ? 0 : 0);
    std::map<std::string, int> place;
    ChampResult res;
    const std::string mine = class_of(0);
    for (int e : order) {
        if (e < 0 || (e == 0 && player_out)) continue;
        const int p = place[class_of(e)]++;
        points[size_t(e)] += champ_points(p);
        if (p == 0) ++wins[size_t(e)];
        if (best[size_t(e)] == 0 || p + 1 < best[size_t(e)]) best[size_t(e)] = p + 1;
        if (class_of(e) == mine && p == 0) res.winner = e;
        if (e == 0) res.player_place = p + 1;
    }
    results.push_back(res);
}

std::vector<int> QuickChampionship::standings(int entrants, std::span<const std::string> cls, const std::string& which) const {
    std::vector<int> v;
    for (int e = 0; e < entrants; ++e)
        if (cls.empty() || which.empty() || (size_t(e) < cls.size() && cls[size_t(e)] == which)) v.push_back(e);
    auto at = [](const std::vector<int>& x, int e) { return e >= 0 && size_t(e) < x.size() ? x[size_t(e)] : 0; };
    std::stable_sort(v.begin(), v.end(), [&](int a, int b) {
        if (at(points, a) != at(points, b)) return at(points, a) > at(points, b);
        if (at(wins, a) != at(wins, b)) return at(wins, a) > at(wins, b);
        const int ba = at(best, a) ? at(best, a) : 999, bb = at(best, b) ? at(best, b) : 999;
        return ba < bb;
    });
    return v;
}

} // namespace gt3r::game
