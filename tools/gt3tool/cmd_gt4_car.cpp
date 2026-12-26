// gt3tool gt4-cars: the GT4 cars the game makes from the player's own GT4 disc (gt4/gt4_cars.h), made into a folder.

#include "tool.h"

#include "gt4/gt4_cars.h"

#include <cstdio>

namespace gt3r::tool {
namespace {

int gt4_cars(Disc&, const Args& a) {
    const std::vector<std::string> only(a.begin() + 2, a.end());
    size_t failed = 0;
    gt4::make_cars(a[0], a[1], only, [&](size_t done, size_t of, const std::string& label, const std::string& error) {
        std::printf("%zu/%zu %s %s\n", done, of, label.c_str(), error.c_str());
        failed += !error.empty();
        return true;
    });
    return failed ? 1 : 0;
}

} // namespace

GT3TOOL_COMMAND(gt4_cars, "gt4-cars", "<gt4 disc> <out folder> [GT4 car label ...]",
                "the Gran Turismo 4 cars the game makes from a GT4 disc, as a mod folder", 2, gt4_cars);

} // namespace gt3r::tool
