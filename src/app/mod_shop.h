#pragma once

// The Mod Shop's work behind its page (app/screen_mod_shop.cpp): the site's list (net/mod_site.h), the one download at a
// time, its installing (vfs/mod_archive.h) and what is installed. It outlives the page: a download goes on while the
// player looks elsewhere, and is installed from the home menu or the shop only, never under a race.

#include "net/mod_ledger.h"
#include "net/mod_site.h"

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace gt3r {

class App;
class Screen;

class ModShop {
public:
    enum class Step { None, Downloading, Installing };

    ~ModShop();
    net::ModSite& site() { return site_; }

    void install(App& app, const net::SiteMod& m);
    void cancel(); // (the download; an archive being unpacked is finished)
    Step step() const { return step_; }
    const net::SiteMod* busy() const { return busy_ ? &*busy_ : nullptr; }
    u64 downloaded() const { return download_ ? download_->done() : 0; }
    float unpacked() const;
    // Folders another mod has that the archive would replace: the page asks, then answer().
    const std::vector<std::string>& replaces() const { return replaces_; }
    void answer(App& app, bool yes);

    // Once a frame, on the home menu and the shop's pages.
    void poll(App& app);
    bool remove(App& app, const net::SiteMod& m);
    void forget(App& app, const std::string& folder); // a mod folder removed elsewhere (the Installed tab)
    std::optional<net::FoundMod> find(App& app, const net::SiteMod& m);
    void reread() { ledger_.reset(), ++revision_; } // the mods folder changed
    int revision() const { return revision_; }

    // The last thing that happened, for the page's bottom line.
    const std::string& message() const { return message_; }
    bool message_bad() const { return bad_; }
    void say(std::string s, bool bad) { message_ = std::move(s), bad_ = bad; }

private:
    struct Unpack;
    void finish(App& app);
    static std::string download_file(App& app);

    net::ModSite site_;
    Step step_ = Step::None;
    std::optional<net::SiteMod> busy_;
    std::unique_ptr<net::ModDownload> download_;
    std::unique_ptr<Unpack> unpack_;
    std::vector<std::string> replaces_;
    std::vector<std::string> had_; // the folders of the version being updated
    std::optional<net::ModLedger> ledger_;
    int revision_ = 0;
    std::string message_;
    bool bad_ = false;
};

ModShop& mod_shop();
void close_mod_shop(); // at the game's end: its threads stop

std::unique_ptr<Screen> make_mod_shop_screen(int tab); // 0 cars, 1 tracks
inline constexpr int kModShopTab = 7;                  // (the home menu's tabs)

} // namespace gt3r
