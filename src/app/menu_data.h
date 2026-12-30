#pragma once

// What the settings pages (custom race, Track Day, split screen, time trial, championship) are made of, read once for all
// of them: GT Mode's data, the races' titles and the pickers' pictures. The home menu has it read on a thread, so a page
// opens at once. Main thread only (the reading itself is done on the thread).

#include <map>
#include <memory>
#include <string>

namespace gt3r {
class Vfs;
}
namespace gt3r::game {
class GtData;
}

namespace gt3r {

class App;

struct MenuData {
    std::shared_ptr<const game::GtData> gt; // null: it could not be read
    std::map<std::string, std::string> titles; // game_menu_titles
    std::shared_ptr<void> art;                 // PickerArt::read
};

// Starts reading it on a thread, unless it is read or under way for this disc and language.
void warm_menu_data(App& app);
// It, once read (waiting for the thread, or read here when none was started). Never null; app.vfs() must be there.
std::shared_ptr<const MenuData> menu_data(App& app);
// The mods or the disc are about to change: waits for the thread, and the next menu_data reads everything afresh. Also
// lets go of the shared car list (data::CarDatabase::forget_shared).
void forget_menu_data();

} // namespace gt3r
