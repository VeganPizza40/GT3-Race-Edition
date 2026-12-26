// GT4 courses in the game from the player's GT4 disc (gt4_courses.h).

#include "gt4/gt4_courses.h"

#include "base/file.h"
#include "base/log.h"
#include "formats/gs_memory.h"
#include "formats/png_writer.h"
#include "formats/tex1.h"
#include "gt4/course_import.h"
#include "gt4/gt4_cars.h"
#include "gt4r/disc/disc.h"
#include "gt4r/menu/image_pack.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>

namespace gt3r::gt4 {

const std::vector<CourseEntry>& course_list() {
    static const std::vector<CourseEntry> list = {
        {"tsukuba", "tsukuba_gt4", "Tsukuba Circuit"},
        {"suzuka", "suzuka_gt4", "Suzuka Circuit"},
        {"new_fisco", "new_fisco_gt4", "Fuji Speedway 2005"},
        {"fisco", "fisco_gt4", "Fuji Speedway 90's"},
        {"motegi", "motegi_gt4", "Twin Ring Motegi Road Course"},
        {"infineon", "infineon_gt4", "Infineon Raceway Sports Car Course"},
        {"autumn", "autumn_gt4", "Autumn Ring"},
        {"hongkong", "hongkong_gt4", "Hong Kong"},
        {"newyork", "newyork_gt4", "New York"},
        {"seoul", "seoul_gt4", "Seoul Central"},
        {"paris_tarmac", "paris_tarmac_gt4", "Opera Paris"},
        {"montecarlo", "montecarlo_gt4", "Cote d'Azur"},
        {"capri", "capri_gt4", "Costa di Amalfi"},
        {"assisi", "assisi_gt4", "Citta di Aria"},
        // Other layouts of the courses above: the same scenery, GT4's own road and driving lines for each.
        {"r_hongkong", "r_hongkong_gt4", "Hong Kong Reverse", "hongkong"},
        {"r_newyork", "r_newyork_gt4", "New York Reverse", "newyork"},
        {"r_seoul", "r_seoul_gt4", "Seoul Central Reverse", "seoul"},
        {"r_paris_tarmac", "r_paris_tarmac_gt4", "Opera Paris Reverse", "paris_tarmac"},
        {"r_capri", "r_capri_gt4", "Costa di Amalfi Reverse", "capri"},
        {"r_assisi", "r_assisi_gt4", "Citta di Aria Reverse", "assisi"},
        {"r_autumn", "r_autumn_gt4", "Autumn Ring Reverse", "autumn"},
        {"mini", "mini_gt4", "Autumn Ring Mini"},
        {"r_mini", "r_mini_gt4", "Autumn Ring Mini Reverse", "mini"},
        {"suzuka_east", "suzuka_east_gt4", "Suzuka Circuit East Course"},
        {"suzuka_west", "suzuka_west_gt4", "Suzuka Circuit West Course"},
        {"motegi_east", "motegi_east_gt4", "Twin Ring Motegi East Short Course"},
        {"motegi_west", "motegi_west_gt4", "Twin Ring Motegi West Short Course"},
        {"oval", "oval_gt4", "Twin Ring Motegi Super Speedway"},
        {"new_fisco_gt", "new_fisco_gt_gt4", "Fuji Speedway 2005 GT"},
        {"fisco_old", "fisco_old_gt4", "Fuji Speedway 80's"},
        {"infineon_nascar", "infineon_nascar_gt4", "Infineon Raceway Stock Car Course"},
        {"tsukuba_wet", "tsukuba_wet_gt4", "Tsukuba Circuit Wet"},
        // GT4's other circuits (none of them in GT3).
        {"nurburgring", "nurburgring_gt4", "Nurburgring Nordschleife"},
        {"sarthe", "sarthe_gt4", "Circuit de la Sarthe"},
        {"sarthe_old", "sarthe_old_gt4", "Circuit de la Sarthe (no chicanes)", "sarthe"},
        {"highspeedring", "highspeedring_gt4", "High Speed Ring"},
        {"r_highspeedring", "r_highspeedring_gt4", "High Speed Ring Reverse", "highspeedring"},
        {"grandvalley_east", "grandvalley_east_gt4", "Grand Valley East Section"},
        {"r_grandvalley_east", "r_grandvalley_east_gt4", "Grand Valley East Section Reverse", "grandvalley_east"},
        {"yosemite", "yosemite_gt4", "El Capitan"},
        {"r_yosemite", "r_yosemite_gt4", "El Capitan Reverse", "yosemite"},
        {"route5_club", "route5_club_gt4", "Clubman Stage Route 5"},
        {"r_route5_club", "r_route5_club_gt4", "Clubman Stage Route 5 Reverse", "route5_club"},
        {"20r60r", "20r60r_gt4", "Driving Park Beginner Course"},
        {"r_20r60r", "r_20r60r_gt4", "Driving Park Beginner Course Reverse", "20r60r"},
        {"kashiwa", "kashiwa_gt4", "Driving Park Motorland"},
        {"r_kashiwa", "r_kashiwa_gt4", "Driving Park Motorland Reverse", "kashiwa"},
        // GT4's dirt and snow courses: GT3's dirt physics (GT3 has no snow).
        {"grandcanyon", "grandcanyon_gt4", "Grand Canyon", nullptr, true},
        {"r_grandcanyon", "r_grandcanyon_gt4", "Grand Canyon Reverse", "grandcanyon", true},
        {"yosemite_dirt", "yosemite_dirt_gt4", "Cathedral Rocks Trail I", nullptr, true},
        {"r_yosemite_dirt", "r_yosemite_dirt_gt4", "Cathedral Rocks Trail I Reverse", "yosemite_dirt", true},
        {"yosemite_dirt_short", "yosemite_dirt_short_gt4", "Cathedral Rocks Trail II", nullptr, true},
        {"r_yosemite_dirt_short", "r_yosemite_dirt_short_gt4", "Cathedral Rocks Trail II Reverse", "yosemite_dirt_short", true},
        {"paris_rally", "paris_rally_gt4", "George V Paris", nullptr, true},
        {"r_paris_rally", "r_paris_rally_gt4", "George V Paris Reverse", "paris_rally", true},
        {"icerace", "icerace_gt4", "Ice Arena", nullptr, true},
        {"r_icerace", "r_icerace_gt4", "Ice Arena Reverse", "icerace", true},
        {"nursnow", "nursnow_gt4", "Chamonix", nullptr, true},
        {"r_nursnow", "r_nursnow_gt4", "Chamonix Reverse", "nursnow", true},
    };
    return list;
}

namespace {

std::mutex g_mutex; // one course made at a time; the GT4 disc opened once
std::string g_open_path;
std::unique_ptr<gt4r::Disc> g_disc;

gt4r::Disc& open_disc(const std::string& path) {
    if (!g_disc || g_open_path != path) {
        g_disc.reset();
        g_disc = gt4r::Disc::open(path);
        g_open_path = path;
    }
    return *g_disc;
}

std::string game_check(const gt4r::Disc& d) {
    if (d.info().game != gt4r::Game::GT4) return "this is " + std::string(gt4r::game_name(d.info().game)) + ", not Gran Turismo 4";
    return "";
}

const CourseEntry* entry(const std::string& label) {
    for (const CourseEntry& c : course_list())
        if (label == c.label) return &c;
    return nullptr;
}

std::string text_of(const std::optional<Bytes>& b) { return b ? std::string(b->begin(), b->end()) : std::string(); }

} // namespace

Bytes picture_png(Volume& vol, const std::string& path, float aspect) {
    try {
        Bytes data;
        if (const size_t colon = path.find(".gpb:"); colon != std::string::npos) { // a menu pack's picture
            const Volume::Entry* e = vol.find(path.substr(0, colon + 4));
            if (!e) return {};
            const Bytes file = vol.read(*e);
            const gt4r::menu::ImagePack pack = gt4r::menu::ImagePack::parse(file);
            const gt4r::menu::ImagePack::Entry* pe = pack.find(path.substr(colon + 5));
            if (!pe) return {};
            data = pack.read(*pe);
        } else {
            const Volume::Entry* e = vol.find(path);
            if (!e) return {};
            data = vol.read(*e);
        }
        if (!Tex1::is_tex1(data)) return {};
        const Tex1 set = Tex1::parse(data);
        if (set.textures.empty()) return {};
        GsMemory gs;
        set.upload(data, gs);
        const Tex1::Image img = set.decode(gs, 0);
        if (aspect <= 0 || !img.width || !img.height) return encode_png(img.width, img.height, img.rgba);
        u32 w = img.width, h = img.height;
        if (float(w) / float(h) > aspect) w = std::max(1u, u32(float(h) * aspect + 0.5f));
        else h = std::max(1u, u32(float(w) / aspect + 0.5f));
        const u32 x0 = (img.width - w) / 2, y0 = (img.height - h) / 2;
        std::vector<u32> out(size_t(w) * h);
        for (u32 y = 0; y < h; ++y)
            for (u32 x = 0; x < w; ++x) out[size_t(y) * w + x] = img.rgba[size_t(y0 + y) * img.width + x0 + x];
        return encode_png(w, h, out);
    } catch (const std::exception& ex) {
        LOG_WARN("GT4 picture %s: %s", path.c_str(), ex.what());
        return {};
    }
}

DiscCheck check_disc(const std::string& path) {
    DiscCheck c;
    if (path.empty() || !host_path_exists(path)) {
        c.error = "no file at " + path;
        return c;
    }
    try {
        std::lock_guard lock(g_mutex);
        gt4r::Disc& d = open_disc(path);
        c.description = std::string(gt4r::game_name(d.info().game)) + " (" + d.info().serial + " v" + d.info().version + ")";
        c.error = game_check(d);
        if (c.error.empty())
            for (const CourseEntry& e : course_list())
                if (!d.volume().find(std::string("crs/") + e.crs)) c.error = "the disc has no course " + std::string(e.crs);
        c.ok = c.error.empty();
    } catch (const std::exception& e) {
        c.error = e.what();
    }
    return c;
}

namespace {

// What a cached course file was made by and from.
std::string course_key(const std::string& label, const std::string& disc_path, const std::string& cache_dir, std::string* edits_out = nullptr) {
    char want[64];
    std::snprintf(want, sizeof want, "converter %d\n", kConverterVersion);
    // (a line editor's changes: tools' Hong Kong line page; their text is part of the key, so a change makes it again)
    const std::string edits = text_of(read_host_file(cache_dir + "/line_edits/" + label + ".json"));
    if (edits_out) *edits_out = edits;
    return want + std::string("disc ") + disc_path + "\n" + (edits.empty() ? "" : "edits " + edits + "\n");
}
bool course_made(const std::string& label, const std::string& disc_path, const std::string& cache_dir) {
    const std::string out = cache_dir + "/files/" + label;
    return host_path_exists(out) && text_of(read_host_file(out + ".key")) == course_key(label, disc_path, cache_dir);
}

} // namespace

std::string course_file(Vfs& vfs, const std::string& label, const std::string& disc_path, const std::string& cache_dir) {
    const CourseEntry* e = entry(label);
    if (!e) return "";
    const std::string out = cache_dir + "/files/" + label, key_path = out + ".key";
    std::string edits;
    const std::string key = course_key(label, disc_path, cache_dir, &edits);
    std::lock_guard lock(g_mutex);
    if (host_path_exists(out) && text_of(read_host_file(key_path)) == key) return out;
    try {
        const auto t0 = std::chrono::steady_clock::now();
        gt4r::Disc& d = open_disc(disc_path);
        if (const std::string bad = game_check(d); !bad.empty()) throw FormatError(bad);
        // The donor: a GT3 disc course (skies, smoke, lighting, driver sets), Trial Mountain.
        Volume* gt3 = vfs.base();
        const Volume::Entry* donor = nullptr;
        for (const char* dir : {"courses/US/", "courses/", "courses/UK/", "courses/EU/", "courses/JP/"})
            if (gt3 && (donor = gt3->find(std::string(dir) + "trialmt"))) break;
        if (!donor) throw FormatError("the GT3 disc has no Trial Mountain course file");
        const Bytes donor_bytes = gt3->read(*donor);
        ImportOptions opt;
        opt.course_id = 0x5BA40001 + u32(e - course_list().data());
        opt.line_edits = edits;
        if (!edits.empty()) LOG_INFO("GT4 course %s: with the line edits in line_edits/%s.json", label.c_str(), label.c_str());
        ImportStats st;
        const Bytes file = import_course(d.volume(), e->crs, donor_bytes, opt, &st);
        SDL_CreateDirectory((cache_dir + "/files").c_str());
        const std::string tmp = out + ".part";
        if (!write_host_file(tmp, file) || !SDL_RenamePath(tmp.c_str(), out.c_str()) ||
            !write_host_file(key_path, ByteSpan(reinterpret_cast<const u8*>(key.data()), key.size())))
            throw FormatError("cannot write " + out);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        LOG_INFO("GT4 course %s made from the GT4 disc in %.0f ms: %zu bytes, lap %.1f m, %zu segments", label.c_str(), ms, file.size(),
                 double(st.lap), st.segments);
        return out;
    } catch (const std::exception& ex) {
        LOG_ERROR("GT4 course %s: %s", label.c_str(), ex.what());
        return "";
    }
}

std::string course_pictures(const CourseEntry& e, const std::string& disc_path, const std::string& cache_dir) {
    struct Pic {
        const char* field;
        const char* folder;
        const char* suffix;
        float aspect;
    };
    static const Pic pics[] = {{"logo", "crs_logo", "logo", 0}, {"map", "crs_map", "map", 0}, {"icon", "crs_logo", "icon", 0}};
    std::string fields;
    const std::string dir = cache_dir + "/pictures";
    for (const Pic& p : pics) {
        const std::string rel = "pictures/" + std::string(e.label) + "_" + p.suffix + ".png", host = cache_dir + "/" + rel;
        if (!host_path_exists(host) && host_path_exists(disc_path)) {
            try {
                std::lock_guard lock(g_mutex);
                gt4r::Disc& d = open_disc(disc_path);
                Bytes png = game_check(d).empty() ? picture_png(d.volume(), std::string("piece/") + p.folder + "/" + e.crs + ".img", p.aspect) : Bytes();
                if (png.empty() && e.art && game_check(d).empty())
                    png = picture_png(d.volume(), std::string("piece/") + p.folder + "/" + e.art + ".img", p.aspect);
                SDL_CreateDirectory(dir.c_str());
                if (!png.empty() && !write_host_file(host, png)) LOG_WARN("GT4 courses: cannot write %s", host.c_str());
            } catch (const std::exception& ex) {
                LOG_WARN("GT4 course %s pictures: %s", e.label, ex.what());
            }
        }
        if (host_path_exists(host)) fields += std::string(p.field) + " = " + rel + "\n";
    }
    return fields;
}

Bytes game_logo_png(const std::string& disc_path) {
    if (disc_path.empty() || !host_path_exists(disc_path)) return {};
    try {
        std::lock_guard lock(g_mutex);
        gt4r::Disc& d = open_disc(disc_path);
        if (!game_check(d).empty()) return {};
        for (const char* path : {"projects/option/US/OptionRoot.gpb:image/option/GT4logo.png",
                                 "projects/boot/US/EntryRoot.gpb:image/option/GT4logo.png",
                                 "projects/arcade/US/TopRoot.gpb:image/arcade/top/GT4_logo.png"})
            if (Bytes png = picture_png(d.volume(), path); !png.empty()) return png;
    } catch (const std::exception& ex) {
        LOG_WARN("GT4 logo: %s", ex.what());
    }
    return {};
}

bool is_course(const std::string& label) { return entry(label) != nullptr; }

bool course_movie(const std::string& label, const std::string& disc_path,
                  std::function<void(u64 offset, void* out, size_t len)>& read, u64& size) {
    const CourseEntry* e = entry(label);
    if (!e || disc_path.empty()) return false;
    // A disc opened for the videos alone (the courses' one is the converter's, under its lock), kept while a reader has it.
    static std::mutex m;
    static std::weak_ptr<gt4r::Disc> open;
    static std::string open_path;
    std::shared_ptr<gt4r::Disc> d;
    try {
        std::lock_guard lock(m);
        d = open_path == disc_path ? open.lock() : nullptr;
        if (!d) {
            d = std::shared_ptr<gt4r::Disc>(gt4r::Disc::open(disc_path));
            if (!game_check(*d).empty()) return false;
            open = d, open_path = disc_path;
        }
    } catch (const std::exception& ex) {
        LOG_WARN("GT4 course video: %s", ex.what());
        return false;
    }
    const Volume::Entry* v = d->volume().find(std::string("mpeg/main/") + e->crs + ".pss");
    if (!v && e->art) v = d->volume().find(std::string("mpeg/main/") + e->art + ".pss");
    if (!v || v->compressed) return false;
    const Volume::Entry entry_copy = *v;
    size = entry_copy.size;
    read = [d, entry_copy](u64 offset, void* out, size_t len) { d->volume().read_range(entry_copy, offset, out, len); };
    return true;
}

Prebuild::Prebuild(std::shared_ptr<Vfs> vfs, std::string disc_path, std::string cache_dir) : total_(course_list().size() + car_count()) {
    if (!vfs || disc_path.empty() || !host_path_exists(disc_path)) return;
    thread_ = std::thread([this, vfs = std::move(vfs), disc_path = std::move(disc_path), cache_dir = std::move(cache_dir)] {
        const bool cars = !cars_made(cache_dir, disc_path);
        busy_ = cars || std::any_of(course_list().begin(), course_list().end(), [&](const CourseEntry& e) {
            return !course_made(e.label, disc_path, cache_dir);
        });
        bool made = false;
        for (const CourseEntry& e : course_list()) {
            if (stop_) return;
            if (!course_made(e.label, disc_path, cache_dir)) made |= !course_file(*vfs, e.label, disc_path, cache_dir).empty();
            ++done_;
        }
        if (made) ready_ = true;
        if (cars && !stop_) {
            try {
                const size_t before = done_;
                if (make_cars(disc_path, cars_building(cache_dir), {}, [&](size_t done, size_t, const std::string&, const std::string&) {
                        done_ = before + done;
                        return !stop_.load();
                    })) {
                    LOG_INFO("GT4 cars: made from the GT4 disc");
                    ready_ = true;
                }
            } catch (const std::exception& ex) {
                LOG_ERROR("GT4 cars: %s", ex.what());
            }
        }
        busy_ = false;
    });
}

Prebuild::~Prebuild() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

void attach(Vfs& vfs, const std::string& disc_path, const std::string& cache_dir, bool made_only) {
    Vfs::Generated g;
    g.mod_id = "gt4";
    if (!disc_path.empty()) {
        if (!host_path_exists(disc_path)) LOG_WARN("GT4 courses: no GT4 disc at %s (courses made before stay)", disc_path.c_str());
        SDL_CreateDirectory(cache_dir.c_str());
        SDL_CreateDirectory((cache_dir + "/courses").c_str());
        for (const CourseEntry& e : course_list()) {
            const std::string ini = cache_dir + "/courses/" + e.label + ".ini";
            const std::string text = std::string("[course]\nname = ") + e.name + "\nsurface = " + (e.dirt ? "dirt" : "tarmac") + "\n" + course_pictures(e, disc_path, cache_dir);
            if (text_of(read_host_file(ini)) != text && !write_host_file(ini, ByteSpan(reinterpret_cast<const u8*>(text.data()), text.size())))
                continue;
            // a course made before is raced even while the disc is away
            if (!host_path_exists(disc_path) && !host_path_exists(cache_dir + "/files/" + e.label)) continue;
            if (made_only && host_path_exists(disc_path) && !course_made(e.label, disc_path, cache_dir)) continue;
            g.courses.push_back(ini);
            const std::string label = e.label;
            g.files["courses/US/" + label] = [&vfs, label, disc_path, cache_dir] { return course_file(vfs, label, disc_path, cache_dir); };
        }
        LOG_INFO("GT4 courses: %zu from %s", g.courses.size(), disc_path.c_str());
    }
    vfs.set_generated(std::move(g));
}

} // namespace gt3r::gt4
