#include "game/opponent_mix.h"

#include <algorithm>
#include <map>
#include <numeric>

namespace gt3r::game {

std::vector<int> share_places(const std::vector<int>& cars, int places, bool even) {
    std::vector<int> order; // the groups with cars, the bigger first (even: as given)
    for (int g = 0; g < int(cars.size()); ++g)
        if (cars[size_t(g)] > 0) order.push_back(g);
    std::vector<int> out;
    if (order.empty()) return out;
    if (!even) std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return cars[size_t(a)] > cars[size_t(b)]; });
    std::vector<int> got(cars.size(), 0);
    for (int p = 0; p < places; ++p) {
        int pick = order[size_t(p) % order.size()];
        if (!even && size_t(p) >= order.size()) { // (Sainte-Lague: the group with the most cars per place, had it half of its next one)
            pick = order[0];
            for (int g : order)
                if (s64(cars[size_t(g)]) * (2 * got[size_t(pick)] + 1) > s64(cars[size_t(pick)]) * (2 * got[size_t(g)] + 1)) pick = g;
        }
        ++got[size_t(pick)];
        out.push_back(pick);
    }
    return out;
}

std::vector<MixedCar> mix_opponents(const std::vector<std::vector<int>>& groups, int racing, int places, bool even, u32 seed) {
    u32 x = (seed + 1) * 2654435761u | 1u; // (the same on every platform, unlike std::shuffle)
    const auto random = [&](size_t n) {
        x ^= x << 13, x ^= x >> 17, x ^= x << 5;
        return size_t(x) % n;
    };
    const auto shuffle = [&](auto& v, size_t n) {
        for (size_t i = std::min(n, v.size()); i > 1; --i) std::swap(v[i - 1], v[random(i)]);
    };
    std::vector<int> sizes;
    std::vector<std::vector<int>> pools = groups;
    for (std::vector<int>& p : pools) sizes.push_back(int(p.size())), shuffle(p, p.size());
    std::map<int, int> used;
    std::vector<MixedCar> out;
    for (const int g : share_places(sizes, places, even)) {
        const std::vector<int>& p = pools[size_t(g)];
        const int car = *std::min_element(p.begin(), p.end(), [&](int a, int b) { return used[a] < used[b]; }); // (the first of the least used)
        ++used[car];
        out.push_back({g, car});
    }
    shuffle(out, size_t(std::max(racing, 0)));
    return out;
}

} // namespace gt3r::game
