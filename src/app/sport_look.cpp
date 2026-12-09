#include "app/sport_look.h"

#include <utility>

namespace gt3r::sport {

namespace {
Backdrop& backdrop() {
    static Backdrop b;
    return b;
}
} // namespace

void set_backdrop(Backdrop b) { backdrop() = std::move(b); }

bool draw_backdrop(App& app, Ui& ui, double dt, int tab) {
    if (!backdrop()) return false;
    backdrop()(app, ui, dt, tab);
    return true;
}

} // namespace gt3r::sport
