#include "vfs/vfs.h"
#include "formats/pcsx2_textures.h"

#include "base/config.h"
#include "base/log.h"
#include "disc/disc.h"
#include "platform/ios_files.h"
#include "render/mod_shader_source.h"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <set>

namespace gt3r {

std::string normalize_vfs_path(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) {
        if (c == '\\') c = '/';
        if (c == '/' && (out.empty() || out.back() == '/')) continue;
        out.push_back(c);
    }
    return out;
}

Vfs::Vfs(Volume* base) : base_(base) {}

void Vfs::set_wheel_dirs(WheelDirs dirs) {
    wheel_dirs_ = std::move(dirs);
    rebuild_index();
}

std::vector<std::string> list_host_dir(const std::string& dir) {
    std::vector<std::string> out;
    SDL_EnumerateDirectory(
        dir.c_str(),
        [](void* user, const char*, const char* name) {
            static_cast<std::vector<std::string>*>(user)->push_back(name);
            return SDL_ENUM_CONTINUE;
        },
        &out);
    std::sort(out.begin(), out.end());
    return out;
}

namespace {

void collect_files(const std::string& root, const std::string& rel, std::vector<std::string>& out, int depth) {
    if (depth > 16) return;
    for (const std::string& name : list_host_dir(rel.empty() ? root : root + "/" + rel)) {
        std::string child = rel.empty() ? name : rel + "/" + name;
        if (host_is_directory(root + "/" + child))
            collect_files(root, child, out, depth + 1);
        else
            out.push_back(child);
    }
}

// mod.ini's [shader] passes (file names in shaders/, in the order drawn, separated by commas) and [shader.parameters]
// (name = number). True when it lists the passes: then only those are drawn.
bool read_mod_shaders(const IniDocument& ini, const std::string& root, ModInfo& mod) {
    if (const IniDocument::Section* params = ini.find("shader.parameters")) {
        for (const auto& [key, value] : params->entries) {
            const std::string name(trim(key));
            const std::string text(trim(value));
            char* end = nullptr;
            const float v = std::strtof(text.c_str(), &end);
            if (!render::mod_shader_param_name_ok(name) || end == text.c_str() || !std::isfinite(v)) {
                LOG_WARN("Mod %s: shader parameter '%s = %s' left out (a name of letters, digits and _, and a number)",
                         mod.id.c_str(), name.c_str(), text.c_str());
                continue;
            }
            if (mod.shader_params.size() == size_t(render::kModShaderMaxParams)) {
                LOG_WARN("Mod %s: more than %d shader parameters; '%s' left out", mod.id.c_str(), render::kModShaderMaxParams,
                         name.c_str());
                continue;
            }
            mod.shader_params.emplace_back(name, v);
        }
    }
    std::optional<std::string> list = ini.get("shader", "passes");
    if (!list) return false;
    for (const char* comment : {" ;", "\t;", " #", "\t#"}) // (a comment after the list)
        if (const size_t at = list->find(comment); at != std::string::npos) list->erase(at);
    for (std::string_view item : split(*list, ',')) {
        const std::string name(trim(item));
        if (name.empty()) continue;
        if (name.find("..") != std::string::npos || name.find(':') != std::string::npos || name[0] == '/' || name[0] == '\\') {
            LOG_WARN("Mod %s: shader pass '%s' left out (a file in shaders/)", mod.id.c_str(), name.c_str());
            continue;
        }
        const std::string path = root + "/shaders/" + name;
        if (!host_path_exists(path)) {
            LOG_WARN("Mod %s: shader pass %s not found", mod.id.c_str(), path.c_str());
            continue;
        }
        mod.shaders.push_back(path);
    }
    return true;
}

} // namespace

bool mod_for_disc(const std::vector<std::string>& discs, std::string_view key, std::string_view serial) {
    const std::string k = to_lower(key), s = to_lower(serial), ss = to_lower(short_serial(serial));
    bool listed = false, any_listed = false;
    for (const std::string& d : discs) {
        std::string n = to_lower(trim(d));
        const bool exclude = !n.empty() && n[0] == '!';
        if (exclude) n = to_lower(trim(std::string_view(n).substr(1)));
        const bool match = n == k || (!s.empty() && (n == s || n == ss));
        if (exclude && match) return false;
        if (!exclude) any_listed = true, listed = listed || match;
    }
    return !any_listed || listed;
}

bool mod_for_gt4_disc(const std::vector<std::string>& discs, std::string_view key, std::string_view serial) {
    // GT4's releases: US, US online test (and Spec II, which adds to its name), Europe, Japan, Korea, China, Asia.
    static constexpr std::string_view kGt4[] = {"scus97328", "scus97436", "sces51719", "scps17001", "scka30001",
                                                "sccs60002", "scaj30006", "scaj30007", "scaj30008"};
    std::vector<std::string> excluded;
    bool gt4 = false;
    for (const std::string& d : discs) {
        std::string n = to_lower(trim(d));
        if (!n.empty() && n[0] == '!') {
            excluded.push_back(d);
            continue;
        }
        std::erase_if(n, [](char c) { return c == '_' || c == '-' || c == '.' || c == ' '; });
        for (std::string_view s : kGt4) gt4 = gt4 || n.rfind(s, 0) == 0;
    }
    return gt4 && mod_for_disc(excluded, key, serial);
}

void Vfs::scan_mods(const std::string& mods_dir, const IniDocument* config) {
    mods_.clear();
    const std::string key = disc_key(), section = mods_section(), serial = base_ ? base_->serial() : std::string();
    std::vector<std::pair<std::string, std::string>> found; // id, folder
    for (const std::string& id : list_host_dir(mods_dir))
        if (made_root_.empty() || id != made_id_) found.emplace_back(id, mods_dir + "/" + id);
    if (!made_root_.empty()) found.emplace_back(made_id_, made_root_);
    for (const auto& [id, root] : found) {
        if (!host_is_directory(root)) continue;
        ModInfo mod;
        mod.id = id;
        mod.root = root;
        mod.made = !made_root_.empty() && id == made_id_;
        mod.name = mod.id;
        mod.pcsx2_folder = root + "/replacements";
        bool shader_list = false;
        if (auto ini = IniDocument::load(root + "/mod.ini")) {
            mod.name = ini->get("mod", "name").value_or(mod.id);
            mod.version = ini->get("mod", "version").value_or("");
            mod.author = ini->get("mod", "author").value_or("");
            mod.description = ini->get("mod", "description").value_or("");
            if (auto folder = ini->get("mod", "pcsx2_folder"); folder && !folder->empty()) {
                const auto slash = mods_dir.find_last_of("/\\");
                const auto parent = slash == std::string::npos ? std::string() : mods_dir.substr(0, slash + 1);
                if (platform::restore_folder_access(*ini, "mod", "pcsx2_folder", parent) && !ini->save(root + "/mod.ini"))
                    LOG_WARN("Could not save %s/mod.ini", root.c_str());
                folder = ini->get("mod", "pcsx2_folder");
                const std::string rel = ini->get("mod", "pcsx2_replacements").value_or("replacements");
                mod.pcsx2_folder = rel == "." ? *folder : *folder + "/" + rel;
            }
            mod.priority = std::atoi(ini->get("mod", "priority").value_or("0").c_str());
            shader_list = read_mod_shaders(*ini, root, mod);
            const std::string discs = ini->get("mod", "discs").value_or("");
            for (std::string_view d : split(discs, ','))
                if (!trim(d).empty()) mod.discs.emplace_back(trim(d));
        }
        mod.for_disc = mod_for_disc(mod.discs, key, serial);
        const bool from_gt4 = !mod.for_disc && mod_for_gt4_disc(mod.discs, key, serial);
        if (from_gt4) mod.for_disc = true;
        if (config && !mod.made) {
            std::optional<std::string> on = config->get(section, mod.id);
            if (!on) on = config->get("mods", mod.id);
            if (on) mod.enabled = to_lower(*on) != "off" && *on != "0";
        }
        std::vector<std::string> files;
        collect_files(root + "/files", "", files, 0);
        for (auto& f : files) mod.files.push_back(normalize_vfs_path(f));
        for (const std::string& name : list_host_dir(root + "/cars"))
            if (name.size() > 4 && to_lower(name.substr(name.size() - 4)) == ".ini") mod.cars.push_back(root + "/cars/" + name);
        for (const std::string& name : list_host_dir(root + "/makers"))
            if (name.size() > 4 && to_lower(name.substr(name.size() - 4)) == ".ini") mod.makers.push_back(root + "/makers/" + name);
        for (const std::string& name : list_host_dir(root + "/courses"))
            if (name.size() > 4 && to_lower(name.substr(name.size() - 4)) == ".ini") mod.courses.push_back(root + "/courses/" + name);
        for (const std::string& name : list_host_dir(root + "/events"))
            if (name.size() > 4 && to_lower(name.substr(name.size() - 4)) == ".ini") mod.events.push_back(root + "/events/" + name);
        for (const std::string& name : list_host_dir(root + "/liveries")) {
            const std::string path = root + "/liveries/" + name;
            if (name.size() > 4 && to_lower(name.substr(name.size() - 4)) == ".ini") mod.liveries.push_back(path);
            else if (host_is_directory(path) && host_path_exists(path + "/livery.ini")) mod.liveries.push_back(path + "/livery.ini");
        }
        std::sort(mod.liveries.begin(), mod.liveries.end());
        for (const std::string& name : list_host_dir(root + "/wheels"))
            if (name.size() > 4 && to_lower(name.substr(name.size() - 4)) == ".ini") mod.wheels.push_back(root + "/wheels/" + name);
        if (mod.shaders.empty() && !shader_list) // (every shaders/*.glsl by name)
            for (const std::string& name : list_host_dir(root + "/shaders"))
                if (name.size() > 5 && to_lower(name.substr(name.size() - 5)) == ".glsl") mod.shaders.push_back(root + "/shaders/" + name);
        if (from_gt4 && (!mod.files.empty() || !mod.events.empty())) {
            LOG_INFO("Mod %s: made for a Gran Turismo 4 disc; its %zu files and %zu events left out", mod.id.c_str(),
                     mod.files.size(), mod.events.size());
            mod.files.clear(), mod.events.clear();
        }
        mod.textures = texture_pack::pictures_in(root + "/textures");
        mod.pcsx2_pictures = texture_pack::pcsx2_pictures_in(mod.pcsx2_folder);
        LOG_INFO("Mod '%s' (%s): %zu files, %zu cars, %zu events, %zu wheels, %zu textures, priority %d, %s",
                 mod.name.c_str(), mod.id.c_str(), mod.files.size(), mod.cars.size(), mod.events.size(),
                 mod.wheels.size(), mod.texture_count(), mod.priority,
                 !mod.for_disc ? "for other discs" : mod.enabled ? "enabled" : "disabled");
        mods_.push_back(std::move(mod));
    }
    // Stable order: priority, then id, so load order is deterministic.
    std::sort(mods_.begin(), mods_.end(), [](const ModInfo& a, const ModInfo& b) {
        return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
    });
    rebuild_index();
}

std::vector<ModInfo> Vfs::player_mods() const {
    std::vector<ModInfo> out;
    for (const ModInfo& m : mods_)
        if (!m.made) out.push_back(m);
    return out;
}

std::vector<render::ModShaderPass> Vfs::shader_passes() const {
    std::vector<render::ModShaderPass> out;
    for (const ModInfo& m : mods_) // (sorted by priority, then id)
        if (m.active())
            for (const std::string& path : m.shaders) out.push_back({m.name, path, m.shader_params});
    return out;
}

void Vfs::set_mod_enabled(const std::string& id, bool enabled) {
    for (ModInfo& m : mods_)
        if (m.id == id) m.enabled = enabled;
    rebuild_index();
}

void Vfs::rebuild_index() {
    overrides_.clear();
    override_source_.clear();
    for (const ModInfo& m : mods_) { // ascending priority: later wins
        if (!m.active()) continue;
        for (const std::string& f : m.files) {
            overrides_[f] = m.root + "/files/" + f;
            override_source_[f] = m.id;
        }
    }
    // Mod wheels: their rims as the disc keeps its wheels. A label the disc has stays the disc's (the
    // shop would list it twice); one two mods give is the higher priority's.
    wheels_.clear();
    rims_.clear();
    const std::string& race_dir = wheel_dirs_.race;
    for (const ModInfo& m : mods_) {
        if (!m.active()) continue;
        for (const std::string& f : m.wheels) {
            ModWheelDef d = load_mod_wheel(f, m.id, m.root);
            if (d.error.empty() && base_ && base_->find(race_dir + d.label))
                d.error = "label " + d.label + " is a wheel of the disc";
            for (const std::string* r : {&d.model, &d.menu, &d.race})
                if (const std::string w = disc_rim(*r); d.error.empty() && !w.empty() && !exists(race_dir + w))
                    d.error = "the disc has no wheel " + w;
            wheels_.push_back(std::move(d));
        }
    }
    for (size_t i = 0; i < wheels_.size(); ++i) {
        ModWheelDef& d = wheels_[i];
        if (!d.error.empty()) continue;
        for (size_t j = i + 1; j < wheels_.size(); ++j)
            if (wheels_[j].error.empty() && wheels_[j].label == d.label) {
                d.error = "label " + d.label + " is also " + wheels_[j].mod_id + "'s, which wins";
                break;
            }
        if (!d.error.empty()) continue;
        for (const std::string* dir : {&wheel_dirs_.race, &wheel_dirs_.menu}) {
            const bool race = dir == &wheel_dirs_.race;
            const std::string p = *dir + d.label, from = race ? d.race_file() : d.menu_file();
            override_source_[p] = d.mod_id;
            const std::string w = disc_rim(from);
            if (w.empty() && !d.shape.any()) {
                overrides_[p] = from;
                continue;
            }
            ModRim r;
            r.shape = d.shape;
            if (w.empty()) r.host = from;
            else r.vol = exists(*dir + w) ? *dir + w : race_dir + w; // (a rim with no menus' file: the races')
            rims_[p] = r;
        }
    }
    auto pack = std::make_shared<texture_pack::Pack>();
    // Descending priority: the first file of a name stays. Each picture carries its mod's place
    // in the load order, which decides between a native and a PCSX2 picture of one texture.
    for (auto m = mods_.rbegin(); m != mods_.rend(); ++m) {
        if (!m->active()) continue;
        const size_t priority = size_t(m.base() - mods_.begin());
        for (const auto& [key, path] : m->textures) pack->add_file(key, path, m->id, priority);
        for (const auto& [name, path] : m->pcsx2_pictures) pack->add_pcsx2_file(name, path, m->id, priority);
    }
    textures_ = pack->size() ? std::move(pack) : nullptr;
}

void Vfs::set_generated(Generated g) {
    std::map<std::string, std::function<std::string()>> files;
    for (auto& [path, fn] : g.files) files[normalize_vfs_path(path)] = std::move(fn);
    g.files = std::move(files);
    generated_ = std::move(g);
}

std::string Vfs::generated_host(const std::string& p) const {
    auto it = generated_.files.find(p);
    return it == generated_.files.end() || overrides_.count(p) ? std::string() : it->second();
}

bool Vfs::exists(const std::string& path) const {
    std::string p = normalize_vfs_path(path);
    return overrides_.count(p) || rims_.count(p) || generated_.files.count(p) || (base_ && base_->find(p));
}

std::optional<Bytes> Vfs::read(const std::string& path) const {
    std::string p = normalize_vfs_path(path);
    if (p == kModCarsList) { // "<mod id>\t<host path>" per line, mods in ascending priority
        std::string text;
        for (const ModInfo& m : mods_)
            if (m.active()) {
                for (const std::string& f : m.makers) text += m.id + "\t" + f + "\n"; // makers first
                for (const std::string& f : m.cars) text += m.id + "\t" + f + "\n";
                for (const std::string& f : m.courses) text += m.id + "\t" + f + "\n";
                for (const std::string& f : m.events) text += m.id + "\t" + f + "\n";
            }
        for (const std::string& f : generated_.courses) text += generated_.mod_id + "\t" + f + "\n";
        return Bytes(text.begin(), text.end());
    }
    if (p == kModWheelsList) {
        std::string text;
        for (const ModWheelDef& d : wheels_) {
            std::string root;
            for (const ModInfo& m : mods_)
                if (m.id == d.mod_id) root = m.root;
            text += d.mod_id + "\t" + d.file + "\t" + root + "\t" + d.error + "\n";
        }
        return Bytes(text.begin(), text.end());
    }
    if (p == kProgramFile) return base_ ? base_->read_program() : std::nullopt;
    if (p == kRegionFile) {
        if (!base_) return std::nullopt;
        std::string key = base_->region_data().to_text();
        return Bytes(key.begin(), key.end());
    }
    if (p == kDiscKeyFile) {
        if (!base_) return std::nullopt;
        std::string key = disc_key();
        return Bytes(key.begin(), key.end());
    }
    if (p == kLanguageFile) {
        if (!base_ && !language_) return std::nullopt;
        std::string code = text::language_code(language());
        return Bytes(code.begin(), code.end());
    }
    if (auto it = overrides_.find(p); it != overrides_.end()) return read_host_file(it->second);
    if (generated_.files.count(p)) {
        const std::string host = generated_host(p);
        return host.empty() ? std::nullopt : read_host_file(host);
    }
    if (auto it = rims_.find(p); it != rims_.end()) {
        std::optional<Bytes> rim = it->second.vol.empty() ? read_host_file(it->second.host) : read(it->second.vol);
        if (rim && it->second.shape.any()) rim = wrap_shaped_rim(*rim, it->second.shape);
        return rim;
    }
    if (base_)
        if (const Volume::Entry* e = base_->find(p)) return base_->read(*e);
    return std::nullopt;
}

std::optional<Vfs::Stream> Vfs::open_stream(const std::string& path) const {
    std::string p = normalize_vfs_path(path);
    if (auto it = overrides_.find(p); it != overrides_.end()) {
        std::shared_ptr<File> file = File::open(it->second);
        if (!file) return std::nullopt;
        Stream s;
        s.size = file->size();
        s.read = [file](u64 off, void* out, size_t len) { file->read_at(off, out, len); };
        return s;
    }
    if (generated_.files.count(p)) {
        const std::string host = generated_host(p);
        std::shared_ptr<File> file = host.empty() ? nullptr : File::open(host);
        if (!file) return std::nullopt;
        Stream s;
        s.size = file->size();
        s.read = [file](u64 off, void* out, size_t len) { file->read_at(off, out, len); };
        return s;
    }
    if (!base_) return std::nullopt;
    const Volume::Entry* e = base_->find(p);
    if (!e) return std::nullopt;
    Stream s;
    s.size = e->size;
    if (!e->compressed) {
        Volume* vol = base_;
        Volume::Entry entry = *e;
        s.read = [vol, entry, keep = weak_from_this().lock()](u64 off, void* out, size_t len) {
            vol->read_range(entry, off, out, len);
        };
    } else {
        auto data = std::make_shared<Bytes>(base_->read(*e));
        s.read = [data](u64 off, void* out, size_t len) {
            if (off > data->size() || data->size() - off < len) throw FormatError("stream read out of range");
            std::memcpy(out, data->data() + off, len);
        };
    }
    return s;
}

std::string Vfs::source_of(const std::string& path) const {
    std::string p = normalize_vfs_path(path);
    if (auto it = override_source_.find(p); it != override_source_.end()) return it->second;
    if (generated_.files.count(p)) return generated_.mod_id;
    return base_ && base_->find(p) ? "disc" : "";
}

std::vector<std::string> Vfs::list_dir(const std::string& dir) const {
    std::string prefix = normalize_vfs_path(dir);
    if (!prefix.empty() && prefix.back() != '/') prefix += '/';
    std::vector<std::string> base_list = base_ ? base_->list_dir(prefix) : std::vector<std::string>{};
    std::set<std::string> dirs, files;
    for (auto& n : base_list) (n.back() == '/' ? dirs : files).insert(n);
    auto add = [&](const std::string& path) {
        std::string rest = path.substr(prefix.size());
        if (auto slash = rest.find('/'); slash != std::string::npos)
            dirs.insert(rest.substr(0, slash + 1));
        else
            files.insert(rest);
    };
    for (auto it = overrides_.lower_bound(prefix); it != overrides_.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
        add(it->first);
    for (auto it = rims_.lower_bound(prefix); it != rims_.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
        add(it->first);
    std::vector<std::string> out(dirs.begin(), dirs.end());
    out.insert(out.end(), files.begin(), files.end());
    return out;
}

RegionData region_data(const std::function<std::optional<Bytes>(const std::string&)>& read) {
    if (std::optional<Bytes> b = read ? read(Vfs::kRegionFile) : std::nullopt)
        if (std::optional<RegionData> r = RegionData::from_text(std::string(b->begin(), b->end()))) return *r;
    return {};
}

Language language_of(const std::function<std::optional<Bytes>(const std::string&)>& read) {
    if (std::optional<Bytes> b = read ? read(Vfs::kLanguageFile) : std::nullopt)
        if (std::optional<Language> l = text::language_from_code(std::string(b->begin(), b->end()))) return *l;
    return region_data(read).default_language();
}

std::string disc_key_of(const std::function<std::optional<Bytes>(const std::string&)>& read) {
    if (std::optional<Bytes> b = read ? read(Vfs::kDiscKeyFile) : std::nullopt; b && !b->empty())
        return std::string(b->begin(), b->end());
    return region_key(region_data(read).region);
}

std::string course_file_path(const Vfs& vfs, std::string_view label) {
    std::string own = vfs.region().course_path(label, vfs.language());
    if (vfs.exists(own)) return own;
    for (const char* dir : {"courses/", "courses/US/", "courses/UK/", "courses/EU/", "courses/JP/"}) {
        std::string p = dir + std::string(label);
        if (vfs.exists(p)) return p;
    }
    return {};
}

} // namespace gt3r
