// The Mod Shop: the site's list (net/mod_site.h), what is installed (net/mod_ledger.h), its pictures.

#include "test_framework.h"

#include "app/mod_guard.h"
#include "base/config.h"
#include "formats/web_picture.h"
#include "net/mod_ledger.h"
#include "net/mod_site.h"
#include "net/web.h"

#include <filesystem>

#define CHECK_EQ(a, b) CHECK((a) == (b))
#define CHECK_THROWS(x)                      \
    do {                                      \
        bool threw = false;                   \
        try { (void)(x); }                    \
        catch (const std::exception&) { threw = true; } \
        CHECK(threw);                         \
    } while (0)

using namespace gt3r;
using namespace gt3r::net;

namespace {

std::string entry(int id, const char* slug, const char* name, const char* game, const char* more = "") {
    return "{\"id\":" + std::to_string(id) + ",\"slug\":\"" + slug + "\",\"name\":\"" + name + "\",\"game\":\"" + game +
           "\",\"description\":\"A car\",\"size_bytes\":1000,\"version\":\"1.0\",\"downloads\":7,\"sha256\":\"" + std::string(64, 'a') + "\"" + more + "}";
}
SiteMod site(const char* game, const char* slug, const char* name, const char* version, bool track = false) {
    SiteMod m;
    m.id = 1, m.game = game, m.slug = slug, m.name = name, m.version = version, m.track = track;
    return m;
}

} // namespace

TEST(mod_shop_list_parsed) {
    const std::vector<SiteMod> l = parse_site_list("[" + entry(5, "a-car", "A Car", "gt3r") + "," + entry(6, "skin", "Skin", "gt4r", ",\"pcsx2\":true") + "," +
                                                       entry(7, "../up", "Bad slug", "gt3r") + "," + entry(8, "other", "Other game", "specii") + "," +
                                                       entry(9, "nohash", "No hash", "gt3r", ",\"sha256\":\"x\"") + "]", false);
    CHECK(!l.empty());
    CHECK_EQ(l[0].id, 5);
    CHECK_EQ(l[0].key(), std::string("gt3r-a-car"));
    CHECK_EQ(l[0].downloads, 7);
    for (const SiteMod& m : l) CHECK(m.slug == "a-car" || m.slug == "nohash"); // (a repeated key: either value may stand)
    CHECK_THROWS(parse_site_list("{\"error\":\"no\"}", false));
    CHECK_THROWS(parse_site_list("<html>", false));
}

TEST(mod_shop_details_parsed) {
    const SiteDetails d = parse_site_details("{\"username\":\"someone\",\"versions\":[{\"id\":9,\"license\":\"MIT\",\"has_screenshot\":false},{\"id\":4,\"has_screenshot\":true}]}");
    CHECK_EQ(d.user, std::string("someone"));
    CHECK_EQ(d.picture, 4);
    CHECK_EQ(d.license, std::string("MIT"));
    CHECK_EQ(parse_site_details("{}").picture, 0);
}

TEST(mod_shop_same_car_for_both_games_once) {
    std::vector<SiteMod> l = {site("gt4r", "p1", "McLaren P1", "1"), site("gt3r", "p1-b", "Mclaren P1", "2"), site("gt4r", "spa", "Spa", "1", true), site("gt3r", "spa", "Spa", "1")};
    drop_doubles(l);
    CHECK_EQ(l.size(), size_t(3));
    CHECK_EQ(l[0].key(), std::string("gt3r-p1-b"));
    CHECK(l[1].track); // (a car of a track's name is no double)
}

TEST(mod_shop_text_is_one_plain_line) {
    CHECK_EQ(site_text("  a\n\tb \xe2\x80\x94 c\xf0\x9f\x98\x80 \xc3\xa9\xff", 100), std::string("a b - c \xc3\xa9"));
    CHECK_EQ(site_text("abcdef", 3), std::string("abc"));
}

TEST(mod_shop_addresses) {
    CHECK(web_address_allowed("https://gtmods.site/api/v1/mods?game=gt3r"));
    CHECK(web_address_allowed("http://127.0.0.1:8080/x"));
    CHECK(!web_address_allowed("http://gtmods.site/"));
    CHECK(!web_address_allowed("file:///etc/passwd"));
    CHECK(!web_address_allowed("https://a b/"));
    CHECK(!web_address_allowed("https://a/\r\nHost: b"));
}

TEST(mod_shop_ledger_lines) {
    const LedgerEntry e{"1.2/3", {"one", "two mods"}};
    const auto back = read_ledger(write_ledger(e));
    CHECK(back.has_value());
    CHECK_EQ(back->version, std::string("1.2-3"));
    CHECK_EQ(back->folders.size(), size_t(2));
    CHECK_EQ(back->folders[1], std::string("two mods"));
    CHECK(!read_ledger("1.0"));
    CHECK(!read_ledger("1.0/.."));
    CHECK(!read_ledger("1.0/a/"));
    CHECK(newer_version("1.10", "1.9"));
    CHECK(!newer_version("1.0", "1"));
    CHECK(!newer_version("final", "1"));
}

TEST(mod_shop_finds_installed) {
    const IniDocument config = IniDocument::parse("[modshop]\ngt3r-mine = 1.0/mine_car\ngt3r-gone = 1.0/gone_car\n");
    const auto manager = read_manager_state(
        "{\"mods\":{\"gt4r-bathurst\":{\"current\":{\"version\":\"1.1\",\"folders\":[{\"id\":\"Mount\"}]}},\"gt3r-mine\":{\"current\":{\"version\":\"0.5\",\"folders\":[{\"id\":\"mine_car\"}]}}}}");
    CHECK_EQ(manager.size(), size_t(2));
    CHECK(read_manager_state("not json").empty());
    const ModLedger l(config, manager, {{"mine_car", "Mine", "1.0", false}, {"Mount", "Mount Panorama", "1.1", true}, {"byhand", "By-Hand Car", "1.2", false}, {"spa_dir", "Spa", "1", true}});
    const auto mine = l.find(site("gt3r", "mine", "My car", "1.1"));
    CHECK(mine && mine->update && mine->version == "1.0"); // (the shop's own record before the manager's)
    CHECK(!l.find(site("gt3r", "gone", "Gone", "1.0")));
    const auto track = l.find(site("gt4r", "bathurst", "Bathurst", "1.1", true));
    CHECK(track && !track->update && track->folders[0] == "Mount");
    const auto hand = l.find(site("gt3r", "x", "by hand car", "1.10"));
    CHECK(hand && hand->update);
    CHECK(!l.find(site("gt3r", "spa", "Spa", "1"))); // (a car, not that track)
}

TEST(mod_shop_pictures) {
    CHECK(decode_web_picture({}).rgba.empty());
    const Bytes junk(100, 0x41);
    CHECK(decode_web_picture(junk).rgba.empty());
}

TEST(mod_guard_asks_after_a_crash) {
    namespace fs = std::filesystem;
    const std::string file = (fs::temp_directory_path() / "gt3r_mod_guard_test").string();
    fs::remove(file);
    static int asked;
    asked = 0;
    auto yes = +[] { return ++asked, true; };
    {
        ModGuard g;
        CHECK(!g.begin(file, true, yes)); // the first start: nothing to ask
        CHECK_EQ(asked, 0);
        CHECK(fs::exists(file)); // ...and it crashes here
    }
    {
        ModGuard g;
        CHECK(g.begin(file, true, yes));
        CHECK_EQ(asked, 1);
        CHECK(g.off() && !g.allows("a"));
        g.turned("a", true);
        CHECK(g.allows("a") && !g.allows("b"));
        CHECK(!fs::exists(file)); // the start after is a normal one
    }
    {
        ModGuard g;
        CHECK(!g.begin(file, true, yes));
        g.home(4, false), g.home(4, true), g.home(4, false); // (courses still being made: the time starts again)
        CHECK(fs::exists(file));
        g.home(2, false);
        CHECK(!fs::exists(file));
        CHECK(g.allows("b"));
    }
    ModGuard none;
    CHECK(!none.begin(file, false, yes)); // no mods
    CHECK(!none.begin(file, true, nullptr));
    CHECK(!fs::exists(file));
    CHECK_EQ(asked, 1);
}
