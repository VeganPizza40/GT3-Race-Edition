#include "race/multiclass.h"

#include <algorithm>
#include <numeric>

namespace gt3r::race {

Multiclass::Multiclass(const std::vector<std::string>& order, const std::vector<std::string>& names,
                       const std::vector<std::string>& entry_keys) {
    if (order.size() < 2) return;
    const size_t n = std::min<size_t>(order.size(), kMaxClasses);
    for (size_t k = 0; k < n; ++k) names_.push_back(k < names.size() ? names[k] : order[k]);
    for (const std::string& key : entry_keys) {
        int cls = int(n) - 1;
        for (size_t k = 0; k < n; ++k)
            if (order[k] == key) cls = int(k);
        entry_class_.push_back(cls);
    }
}

int Multiclass::of_car(int car) const {
    const int entry = car == -2 ? second_ : car < 0 ? 0 : car + 1;
    return size_t(entry) < entry_class_.size() ? entry_class_[size_t(entry)] : -1;
}

int Multiclass::size(int cls) const { return int(std::count(entry_class_.begin(), entry_class_.end(), cls)); }

int Multiclass::class_place(std::span<const int> order, int car) const {
    const int cls = of_car(car);
    int place = 0;
    for (int c : order) {
        if (of_car(c) == cls) ++place;
        if (c == car) return place;
    }
    return 0;
}

std::optional<int> Multiclass::car_at(std::span<const int> order, int cls, int place) const {
    int n = 0;
    for (int c : order)
        if (of_car(c) == cls && ++n == place) return c;
    return std::nullopt;
}

std::vector<int> Multiclass::grid(std::span<const u32> best) const {
    std::vector<int> entries(best.size());
    std::iota(entries.begin(), entries.end(), 0);
    auto cls = [&](int e) { return size_t(e) < entry_class_.size() ? entry_class_[size_t(e)] : classes(); };
    std::stable_sort(entries.begin(), entries.end(), [&](int a, int b) {
        if (cls(a) != cls(b)) return cls(a) < cls(b);
        return best[size_t(a)] < best[size_t(b)]; // (unsigned: no time, 0x157529FF, the slowest)
    });
    std::vector<int> slot(best.size());
    for (size_t s = 0; s < entries.size(); ++s) slot[size_t(entries[s])] = int(s);
    return slot;
}

void ClassPoles::reset(int classes, int entries) {
    pole_.assign(size_t(std::max(classes, 0)), Lap{});
    running_.assign(size_t(std::max(entries, 0)), Lap{});
}

void ClassPoles::split(int entry, int point, long long ms) {
    if (entry < 0 || size_t(entry) >= running_.size() || point < 0 || point >= kPoints) return;
    running_[size_t(entry)].split[size_t(point)] = ms;
}

bool ClassPoles::lap(int entry, int cls, long long ms, bool counts) {
    if (entry < 0 || size_t(entry) >= running_.size()) return false;
    Lap done = running_[size_t(entry)];
    running_[size_t(entry)] = Lap{};
    if (!counts || ms <= 0 || cls < 0 || size_t(cls) >= pole_.size()) return false;
    Lap& p = pole_[size_t(cls)];
    if (p.lap >= 0 && ms >= p.lap) return false;
    done.lap = ms, done.entry = entry;
    p = done;
    return true;
}

long long ClassPoles::pole_split(int cls, int point) const {
    if (cls < 0 || size_t(cls) >= pole_.size() || point < 0 || point >= kPoints) return -1;
    return pole_[size_t(cls)].split[size_t(point)];
}

} // namespace gt3r::race
