#pragma once

// Which of gtmods.site's mods are in the mods folder, and whether the site has a newer version. Known from three places:
//  - config.ini's [modshop]: what the Mod Shop installed, "<game>-<slug> = <version>/<folder>/<folder>...";
//  - GT Mod Manager's own list beside the mods folder (.gtmodmanager-*/state.json), read only;
//  - else a mod in the folder with the same name (mod.ini), its version compared as numbers.

#include "net/mod_site.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gt3r {
class IniDocument;
}

namespace gt3r::net {

struct LedgerEntry {
    std::string version;
    std::vector<std::string> folders;
};
struct InstalledMod { // one in the mods folder
    std::string folder, name, version;
    bool course = false;
};
struct FoundMod {
    std::string version; // the installed one; "" unknown
    std::vector<std::string> folders;
    bool update = false; // the site has another version
};

std::string write_ledger(const LedgerEntry& e);
std::optional<LedgerEntry> read_ledger(std::string_view line);
// GT Mod Manager's state.json, by "<game>-<slug>"; empty when it cannot be read.
std::map<std::string, LedgerEntry> read_manager_state(std::string_view json);
// "1.10" is newer than "1.9"; false when either has no number.
bool newer_version(std::string_view a, std::string_view than);

class ModLedger {
public:
    // `manager`: read_manager_state's (several folders' merged).
    ModLedger(const IniDocument& config, std::map<std::string, LedgerEntry> manager, std::vector<InstalledMod> mods);
    std::optional<FoundMod> find(const SiteMod& m) const;

private:
    std::map<std::string, LedgerEntry> known_;
    std::vector<InstalledMod> mods_;
    std::map<std::string, size_t> by_folder_, by_name_;
};

} // namespace gt3r::net
