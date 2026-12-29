#pragma once

// A mod that crashes the game while it starts would keep the player from the page that removes it. A small file in the
// data folder says the game is starting with mods on; it goes once the home menu has run for some seconds with nothing
// left to make, or at a proper end. Found at the next start, that start crashed: the player is asked whether to start
// with the mods off. Off is for that run only; the choices on the Installed page stay as they are.

#include <set>
#include <string>

namespace gt3r {

class ModGuard {
public:
    // Before the disc opens. `any`: there are mods in the folder; `ask` shows the question (null: never asked, no file
    // made, as in windowless runs). True: this run starts with mods off.
    bool begin(const std::string& file, bool any, bool (*ask)());
    bool off() const { return off_; }
    // This run's mods: with off(), only those the player turned on since.
    bool allows(const std::string& id) const { return !off_ || on_.count(id) != 0; }
    void turned(const std::string& id, bool on) { on ? void(on_.insert(id)) : void(on_.erase(id)); }
    // Each frame of the home menu; `busy`: mods' courses are still being made.
    void home(double dt, bool busy);
    void end(); // the game started, or ends properly: the file goes
    bool waiting() const { return waiting_; }

private:
    std::string file_;
    std::set<std::string> on_;
    double t_ = 0;
    bool off_ = false, waiting_ = false;
};

} // namespace gt3r
