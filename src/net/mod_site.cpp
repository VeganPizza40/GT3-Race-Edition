#include "net/mod_site.h"

#include "base/file.h"
#include "base/log.h"
#include "base/sha256.h"
#include "formats/json.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace gt3r::net {

namespace {

constexpr size_t kMaxList = 8u << 20, kMaxPicture = 12u << 20;
constexpr int kMaxPages = 100;       // of 50
constexpr u64 kFresh = 10 * 60'000;  // ms
constexpr size_t kMaxKept = 96u << 20; // bytes of pictures kept

bool slug_ok(const std::string& s) {
    return !s.empty() && s.size() <= 128 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; });
}
bool hash_ok(const std::string& s) {
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}
void halve(WebPicture& p) {
    const int w = p.width / 2, h = std::max(1, p.height / 2);
    std::vector<u8> to(size_t(w) * size_t(h) * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 4; ++c) {
                const auto at = [&](int sx, int sy) { return int(p.rgba[(size_t(std::min(sy, p.height - 1)) * size_t(p.width) + size_t(sx)) * 4 + size_t(c)]); };
                to[(size_t(y) * size_t(w) + size_t(x)) * 4 + size_t(c)] = u8((at(x * 2, y * 2) + at(x * 2 + 1, y * 2) + at(x * 2, y * 2 + 1) + at(x * 2 + 1, y * 2 + 1) + 2) / 4);
            }
    p = {w, h, std::move(to)};
}
std::string message_of(const WebReply& r) {
    if (!r.error.empty()) return r.error;
    if (r.status == 429) return "The site lets one mod download at a time. Try again in a moment.";
    if (r.status == 404) return "The site no longer has it.";
    if (r.status >= 500) return "The site is not working right now. Try again later.";
    return "The site answered with error " + std::to_string(r.status) + ".";
}

} // namespace

std::string site_text(std::string_view s, size_t most) {
    std::string out;
    bool space = false;
    size_t count = 0;
    for (size_t i = 0; i < s.size() && count < most;) {
        const u8 b = u8(s[i]);
        const size_t n = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 0;
        if (!n || i + n > s.size()) { ++i; continue; }
        u32 c = n == 1 ? b : b & (0xFF >> (n + 1));
        bool good = true;
        for (size_t k = 1; k < n; ++k) good = good && (u8(s[i + k]) & 0xC0) == 0x80, c = c << 6 | (u8(s[i + k]) & 0x3F);
        const std::string_view raw = s.substr(i, good ? n : 1);
        i += good ? n : 1;
        if (!good) continue;
        if (c <= 0x20 || c == 0xA0) { space = !out.empty(); continue; }
        std::string put;
        if ((c > 0x20 && c < 0x7F) || (c > 0xA0 && c < 0x180 && c != 0xAD)) put = raw;
        else if (c == 0x2013 || c == 0x2014 || c == 0x2212 || c == 0x2010 || c == 0x2011) put = "-";
        else if (c == 0x2018 || c == 0x2019) put = "'";
        else if (c == 0x201C || c == 0x201D) put = "\"";
        else if (c == 0x2022) put = "-";
        else if (c == 0x2026) put = "...";
        else continue; // (emoji, zero-width characters, scripts the fonts lack)
        if (space) out += ' ', ++count, space = false;
        out += put, ++count;
    }
    return out;
}

std::string plain_name(std::string_view s) {
    std::string out;
    for (const char c : s)
        if (std::isalnum(u8(c))) out += char(std::tolower(u8(c)));
    return out;
}

std::vector<SiteMod> parse_site_list(std::string_view text, bool track) {
    const json::Value v = json::Value::parse(text);
    if (!v.is_array()) throw FormatError("the mod list is not a list");
    std::vector<SiteMod> out;
    for (const json::Value& e : v.items()) {
        if (e["pcsx2"].boolean()) continue;
        SiteMod m;
        m.id = s64(e["id"].number());
        m.slug = e["slug"].string(), m.game = e["game"].string();
        m.name = site_text(e["name"].string(), 120);
        m.description = site_text(e["description"].string(), 600);
        m.version = site_text(e["version"].string(), 32);
        m.sha256 = e["sha256"].string();
        const double size = e["size_bytes"].number();
        m.size = size > 0 && size < 1e12 ? u64(size) : 0;
        m.downloads = e["downloads"].integer();
        m.track = track;
        if (m.id <= 0 || !slug_ok(m.slug) || (m.game != "gt3r" && m.game != "gt4r") || m.name.empty() || !m.size || !hash_ok(m.sha256)) continue;
        out.push_back(std::move(m));
    }
    return out;
}

SiteDetails parse_site_details(std::string_view text) {
    const json::Value v = json::Value::parse(text);
    SiteDetails d;
    d.user = site_text(v["username"].string(), 60);
    const json::Value& versions = v["versions"];
    for (size_t i = 0; i < versions.size(); ++i) { // (newest first)
        if (i == 0) d.license = site_text(versions[i]["license"].string(), 200);
        if (!d.picture && versions[i]["has_screenshot"].boolean()) d.picture = s64(versions[i]["id"].number());
    }
    return d;
}

void drop_doubles(std::vector<SiteMod>& mods) {
    std::unordered_set<std::string> gt3;
    for (const SiteMod& m : mods)
        if (m.game == "gt3r") gt3.insert((m.track ? "t" : "c") + plain_name(m.name));
    std::erase_if(mods, [&](const SiteMod& m) { return m.game != "gt3r" && gt3.count((m.track ? "t" : "c") + plain_name(m.name)); });
}

std::string ModSite::address() {
    if (const char* t = SDL_getenv("GT3R_MOD_SITE"); t && std::string_view(t).rfind("http://127.0.0.1:", 0) == 0) return t;
    return "https://gtmods.site";
}

ModSite::ModSite() = default;
ModSite::~ModSite() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (list_.joinable()) list_.join();
    for (std::thread& t : fetch_) t.join();
}

void ModSite::load(bool again) {
    if (state() == State::Loading) return;
    if (state() == State::Ready && !again && SDL_GetTicks() - loaded_at_ < kFresh) return;
    if (list_.joinable()) list_.join();
    if (fetch_.empty())
        for (int i = 0; i < 2; ++i) fetch_.emplace_back([this] { run_fetch(); });
    if (again) { // (what did not come is asked for again too)
        std::lock_guard lock(mutex_);
        std::erase_if(got_, [](const auto& g) { return !g.second.ok; });
        std::erase_if(details_, [](const auto& d) { return d.second.user.empty(); });
    }
    loaded_at_ = SDL_GetTicks();
    state_ = State::Loading;
    list_ = std::thread([this] { run_list(); });
}

std::string ModSite::error() const {
    std::lock_guard lock(mutex_);
    return error_;
}
std::vector<SiteMod> ModSite::mods() const {
    std::lock_guard lock(mutex_);
    return mods_;
}

void ModSite::run_list() {
    WebClient web;
    std::vector<SiteMod> all;
    static constexpr struct { const char *game, *category; bool track; } kLists[] = {
        {"gt3r", "tracks", true}, {"gt4r", "tracks", true}, {"gt3r", "cars", false}, {"gt4r", "cars", false}};
    std::string why;
    std::set<s64> seen;
    const bool first = mods().empty();
    auto show = [&] {
        std::vector<SiteMod> list = all;
        drop_doubles(list);
        std::lock_guard lock(mutex_);
        mods_ = std::move(list);
        ++revision_;
    };
    for (const auto& l : kLists) {
        std::string before;
        for (int page = 0; page < kMaxPages && why.empty(); ++page) {
            Bytes body;
            const WebReply r = web.get(address() + "/api/v1/mods?game=" + l.game + "&category=" + l.category + (before.empty() ? "" : "&before=" + before),
                                       body, kMaxList, &stop_);
            if (stop_) return;
            if (!r.ok()) { why = message_of(r); break; }
            try {
                for (SiteMod& m : parse_site_list({reinterpret_cast<const char*>(body.data()), body.size()}, l.track))
                    if (seen.insert(m.id).second) all.push_back(std::move(m));
            } catch (const std::exception& e) {
                LOG_WARN("Mod Shop: %s", e.what());
                why = "The site's answer could not be read.";
                break;
            }
            const auto next = r.headers.find("x-gtmods-next-cursor");
            if (next == r.headers.end() || next->second.empty() || next->second == before || next->second.size() > 18 ||
                !std::all_of(next->second.begin(), next->second.end(), [](char c) { return c >= '0' && c <= '9'; }))
                break;
            before = next->second;
        }
        if (!why.empty()) break;
        if (first) show(); // (what has come, while the rest does)
    }
    if (why.empty()) show();
    LOG_INFO("Mod Shop: %zu mods%s%s", mods().size(), why.empty() ? "" : "; stopped: ", why.c_str());
    {
        std::lock_guard lock(mutex_);
        error_ = why;
    }
    state_.store(why.empty() ? State::Ready : State::Failed, std::memory_order_release);
}

const ModSite::Got* ModSite::want(const std::string& key, const std::string& url) {
    if (const auto it = got_.find(key); it != got_.end()) return &it->second;
    if (running_.count(key)) return nullptr;
    const auto at = std::find(wants_.begin(), wants_.end(), Want{key, {}});
    if (at != wants_.end()) return nullptr;
    wants_.push_front({key, url});
    if (wants_.size() > 24) wants_.pop_back(); // (scrolled past: asked for again when it is back)
    wake_.notify_one();
    return nullptr;
}

std::optional<SiteDetails> ModSite::details(const SiteMod& m) {
    std::lock_guard lock(mutex_);
    if (const auto it = details_.find(m.key()); it != details_.end()) return it->second;
    const Got* g = want("d " + m.key(), address() + "/api/v1/mods/" + m.game + "/" + m.slug);
    if (!g) return std::nullopt;
    SiteDetails d;
    if (g->ok) try {
            d = parse_site_details({reinterpret_cast<const char*>(g->data->data()), g->data->size()});
        } catch (const std::exception& e) {
            LOG_WARN("Mod Shop: %s: %s", m.key().c_str(), e.what());
        }
    return details_[m.key()] = d;
}

ModSite::Picture ModSite::picture(const SiteMod& m, bool full, std::shared_ptr<const WebPicture>& out) {
    const std::optional<SiteDetails> d = details(m);
    if (!d) return Picture::Waiting;
    if (!d->picture) return Picture::None;
    std::lock_guard lock(mutex_);
    const std::string id = std::to_string(d->picture);
    const Got* g = want((full ? "f " : "t ") + id, address() + "/api/v1/versions/" + id + (full ? "/screenshot" : "/thumbnail"));
    if (!g) return Picture::Waiting;
    if (!g->ok) return Picture::None;
    out = g->picture;
    return Picture::Here;
}

void ModSite::run_fetch() {
    WebClient web;
    for (;;) {
        Want w;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [&] { return stop_ || !wants_.empty(); });
            if (stop_) return;
            w = wants_.front();
            wants_.pop_front();
            running_.insert(w.key);
        }
        Bytes body;
        const WebReply r = web.get(w.url, body, kMaxPicture, &stop_);
        Got got{r.ok(), nullptr, nullptr};
        size_t bytes = 0;
        if (w.key[0] == 'd') got.data = std::make_shared<const Bytes>(r.ok() ? std::move(body) : Bytes{});
        else if (r.ok()) {
            WebPicture p = decode_web_picture(body);
            while (p.width > 1400) halve(p);
            got.ok = !p.rgba.empty(), bytes = p.rgba.size();
            got.picture = std::make_shared<const WebPicture>(std::move(p));
        }
        std::lock_guard lock(mutex_);
        running_.erase(w.key);
        if (stop_) return;
        if (kept_ + bytes > kMaxKept) kept_ = 0, std::erase_if(got_, [](const auto& g) { return g.second.picture != nullptr; }); // (those on screen are textures)
        kept_ += bytes;
        got_[w.key] = std::move(got);
        if (!r.ok()) LOG_INFO("Mod Shop: %s: %s", w.key.c_str(), message_of(r).c_str());
    }
}

ModDownload::ModDownload(SiteMod mod, std::string file) : mod_(std::move(mod)), file_(std::move(file)) {
    thread_ = std::thread([this] { run(); });
}
ModDownload::~ModDownload() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    SDL_RemovePath(file_.c_str());
}

void ModDownload::run() {
    auto end = [&](std::string why) {
        error_ = std::move(why);
        if (!error_.empty()) SDL_RemovePath(file_.c_str());
        stage_.store(error_.empty() ? Stage::Done : Stage::Failed, std::memory_order_release);
    };
    SDL_IOStream* out = host_open_write(file_);
    if (!out) return end("The download could not be saved.");
    Sha256 hash;
    bool written = true, big = false;
    WebClient web;
    const WebReply r = web.get(ModSite::address() + "/api/v1/versions/" + std::to_string(mod_.id) + "/download", [&](const u8* p, size_t n) {
        if (n > mod_.size - done_) return big = true, false;
        if (SDL_WriteIO(out, p, n) != n) return written = false;
        hash.update({p, n});
        done_ += n;
        return true;
    }, &stop_);
    if (!SDL_CloseIO(out)) written = false;
    if (stop_) return end("Cancelled.");
    if (!written) return end("The download could not be saved. Is the disk full?");
    if (r.status != 200 && r.status) return end(message_of({r.status, "", {}})); // (an error page's text is not the file)
    if (!big && !r.ok()) return end(message_of(r));
    static constexpr char kHex[] = "0123456789abcdef";
    std::string sum;
    for (const u8 b : hash.finish()) sum += kHex[b >> 4], sum += kHex[b & 15];
    if (big || done_ != mod_.size || sum != mod_.sha256) return end("The file that came is not the one the site lists, so it was not installed. Try again.");
    end("");
}

} // namespace gt3r::net
