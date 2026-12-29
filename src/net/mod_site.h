#pragma once

// gtmods.site, the mod manager's site (https://github.com/sxdot/GT-Mod-Manager), as the Mod Shop reads it: its live list
// of cars and tracks, each mod's page data and picture, and its archives. Race Edition hosts nothing: every file comes
// from the site, one download at a time (its rule for one address).
//
// The site: GET /api/v1/mods?game=&category=[&before=] is a JSON list, 50 a page, newest first (x-gtmods-next-cursor: the
// next page's `before`); /api/v1/mods/<game>/<slug> one mod with its uploader and versions; /api/v1/versions/<id>/thumbnail,
// screenshot (JPEG, or PNG) and download (the .zip, whose SHA-256 the list gives).

#include "base/bytes.h"
#include "formats/web_picture.h"
#include "net/web.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace gt3r::net {

struct SiteMod {
    s64 id = 0; // its newest version
    std::string slug, name, game, description, version, sha256;
    bool track = false;
    u64 size = 0;
    int downloads = 0;
    std::string key() const { return game + "-" + slug; } // (as the mod manager's own)
};

// One page of the site's list; entries that are not whole, or that a texture emulator's pack makes (pcsx2), are left out.
// Throws FormatError when it is no list.
std::vector<SiteMod> parse_site_list(std::string_view json, bool track);
struct SiteDetails {
    std::string user, license;
    s64 picture = 0; // the version whose picture it shows; 0: none
};
SiteDetails parse_site_details(std::string_view json);
// A name to compare by: lower case letters and digits only.
std::string plain_name(std::string_view s);
// Text for the menus' fonts: one line, without control, zero-width and symbol characters.
std::string site_text(std::string_view s, size_t most);
// The same mod for both games: GT3's kept.
void drop_doubles(std::vector<SiteMod>& mods);

// The list and pictures, fetched on threads of its own and kept while the game runs.
class ModSite {
public:
    enum class State { Idle, Loading, Ready, Failed };

    ModSite();
    ~ModSite();
    // Fetches the list, unless it is there and younger than ten minutes (or `again`).
    void load(bool again = false);
    State state() const { return state_.load(std::memory_order_acquire); }
    std::string error() const;
    // The list as far as it has come; `revision` changes with it.
    int revision() const { return revision_.load(std::memory_order_acquire); }
    std::vector<SiteMod> mods() const;

    // What a card shows, asked for each frame it is on screen: null until it has come.
    std::optional<SiteDetails> details(const SiteMod& m);
    enum class Picture { Waiting, None, Here };
    // `full`: the whole picture (made at most 1400 wide), else the small one.
    Picture picture(const SiteMod& m, bool full, std::shared_ptr<const WebPicture>& out);

    static std::string address(); // "https://gtmods.site" (GT3R_MOD_SITE=http://127.0.0.1:<port>: the tests' server)
    static std::string page(const SiteMod& m) { return address() + "/mods/" + m.game + "/" + m.slug; }

private:
    struct Want {
        std::string key, url; // key: "d <mod>", "t <id>", "f <id>"
        bool operator==(const Want& o) const { return key == o.key; }
    };
    struct Got {
        bool ok = false;
        std::shared_ptr<const Bytes> data;         // a mod's details
        std::shared_ptr<const WebPicture> picture; // a picture
    };
    void run_list();
    void run_fetch();
    const Got* want(const std::string& key, const std::string& url); // with mutex_ held

    std::atomic<State> state_{State::Idle};
    std::atomic<int> revision_{0};
    std::atomic<bool> stop_{false};
    u64 loaded_at_ = 0;
    std::thread list_;
    std::vector<std::thread> fetch_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::string error_;
    std::vector<SiteMod> mods_;
    std::deque<Want> wants_; // the newest first
    std::set<std::string> running_;
    std::map<std::string, Got> got_;
    size_t kept_ = 0; // bytes of pictures in got_
    std::map<std::string, SiteDetails> details_;
};

// One mod's archive, downloaded to a file and checked against the list's size and SHA-256.
class ModDownload {
public:
    enum class Stage { Loading, Done, Failed };
    ModDownload(SiteMod mod, std::string file);
    ~ModDownload(); // stops it; the file goes
    void cancel() { stop_ = true; }
    Stage stage() const { return stage_.load(std::memory_order_acquire); }
    const SiteMod& mod() const { return mod_; }
    const std::string& file() const { return file_; }
    u64 done() const { return done_.load(std::memory_order_relaxed); }
    bool cancelled() const { return stop_; }
    const std::string& error() const { return error_; } // once Failed

private:
    void run();
    SiteMod mod_;
    std::string file_, error_;
    std::atomic<u64> done_{0};
    std::atomic<bool> stop_{false};
    std::atomic<Stage> stage_{Stage::Loading};
    std::thread thread_;
};

} // namespace gt3r::net
