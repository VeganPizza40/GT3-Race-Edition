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

namespace {
MenuMusic& menu_music_fn() {
    static MenuMusic m;
    return m;
}
} // namespace
void set_menu_music(MenuMusic m) { menu_music_fn() = std::move(m); }
void menu_music(App& app, double dt) {
    if (menu_music_fn()) menu_music_fn()(app, dt);
}

bool draw_backdrop(App& app, Ui& ui, double dt, int tab) {
    if (!backdrop()) return false;
    backdrop()(app, ui, dt, tab);
    return true;
}

} // namespace gt3r::sport
