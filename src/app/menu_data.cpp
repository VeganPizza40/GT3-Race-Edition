#include "app/menu_data.h"

#include "app/app.h"
#include "app/gt_mode_titles.h"
#include "app/online_pickers.h"
#include "base/log.h"
#include "game/data/car_database.h"
#include "game/gt_mode.h"
#include "vfs/vfs.h"

#include <chrono>
#include <future>
#include <system_error>

namespace gt3r {

namespace {

struct State {
    std::weak_ptr<Vfs> vfs;
    std::string lang;
    std::shared_ptr<const MenuData> data;
    std::future<std::shared_ptr<const MenuData>> work;
};
State& state() {
    static State s;
    return s;
}

std::shared_ptr<const MenuData> read_all(const std::shared_ptr<Vfs>& vfs, const std::string& lang) {
    const auto t0 = std::chrono::steady_clock::now();
    auto d = std::make_shared<MenuData>();
    auto gt = std::make_shared<game::GtData>();
    if (gt->load(*vfs)) d->gt = gt;
    else LOG_WARN("Menus: GT mode data: %s", gt->error().c_str());
    try {
        d->titles = game_menu_titles(*vfs, lang);
    } catch (const std::exception& e) {
        LOG_WARN("Menus: the races' titles: %s", e.what());
    }
    try {
        d->art = PickerArt::read(*vfs, lang);
    } catch (const std::exception& e) {
        LOG_WARN("Menus: the pickers' pictures: %s", e.what());
    }
    LOG_INFO("Menus: pages' data read in %.0f ms",
             std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    return d;
}

bool current(App& app) {
    State& s = state();
    return s.vfs.lock().get() == app.vfs() && s.lang == app.language();
}

} // namespace

void warm_menu_data(App& app) {
    State& s = state();
    if (!app.vfs() || ((s.data || s.work.valid()) && current(app))) return;
    if (s.work.valid()) s.work.wait();
    // (The car list here first: its mods' names and classes are this thread's to set.)
    if (data::CarDatabase db; !db.load(*app.vfs())) return;
    std::shared_ptr<Vfs> vfs = app.vfs()->shared_from_this();
    s = {};
    s.vfs = vfs, s.lang = app.language();
    try {
        s.work = std::async(std::launch::async, [vfs, lang = s.lang] { return read_all(vfs, lang); });
    } catch (const std::system_error&) { // (no thread to give: menu_data reads it)
    }
}

std::shared_ptr<const MenuData> menu_data(App& app) {
    State& s = state();
    if (s.work.valid()) s.data = s.work.get();
    if (!s.data || !current(app)) {
        s.data = read_all(app.vfs()->shared_from_this(), app.language());
        s.vfs = app.vfs()->weak_from_this(), s.lang = app.language();
    }
    return s.data;
}

void forget_menu_data() {
    State& s = state();
    if (s.work.valid()) s.work.wait();
    s = {};
    data::CarDatabase::forget_shared();
}

} // namespace gt3r
