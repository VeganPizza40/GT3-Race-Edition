#include "race/track_day.h"

#include <algorithm>

namespace gt3r::race {

void TrackDayLog::begin(const Car& you, const std::vector<Car>& others) {
    finish();
    std::vector<bool> taken(entries_.size(), false);
    auto line = [&](const Car& c, bool mine) {
        for (size_t i = 0; i < taken.size(); ++i) {
            const Entry& e = entries_[i];
            if (taken[i] || e.you != mine || e.label != c.label || (!mine && e.paint != c.paint)) continue;
            taken[i] = true;
            line_.push_back({int(i), e.best, e.laps});
            return;
        }
        entries_.push_back({c.label, c.paint, mine, kNoTime, 0});
        line_.push_back({int(entries_.size()) - 1, kNoTime, 0});
    };
    line(you, true);
    for (const Car& c : others) line(c, false);
}

void TrackDayLog::update(size_t k, u32 best, int laps) {
    if (k >= line_.size()) return;
    Entry& e = entries_[size_t(line_[k].entry)];
    e.best = std::min(line_[k].best, best);
    e.laps = line_[k].laps + std::max(laps, 0);
}

void TrackDayLog::finish() {
    line_.clear();
    before_s_ += session_s_;
    session_s_ = 0;
}

std::vector<int> TrackDayLog::board() const {
    std::vector<int> out;
    for (size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].best < kNoTime) out.push_back(int(i));
    std::stable_sort(out.begin(), out.end(), [&](int a, int b) { return entries_[size_t(a)].best < entries_[size_t(b)].best; });
    return out;
}

int TrackDayLog::your_laps() const {
    int n = 0;
    for (const Entry& e : entries_)
        if (e.you) n += e.laps;
    return n;
}

} // namespace gt3r::race
