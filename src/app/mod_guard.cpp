#include "app/mod_guard.h"

#include "base/file.h"
#include "base/log.h"

#include <SDL3/SDL_filesystem.h>

namespace gt3r {

bool ModGuard::begin(const std::string& file, bool any, bool (*ask)()) {
    file_ = file, off_ = false, waiting_ = false, t_ = 0;
    if (!ask) return false;
    const bool crashed = host_path_exists(file_);
    if (!any) {
        if (crashed) SDL_RemovePath(file_.c_str());
        return false;
    }
    if (crashed) {
        LOG_WARN("Mods: the last start did not finish");
        off_ = ask();
        if (off_) LOG_INFO("Mods: off for this run");
    }
    static constexpr char kText[] = "GT3: Race Edition is starting with mods on.\n";
    if (off_) SDL_RemovePath(file_.c_str());
    else waiting_ = write_host_file(file_, {reinterpret_cast<const u8*>(kText), sizeof kText - 1});
    return off_;
}

void ModGuard::home(double dt, bool busy) {
    if (!waiting_) return;
    t_ = busy ? 0 : t_ + dt;
    if (t_ > 5) end();
}

void ModGuard::end() {
    if (!waiting_) return;
    waiting_ = false;
    SDL_RemovePath(file_.c_str());
}

} // namespace gt3r
