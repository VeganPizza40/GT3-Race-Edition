#include "net/mod_ledger.h"

#include "base/config.h"
#include "formats/json.h"

#include <algorithm>
#include <cstdlib>

namespace gt3r::net {

std::string write_ledger(const LedgerEntry& e) {
    std::string s = e.version;
    std::replace(s.begin(), s.end(), '/', '-');
    for (const std::string& f : e.folders) s += "/" + f;
    return s;
}

std::optional<LedgerEntry> read_ledger(std::string_view line) {
    LedgerEntry e;
    size_t at = line.find('/');
    if (at == std::string_view::npos) return std::nullopt;
    e.version = std::string(line.substr(0, at));
    while (at != std::string_view::npos) {
        const size_t next = line.find('/', at + 1);
        const std::string f(line.substr(at + 1, next == std::string_view::npos ? next : next - at - 1));
        if (f.empty() || f == "." || f == ".." || f.find('\\') != std::string::npos) return std::nullopt;
        e.folders.push_back(f);
        at = next;
    }
    return e;
}

std::map<std::string, LedgerEntry> read_manager_state(std::string_view text) {
    std::map<std::string, LedgerEntry> out;
    try {
        const json::Value v = json::Value::parse(text);
        for (const auto& [key, m] : v["mods"].members()) {
            LedgerEntry e;
            e.version = m["current"]["version"].string();
            for (const json::Value& f : m["current"]["folders"].items())
                if (const std::string id = f["id"].string(); !id.empty()) e.folders.push_back(id);
            if (!e.folders.empty()) out[key] = std::move(e);
        }
    } catch (const std::exception&) {
        return {};
    }
    return out;
}

bool newer_version(std::string_view a, std::string_view than) {
    auto numbers = [](std::string_view s) {
        std::vector<int> out;
        size_t i = 0;
        while (i < s.size()) {
            if (s[i] < '0' || s[i] > '9') { ++i; continue; }
            int n = 0;
            for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) n = std::min(n * 10 + (s[i] - '0'), 100'000'000);
            out.push_back(n);
        }
        return out;
    };
    std::vector<int> x = numbers(a), y = numbers(than);
    if (x.empty() || y.empty()) return false;
    x.resize(std::max(x.size(), y.size())), y.resize(x.size());
    return x > y;
}

ModLedger::ModLedger(const IniDocument& config, std::map<std::string, LedgerEntry> manager, std::vector<InstalledMod> mods)
    : known_(std::move(manager)), mods_(std::move(mods)) {
    if (const IniDocument::Section* s = config.find("modshop"))
        for (const auto& [key, line] : s->entries)
            if (std::optional<LedgerEntry> e = read_ledger(line)) known_[key] = std::move(*e);
    for (size_t i = 0; i < mods_.size(); ++i) {
        by_folder_[mods_[i].folder] = i;
        if (const std::string n = plain_name(mods_[i].name); !n.empty()) by_name_.emplace((mods_[i].course ? "t" : "c") + n, i);
    }
}

std::optional<FoundMod> ModLedger::find(const SiteMod& m) const {
    if (const auto it = known_.find(m.key()); it != known_.end()) {
        FoundMod f;
        for (const std::string& id : it->second.folders)
            if (by_folder_.count(id)) f.folders.push_back(id);
        if (!f.folders.empty()) {
            f.version = it->second.version;
            f.update = f.version != m.version;
            return f;
        }
    }
    const auto it = by_name_.find((m.track ? "t" : "c") + plain_name(m.name));
    if (it == by_name_.end()) return std::nullopt;
    const InstalledMod& i = mods_[it->second];
    return FoundMod{i.version, {i.folder}, newer_version(m.version, i.version)};
}

} // namespace gt3r::net
