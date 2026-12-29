#include "app/mod_shop.h"

#include "app/app.h"
#include "base/config.h"
#include "base/file.h"
#include "base/log.h"
#include "race/course_ahead.h"
#include "vfs/mod_archive.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>

namespace gt3r {

// Reading the archive, then unpacking it, on a thread.
struct ModShop::Unpack {
    enum class Stage { Reading, Planned, Installing, Done, Failed };
    std::atomic<Stage> stage{Stage::Reading};
    std::thread thread;
    std::unique_ptr<ZipArchive> zip;
    std::optional<ModArchivePlan> plan;
    ModInstallProgress progress;
    std::string error;

    ~Unpack() {
        if (thread.joinable()) thread.join();
    }
    void read(const std::string& file, const std::string& name, const std::string& mods_dir) {
        thread = std::thread([this, file, name, mods_dir] {
            zip = ZipArchive::open(file, &error);
            if (zip) plan = plan_mod_install(*zip, name, mods_dir, &error);
            stage.store(plan ? Stage::Planned : Stage::Failed, std::memory_order_release);
        });
    }
    void install(const std::string& mods_dir, const std::string& staging) {
        thread.join();
        stage = Stage::Installing;
        thread = std::thread([this, mods_dir, staging] {
            const bool ok = install_mod_archive(*zip, *plan, mods_dir, staging, &progress, &error);
            stage.store(ok ? Stage::Done : Stage::Failed, std::memory_order_release);
        });
    }
};

namespace {
std::unique_ptr<ModShop> g_shop;
std::string staging_dir(App& app) { return app.data_dir() + ".mod-shop-install"; }
} // namespace

ModShop& mod_shop() {
    if (!g_shop) g_shop = std::make_unique<ModShop>();
    return *g_shop;
}
void close_mod_shop() { g_shop.reset(); }

ModShop::~ModShop() = default;

std::string ModShop::download_file(App& app) { return app.data_dir() + ".mod-shop-download.zip"; }

float ModShop::unpacked() const {
    if (!unpack_ || !unpack_->progress.total) return 0;
    return float(double(unpack_->progress.done) / double(unpack_->progress.total));
}

void ModShop::install(App& app, const net::SiteMod& m) {
    if (step_ != Step::None) return;
    const std::optional<net::FoundMod> have = find(app, m);
    had_ = have ? have->folders : std::vector<std::string>{};
    busy_ = m, step_ = Step::Downloading;
    say("", false);
    LOG_INFO("Mod Shop: downloading %s (version %lld, %llu bytes)", m.key().c_str(), static_cast<long long>(m.id), static_cast<unsigned long long>(m.size));
    download_ = std::make_unique<net::ModDownload>(m, download_file(app));
}

void ModShop::cancel() {
    if (step_ == Step::Downloading && download_) download_->cancel();
}

void ModShop::answer(App& app, bool yes) {
    if (replaces_.empty() || !unpack_) return;
    replaces_.clear();
    if (yes) return unpack_->install(app.mods_dir(), staging_dir(app));
    unpack_.reset(), download_.reset(), busy_.reset();
    step_ = Step::None;
}

void ModShop::poll(App& app) {
    if (step_ == Step::Downloading) {
        if (download_->stage() == net::ModDownload::Stage::Loading) return;
        if (download_->stage() == net::ModDownload::Stage::Failed) {
            if (!download_->cancelled()) {
                say(busy_->name + ": " + download_->error(), true);
                LOG_WARN("Mod Shop: %s: %s", busy_->key().c_str(), download_->error().c_str());
            }
            download_.reset(), busy_.reset();
            step_ = Step::None;
            return;
        }
        step_ = Step::Installing;
        unpack_ = std::make_unique<Unpack>();
        unpack_->read(download_->file(), busy_->slug + ".zip", app.mods_dir());
    }
    if (step_ != Step::Installing || !replaces_.empty()) return;
    switch (unpack_->stage.load(std::memory_order_acquire)) {
    case Unpack::Stage::Reading:
    case Unpack::Stage::Installing: return;
    case Unpack::Stage::Planned:
        for (const ArchiveMod& a : unpack_->plan->mods)
            if (a.replaces && std::find(had_.begin(), had_.end(), a.id) == had_.end())
                replaces_.push_back((a.installed_name.empty() ? a.id : a.installed_name) + (a.installed_version.empty() ? "" : " v" + a.installed_version));
        if (replaces_.empty()) unpack_->install(app.mods_dir(), staging_dir(app));
        return;
    case Unpack::Stage::Done: finish(app); break;
    case Unpack::Stage::Failed:
        say(busy_->name + " could not be installed: " + unpack_->error, true);
        LOG_WARN("Mod Shop: %s: %s", busy_->key().c_str(), unpack_->error.c_str());
        break;
    }
    unpack_.reset(), download_.reset(), busy_.reset();
    step_ = Step::None;
}

void ModShop::finish(App& app) {
    net::LedgerEntry e{busy_->version, {}};
    for (const ArchiveMod& a : unpack_->plan->mods) {
        e.folders.push_back(a.id);
        app.config().set("mods", a.id, "on"); // installing = wanting it
        if (app.vfs() && app.vfs()->mods_section() != "mods" && app.config().get(app.vfs()->mods_section(), a.id))
            app.config().set(app.vfs()->mods_section(), a.id, "on");
    }
    for (const std::string& old : had_) // (the older version's folder under another name)
        if (std::find(e.folders.begin(), e.folders.end(), old) == e.folders.end()) {
            std::string err;
            if (!remove_mod_folder(app.mods_dir(), old, &err)) LOG_WARN("Mod Shop: mods/%s stays: %s", old.c_str(), err.c_str());
        }
    app.config().set("modshop", busy_->key(), net::write_ledger(e));
    app.save_config();
    race::forget_course_ahead(); // (its thread reads through the Vfs)
    app.rescan_mods();
    reread();
    say(busy_->name + (had_.empty() ? " is installed." : " is up to date.") +
            (busy_->track && busy_->game == "gt4r" ? " It joins the track list after a minute or so on the home menu." : ""),
        false);
    LOG_INFO("Mod Shop: installed %s %s", busy_->key().c_str(), busy_->version.c_str());
}

bool ModShop::remove(App& app, const net::SiteMod& m) {
    const std::optional<net::FoundMod> have = find(app, m);
    if (!have) return false;
    race::forget_course_ahead();
    std::string err;
    for (const std::string& f : have->folders) {
        if (!remove_mod_folder(app.mods_dir(), f, &err)) {
            say(m.name + " could not be removed: " + err, true);
            break;
        }
        for (const IniDocument::Section& sec : app.config().sections())
            if (sec.name == "mods" || sec.name.rfind("mods.", 0) == 0) app.config().remove(sec.name, f);
    }
    if (err.empty()) app.config().remove("modshop", m.key()), say(m.name + " is removed.", false);
    app.save_config();
    app.rescan_mods();
    reread();
    return err.empty();
}

void ModShop::forget(App& app, const std::string& folder) {
    if (const IniDocument::Section* s = app.config().find("modshop")) {
        std::vector<std::string> gone;
        for (const auto& [key, line] : s->entries)
            if (const auto e = net::read_ledger(line); e && std::find(e->folders.begin(), e->folders.end(), folder) != e->folders.end() && e->folders.size() == 1)
                gone.push_back(key);
        for (const std::string& k : gone) app.config().remove("modshop", k);
    }
    reread();
}

std::optional<net::FoundMod> ModShop::find(App& app, const net::SiteMod& m) {
    if (!ledger_) {
        std::map<std::string, net::LedgerEntry> manager;
        // (GT Mod Manager keeps its list in a hidden folder beside the mods folder)
        std::vector<std::string> dirs;
        SDL_EnumerateDirectory(app.data_dir().c_str(), [](void* to, const char*, const char* name) {
            if (std::string_view(name).rfind(".gtmodmanager-", 0) == 0) static_cast<std::vector<std::string>*>(to)->push_back(name);
            return SDL_ENUM_CONTINUE;
        }, &dirs);
        for (const std::string& d : dirs)
            if (const std::optional<Bytes> b = read_host_file(app.data_dir() + d + "/state.json"); b && b->size() < (8u << 20))
                manager.merge(net::read_manager_state({reinterpret_cast<const char*>(b->data()), b->size()}));
        std::vector<net::InstalledMod> mods;
        if (app.vfs())
            for (const ModInfo& i : app.vfs()->player_mods()) mods.push_back({i.id, i.name, i.version, !i.courses.empty()});
        ledger_.emplace(app.config(), std::move(manager), std::move(mods));
    }
    return ledger_->find(m);
}

} // namespace gt3r
