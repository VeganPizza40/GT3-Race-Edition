#include "formats/model/level_store.h"

#include "base/file.h"
#include "base/log.h"
#include "base/texel_hash.h"
#include "formats/model/simplify.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <type_traits>

namespace gt3r::level_store {

namespace {

constexpr u32 kMagic = 0x4C523347; // "G3RL"
constexpr u32 kVersion = 1;        // of the file and of simplify's work: raise it when either changes
constexpr const char* kSuffix = ".levels";
constexpr u64 kMost = 1024ull << 20, kTrimTo = 768ull << 20;

std::mutex g_mutex;
std::string g_folder;

struct Header {
    u32 magic = kMagic, version = kVersion, vertex = sizeof(scene::Vertex), levels = 0;
    float errors[simplify::kLevels] = {};
    u32 heavy = u32(simplify::kHeavy), pad = 0;
    u64 sum[2] = {0, 0}; // of what follows
};
static_assert(std::is_trivially_copyable_v<Header> && std::is_trivially_copyable_v<scene::Vertex>);

template <class T>
void put(Bytes& b, const T* p, size_t n) {
    const u8* at = reinterpret_cast<const u8*>(p);
    b.insert(b.end(), at, at + n * sizeof(T));
}

struct Reader {
    ByteSpan b;
    size_t at = 0;
    bool ok = true;
    template <class T>
    void take(T* p, size_t n) {
        if (!ok || n > (b.size() - at) / sizeof(T)) return void(ok = false);
        if (n) std::memcpy(p, b.data() + at, n * sizeof(T));
        at += n * sizeof(T);
    }
    u32 count(size_t each) { // (never more than the file can hold)
        u32 n = 0;
        take(&n, 1);
        if (ok && size_t(n) > (b.size() - at) / each) ok = false;
        return ok ? n : 0;
    }
};

} // namespace

void set_folder(std::string folder) {
    std::lock_guard lock(g_mutex);
    g_folder = std::move(folder);
}

Bytes pack(const Levels& levels) {
    Bytes body;
    for (const std::vector<scene::Mesh>& level : levels) {
        const u32 meshes = u32(level.size());
        put(body, &meshes, 1);
        for (const scene::Mesh& m : level) {
            const u32 n[3] = {u32(m.vertices.size()), u32(m.indices.size()), u32(m.primitives.size())};
            put(body, &n[0], 1), put(body, m.vertices.data(), m.vertices.size());
            put(body, &n[1], 1), put(body, m.indices.data(), m.indices.size());
            put(body, &n[2], 1);
            for (const scene::Primitive& p : m.primitives) {
                const u32 r[2] = {p.first_index, p.index_count};
                put(body, r, 2);
            }
        }
    }
    Header h;
    h.levels = u32(levels.size());
    std::copy(std::begin(simplify::kErrors), std::end(simplify::kErrors), h.errors);
    const std::array<u64, 2> sum = bytes_hash(body);
    h.sum[0] = sum[0], h.sum[1] = sum[1];
    Bytes file;
    file.reserve(sizeof(h) + body.size());
    put(file, &h, 1);
    file.insert(file.end(), body.begin(), body.end());
    return file;
}

std::optional<Levels> unpack(ByteSpan file) {
    Header h, want;
    if (file.size() < sizeof(h)) return std::nullopt;
    std::memcpy(&h, file.data(), sizeof(h));
    std::copy(std::begin(simplify::kErrors), std::end(simplify::kErrors), want.errors);
    if (h.magic != want.magic || h.version != want.version || h.vertex != want.vertex || h.heavy != want.heavy ||
        std::memcmp(h.errors, want.errors, sizeof(h.errors)) != 0 || h.levels > 16)
        return std::nullopt;
    Reader r{file.subspan(sizeof(h))};
    if (const std::array<u64, 2> sum = bytes_hash(r.b); sum[0] != h.sum[0] || sum[1] != h.sum[1]) return std::nullopt;
    Levels out(h.levels);
    for (std::vector<scene::Mesh>& level : out) {
        level.resize(r.count(3 * sizeof(u32)));
        for (scene::Mesh& m : level) {
            m.vertices.resize(r.count(sizeof(scene::Vertex)));
            r.take(m.vertices.data(), m.vertices.size());
            m.indices.resize(r.count(sizeof(u32)));
            r.take(m.indices.data(), m.indices.size());
            m.primitives.resize(r.count(2 * sizeof(u32)));
            for (scene::Primitive& p : m.primitives) {
                u32 at[2] = {0, 0};
                r.take(at, 2);
                p.first_index = at[0], p.index_count = at[1];
                if (u64(at[0]) + at[1] > m.indices.size()) r.ok = false;
            }
            for (u32 i : m.indices) r.ok = r.ok && i < m.vertices.size();
            if (!r.ok) return std::nullopt;
        }
    }
    if (!r.ok || r.at != r.b.size()) return std::nullopt;
    return out;
}

void trim(const std::string& folder, u64 keep) {
    std::vector<HostDirEntry> files = host_dir_entries(folder);
    std::erase_if(files, [](const HostDirEntry& e) { return e.dir || !e.name.ends_with(kSuffix); });
    std::sort(files.begin(), files.end(), [](const HostDirEntry& a, const HostDirEntry& b) { return a.mtime < b.mtime; });
    u64 total = 0;
    for (const HostDirEntry& e : files) total += e.size;
    for (const HostDirEntry& e : files) {
        if (total <= keep) break;
        if (host_remove(folder + e.name)) total -= e.size;
    }
}

Levels get(const std::array<u64, 2>& hash, const std::function<Levels()>& make) {
    std::string folder;
    {
        std::lock_guard lock(g_mutex);
        folder = g_folder;
    }
    if (folder.empty()) return make();
    char name[48];
    std::snprintf(name, sizeof(name), "%016llx%016llx", (unsigned long long)hash[0], (unsigned long long)hash[1]);
    const std::string path = folder + name + kSuffix;
    if (host_path_exists(path)) {
        if (const std::optional<Bytes> file = read_host_file(path))
            if (std::optional<Levels> kept = unpack(*file)) return std::move(*kept);
        LOG_WARN("Lighter copies: %s is damaged or old, made again", path.c_str());
    }
    Levels made = make();
    // Written beside it first, so a game closed meanwhile leaves no half of a file under its name.
    static std::atomic<u32> number{0};
    const std::string part = path + "." + std::to_string(number++) + ".part";
    static std::mutex writing; // (one at a time: trim counts whole files)
    std::lock_guard lock(writing);
    host_make_dir(folder);
    if (!write_host_file(part, pack(made)) || !host_rename(part, path)) {
        host_remove(part); // (no room, or a folder that cannot be written: made again next time)
        LOG_WARN("Lighter copies: %s could not be kept", path.c_str());
        return made;
    }
    u64 total = 0;
    for (const HostDirEntry& e : host_dir_entries(folder)) total += e.size;
    if (total > kMost) trim(folder, kTrimTo);
    return made;
}

} // namespace gt3r::level_store
