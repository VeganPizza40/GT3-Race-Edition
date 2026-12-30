// The online lobby's car and course pickers (see online_pickers.h).

#include "app/online_pickers.h"
#include "app/menu_data.h"
#include "race/time_of_day.h"

#include "app/app.h"
#include "app/sport_look.h"
#include "app/ui.h"
#include "base/file.h"
#include "base/frame_clock.h"
#include "base/log.h"
#include "formats/course/ai_lines.h"
#include "formats/course/course_file.h"
#include "formats/course/road.h"
#include "formats/model/car_model.h"
#include "formats/model/wheel_spec.h"
#include "formats/menu/imgs.h"
#include "formats/png_reader.h"
#include "formats/tex1.h"
#include "game/data/car_database.h"
#include "game/race_classes.h"
#include "game/gt_mode_menu.h"
#include "game/gt_mode_mods.h"
#include "game/net_car.h"
#include "gt4/gt4_courses.h"
#include "menu/flow/menu_set.h"
#include "menu/flow/menu_sound.h"
#include "menu/flow/options.h"
#include "net/mod_site.h"
#include "race/backend.h"
#include "race/custom_paints.h"
#include "race/full_grid.h"
#include "race/paint.h"
#include "render/gpu_model.h"
#include "render/showroom.h"
#include "render/view3d.h"
#include "sim/car_spec.h"
#include "video/ipu.h"
#include "vfs/vfs.h"

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace gt3r {

namespace {

std::string ascii(const std::string& s) {
    std::string out;
    for (unsigned char c : s)
        if (c >= 0x20 && c < 0x7F) out += char(c);
    return out;
}

// "ASTON MARTIN" -> "Aston Martin".
std::string title_case(const std::string& s) {
    std::string out = s;
    bool start = true;
    for (char& c : out) {
        c = start ? char(std::toupper(u8(c))) : char(std::tolower(u8(c)));
        start = !std::isalnum(u8(c));
    }
    return out;
}

// The aspect-kept rectangle of an `aspect` (w / h) picture centred in `dst`.
SDL_FRect fit(const SDL_FRect& dst, float aspect) {
    if (aspect <= 0 || dst.h <= 0) return dst;
    SDL_FRect r = dst;
    if (dst.w / dst.h > aspect) r.w = dst.h * aspect;
    else r.h = dst.w / aspect;
    r.x = dst.x + (dst.w - r.w) * 0.5f;
    r.y = dst.y + (dst.h - r.h) * 0.5f;
    return r;
}

// GT3's strip scroll (menus §9.5): centred and still when it fits in 600 units, else
// the focused icon centred within the strip's ends.
float strip_target(int count, int focus, float step, float icon_w) {
    float total = float(count) * step - (step - icon_w);
    if (total <= 600) return 320 - total * 0.5f;
    float x = 320 - (float(focus) * step + icon_w * 0.5f);
    return std::clamp(x, 620 - total, 20.0f);
}

// The focused icon's pulse: 1.0 on a move, falling to 0.5 over 12 frames, repeating.
float pulse(int frames) { return 1.0f - float(frames % 12) / 24.0f; }

void fill_gradient(Ui& ui, float x, float y, float w, float h, Color top, Color bottom, int bands = 24) {
    for (int i = 0; i < bands; ++i) {
        float t = (float(i) + 0.5f) / float(bands);
        auto mix = [&](u8 a, u8 b) { return u8(float(a) + (float(b) - float(a)) * t + 0.5f); };
        float y0 = y + h * float(i) / float(bands), y1 = y + h * float(i + 1) / float(bands);
        ui.fill(x, y0, w, y1 - y0 + 0.5f,
                Color{mix(top.r, bottom.r), mix(top.g, bottom.g), mix(top.b, bottom.b), mix(top.a, bottom.a)});
    }
}

constexpr Color kStripBack{0, 0, 0, 150};

} // namespace

int course_grid_size(const Vfs& vfs, const std::string& course) {
    std::optional<Bytes> f = vfs.read(course_file_path(vfs, course));
    if (!f) return 0;
    try {
        const course::CourseFile cf = course::CourseFile::parse(*f);
        return int(course::Road::parse(cf.section(*f, course::kSlotRoad)).grid.size());
    } catch (const std::exception& e) {
        LOG_WARN("%s's start grid: %s", course.c_str(), e.what());
        return 0;
    }
}

int course_field_size(const Vfs& vfs, const std::string& course) {
    std::optional<Bytes> f = vfs.read(course_file_path(vfs, course));
    if (!f) return 0;
    if (race::full_grid(course)) return kMaxFieldCars; // (its 32 places)
    try {
        const course::CourseFile cf = course::CourseFile::parse(*f);
        const int grid = int(course::Road::parse(cf.section(*f, course::kSlotRoad)).grid.size());
        if (grid <= 0) return 0;
        // Ours: a table past GT3's 8 places is the course's whole grid (a GT4 course's, gt4/course_import.h
        // RoadInput::grid_rows): no bigger field.
        if (grid > 8) return std::min(grid, kMaxFieldCars);
        const ByteSpan lines = cf.section(*f, course::kSlotAiLines);
        bool line = false;
        if (!lines.empty())
            for (const course::AiLine& l : course::AiLines::parse(lines).lines) line = line || !l.points.empty();
        return line ? kMaxFieldCars : std::min(grid, 8);
    } catch (const std::exception& e) {
        LOG_WARN("%s's start grid: %s", course.c_str(), e.what());
        return 0;
    }
}

bool course_has_pit_box(const Vfs& vfs, const std::string& course) {
    const std::optional<Bytes> f = vfs.read(course_file_path(vfs, course));
    if (!f) return false;
    try {
        const ByteSpan lines = course::CourseFile::parse(*f).section(*f, course::kSlotAiLines);
        if (lines.empty()) return false;
        return course::AiLines::parse(lines).has_pit_box();
    } catch (const std::exception& e) {
        LOG_WARN("%s's pit lane: %s", course.c_str(), e.what());
        return false;
    }
}

bool course_own_time(const Vfs& vfs, const std::string& course) {
    const std::optional<Bytes> f = vfs.read(course_file_path(vfs, course));
    return f && race::TimeOfDay::course_fixed(course, *f);
}

void picker_sound(App& app, const char* name) {
    static menu::flow::MenuSounds* sounds = nullptr; // kept for the app's life (like the menus' own)
    static bool tried = false;
    if (!tried && app.vfs()) {
        tried = true;
        sounds = new menu::flow::MenuSounds;
        if (!sounds->load(*app.vfs())) LOG_WARN("online pickers: no menu sound effects");
    }
    if (!sounds || !sounds->loaded()) return;
    sounds->set_enabled(menu::flow::option_value(&app.config(), "menu_se") != "off");
    sounds->play(app.audio().voices(), name);
}

// --- disc art ---

// "ASTON MARTIN", "aston_martin" -> "astonmartin".
std::string maker_key(const std::string& s) {
    std::string out;
    for (char c : s)
        if (std::isalnum(u8(c))) out.push_back(char(std::tolower(u8(c))));
    return out;
}

// The maker's entry in `refs`: by its whole name, else by its first word ("MERCEDES-BENZ").
template <class Map>
const typename Map::mapped_type* find_maker(const Map& refs, const std::string& maker) {
    auto it = refs.find(maker_key(maker));
    if (it == refs.end()) {
        size_t end = maker.find_first_of(" -");
        if (end != std::string::npos) it = refs.find(maker_key(maker.substr(0, end)));
    }
    return it == refs.end() ? nullptr : &it->second;
}

struct PickerArt::Ref {
    int scene = -1, image = -1;
    SDL_FRect uv{0, 0, 1, 1};
    float aspect = 1;
};

struct PickerArt::Art {
    std::vector<std::unique_ptr<menu::flow::MenuSet>> sets;
    std::vector<const menu::MenuScene*> scenes;
    std::map<std::string, Ref> car_icons, course_icons, course_maps, course_logos;
    std::map<std::string, Ref> makers, tuner_logos; // by maker_key()
    std::map<std::string, Ref> class_logos;        // "class_c" ... "class_dirt", "home_garage"
    std::map<std::string, int> maker_region;       // by maker_key(): index into region_flags
    std::vector<Ref> region_flags;
    std::vector<std::string> region_codes; // "ger" (cd/cd_ger)
    Ref reflection;
    video::CoursePreviews previews;
    bool previews_ok = false;
    std::map<std::string, std::string> mod_stills; // a mod course's picture (a PNG's path)
    Ref gt3_logo; // the title screen's
    std::map<std::string, std::string> mod_car_icons; // a mod car's strip picture (a PNG's path; [dealer] icon)
};

PickerArt::PickerArt() = default;

PickerArt::~PickerArt() {
    for (auto& [k, t] : textures_)
        if (t) SDL_DestroyTexture(t);
    for (auto& [k, t] : stills_)
        if (t) SDL_DestroyTexture(t);
    for (auto& [k, t] : mod_icons_)
        if (t) SDL_DestroyTexture(t);
}

void PickerArt::load(App& app) {
    if (loaded_) return;
    loaded_ = true;
    if (app.vfs()) art_ = std::static_pointer_cast<Art>(menu_data(app)->art);
    if (!art_) art_ = std::make_shared<Art>();
}

std::shared_ptr<void> PickerArt::read(Vfs& vfs, std::string lang) {
    auto art = std::make_shared<Art>();
    Art& a = *art;
    menu::flow::FileReader read = menu::flow::vfs_reader(vfs);
    if (!vfs.exists("menu/" + lang + "/arcade1.pmb")) lang = text::language_code(vfs.region().default_language());
    auto ref_of = [](int scene, const menu::Element& e) {
        Ref r;
        r.scene = scene;
        r.image = int(e.image->image);
        const auto& uv = e.image->uv;
        float u0 = std::min({uv[0], uv[2], uv[4], uv[6]}), u1 = std::max({uv[0], uv[2], uv[4], uv[6]});
        float v0 = std::min({uv[1], uv[3], uv[5], uv[7]}), v1 = std::max({uv[1], uv[3], uv[5], uv[7]});
        r.uv = {u0, v0, u1 - u0, v1 - v0};
        r.aspect = e.h > 0 ? e.w / e.h : 1;
        return r;
    };
    // Every image element of a page (all layers), by name.
    auto page = [&](const std::string& set_name, const char* page_name,
                    const std::function<void(const menu::Element&, const Ref&)>& each) {
        menu::flow::MenuSet* set = nullptr;
        for (auto& s : a.sets)
            if (s->name() == set_name) set = s.get();
        if (!set) {
            try {
                a.sets.push_back(std::make_unique<menu::flow::MenuSet>(read, set_name, lang));
                set = a.sets.back().get();
            } catch (const std::exception& e) {
                LOG_WARN("online pickers: menu set %s: %s", set_name.c_str(), e.what());
                return;
            }
        }
        menu::flow::MenuSet::PageRef ref = set->page(page_name);
        if (!ref) {
            LOG_WARN("online pickers: no menu page %s", page_name);
            return;
        }
        int scene = int(a.scenes.size());
        a.scenes.push_back(ref.scene);
        for (const menu::Layer& l : ref.layout().layers)
            for (const menu::Element& e : l.elements)
                if (e.image && e.image->image < ref.scene->images().size()) each(e, ref_of(scene, e));
    };
    auto ends = [](const std::string& s, const char* suffix) {
        size_t n = std::strlen(suffix);
        return s.size() > n && s.compare(s.size() - n, n, suffix) == 0;
    };
    // Arcade car page: "<car>_mini" strip icons; "car" is the showroom's reflection map.
    page("arcade", "ar/select_car", [&](const menu::Element& e, const Ref& r) {
        if (ends(e.name, "_mini")) a.car_icons[e.name.substr(0, e.name.size() - 5)] = r;
        else if (e.name == "car") a.reflection = r;
    });
    // Arcade course page: "<course>_mini" icons, "<course>_logo" logos, "<course>" maps.
    std::map<std::string, Ref> others;
    page("arcade", "ar/select_course", [&](const menu::Element& e, const Ref& r) {
        if (ends(e.name, "_mini")) a.course_icons[e.name.substr(0, e.name.size() - 5)] = r;
        else if (ends(e.name, "_logo")) a.course_logos[e.name.substr(0, e.name.size() - 5)] = r;
        else others[e.name] = r;
    });
    if (data::CarDatabase db; db.load(vfs)) {
        for (const data::ModCourse& c : db.mod_courses()) a.mod_stills[c.label] = c.picture;
        for (const data::ModCar& c : db.mod_cars())
            if (!c.icon.empty()) a.mod_car_icons[c.label] = c.icon;
    }
    for (const auto& [name, r] : others)
        if (a.course_icons.count(name) || a.mod_stills.count(name)) a.course_maps[name] = r;
    // The title screen's GT3 logo (its 400 x 250 element), for the courses without a picture of their own.
    page("arcade", "ar/push_start", [&](const menu::Element& e, const Ref& r) {
        if (a.gt3_logo.scene < 0 && std::fabs(e.w - 400) < 1 && std::fabs(e.h - 250) < 1) a.gt3_logo = r;
    });
    // Arcade class page: "<class>_logo" (250 x 130) per class and the home garage.
    page("arcade", "ar/select_class", [&](const menu::Element& e, const Ref& r) {
        if (ends(e.name, "_logo")) a.class_logos[e.name.substr(0, e.name.size() - 5)] = r;
    });
    // GT Mode's car dealers (gt_mode.mbl): "cd/cd" lists the regions (Japan, USA, Germany,
    // ...), each region page its dealers: item "dealer<n>" links "cd/cd_<region>_<maker>",
    // and its layer (str80, "s_0<n>") holds the maker's logo "logo<n>" (475 x 190); the
    // region page's "flag" is the country's flag.
    page("gt_mode", "cd/cd", [](const menu::Element&, const Ref&) {});
    for (auto& set : a.sets) {
        if (set->name() != "gt_mode") continue;
        menu::flow::MenuSet::PageRef top = set->page("cd/cd");
        if (!top.flow) break;
        for (const menu::MblItem& region : top.flow->items) {
            menu::flow::MenuSet::PageRef rp = set->page(region.link);
            if (!rp || !rp.flow) continue;
            int scene = int(a.scenes.size());
            a.scenes.push_back(rp.scene);
            int ri = int(a.region_flags.size());
            Ref flag;
            for (const menu::Layer& l : rp.layout().layers)
                for (const menu::Element& e : l.elements)
                    if (e.name == "flag" && e.image) flag = ref_of(scene, e);
            a.region_flags.push_back(flag);
            a.region_codes.push_back(region.link.rfind("cd/cd_", 0) == 0 ? region.link.substr(6) : std::string());
            for (const menu::MblItem& it : rp.flow->items) {
                if (it.link.size() <= region.link.size() + 1) continue;
                std::string maker = maker_key(it.link.substr(region.link.size() + 1));
                for (const menu::Layer& l : rp.layout().layers)
                    if (l.name == it.str80)
                        for (const menu::Element& e : l.elements)
                            if (e.name.rfind("logo", 0) == 0 && e.image &&
                                e.image->image < rp.scene->images().size()) {
                                a.makers[maker] = ref_of(scene, e);
                                a.maker_region[maker] = ri;
                            }
            }
        }
    }
    // Makers without a dealer (tuners such as Mines or Spoon): the tune shop's logos
    // (ts/ts, 300 x 100). Only exact names: the shop shows tuners (Nissan's is Nismo's).
    page("gt_mode", "ts/ts", [&](const menu::Element& e, const Ref& r) {
        if (std::fabs(e.w - 300) < 1 && std::fabs(e.h - 100) < 1) a.tuner_logos.emplace(maker_key(e.name), r);
    });
    a.previews_ok = a.previews.load(vfs);
    LOG_INFO("online pickers: %zu car icons, %zu maker logos, %zu course icons, %zu course stills",
             a.car_icons.size(), a.makers.size(), a.course_icons.size(),
             a.previews_ok ? a.previews.entries().size() : size_t(0));
    return art;
}

SDL_Texture* PickerArt::texture(App& app, int scene, int image) {
    auto key = std::make_pair(scene, image);
    if (auto it = textures_.find(key); it != textures_.end()) return it->second;
    SDL_Texture* t = nullptr;
    const menu::MenuImage& img = art_->scenes[size_t(scene)]->images()[size_t(image)];
    if (!img.rgba.empty()) {
        t = SDL_CreateTexture(app.renderer(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, int(img.width),
                              int(img.height));
        if (t) {
            SDL_UpdateTexture(t, nullptr, img.rgba.data(), int(img.width * 4));
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
        }
    }
    textures_[key] = t;
    return t;
}

namespace {

const PickerArt::Image kNoImage{};

template <class Refs>
const typename Refs::mapped_type* lookup(const Refs& refs, const std::string& name) {
    auto it = refs.find(name);
    if (it == refs.end() && !name.empty() && name[0] == '_') it = refs.find(name.substr(1));
    if (it == refs.end()) it = refs.find("_" + name);
    return it == refs.end() ? nullptr : &it->second;
}

} // namespace

bool PickerArt::draw_ref(App& app, const Ref* r, const SDL_FRect& dst, float alpha, float bright) {
    if (!r) return false;
    SDL_Texture* t = texture(app, r->scene, r->image);
    if (!t) return false;
    float tw = 0, th = 0;
    SDL_GetTextureSize(t, &tw, &th);
    SDL_FRect src{r->uv.x * tw, r->uv.y * th, r->uv.w * tw, r->uv.h * th};
    SDL_FRect d = fit(dst, r->aspect);
    SDL_SetTextureAlphaModFloat(t, std::clamp(alpha, 0.0f, 1.0f));
    SDL_SetTextureColorModFloat(t, bright, bright, bright);
    SDL_RenderTexture(app.renderer(), t, &src, &d);
    SDL_SetTextureColorModFloat(t, 1, 1, 1);
    return true;
}

// A mod car's own strip picture ([dealer] icon), read once; null when it has none or it cannot be read.
SDL_Texture* PickerArt::mod_car_icon(App& app, const std::string& car) {
    const auto path = art_->mod_car_icons.find(car);
    if (path == art_->mod_car_icons.end()) return nullptr;
    auto it = mod_icons_.find(car);
    if (it == mod_icons_.end()) {
        SDL_Texture* t = nullptr;
        try {
            if (const std::optional<Bytes> file = read_host_file(path->second)) {
                const PngImage png = decode_png(*file);
                t = SDL_CreateTexture(app.renderer(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, int(png.width),
                                      int(png.height));
                if (t) {
                    SDL_UpdateTexture(t, nullptr, png.rgba.data(), int(png.width) * 4);
                    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
                }
            }
        } catch (const std::exception& e) {
            LOG_WARN("car picture %s: %s", path->second.c_str(), e.what());
        }
        it = mod_icons_.emplace(car, t).first;
    }
    return it->second;
}

bool PickerArt::car_icon(App& app, const std::string& car, const SDL_FRect& dst, float alpha, float bright) {
    load(app);
    if (draw_ref(app, lookup(art_->car_icons, car), dst, alpha, bright)) return true;
    SDL_Texture* t = mod_car_icon(app, car);
    if (!t) return false;
    float tw = 0, th = 0;
    SDL_GetTextureSize(t, &tw, &th);
    const SDL_FRect d = fit(dst, th > 0 ? tw / th : 1);
    SDL_SetTextureAlphaModFloat(t, std::clamp(alpha, 0.0f, 1.0f));
    SDL_SetTextureColorModFloat(t, bright, bright, bright);
    SDL_RenderTexture(app.renderer(), t, nullptr, &d);
    SDL_SetTextureColorModFloat(t, 1, 1, 1);
    return true;
}

bool PickerArt::has_car_icon(App& app, const std::string& car) {
    load(app);
    return lookup(art_->car_icons, car) != nullptr || mod_car_icon(app, car) != nullptr;
}

bool PickerArt::course_icon(App& app, const std::string& course, const SDL_FRect& dst, float alpha) {
    load(app);
    return draw_ref(app, lookup(art_->course_icons, course), dst, alpha);
}

bool PickerArt::course_map(App& app, const std::string& course, const SDL_FRect& dst, float alpha) {
    load(app);
    return draw_ref(app, lookup(art_->course_maps, course), dst, alpha);
}

bool PickerArt::course_logo(App& app, const std::string& course, const SDL_FRect& dst, float alpha) {
    load(app);
    return draw_ref(app, lookup(art_->course_logos, course), dst, alpha);
}

bool PickerArt::maker_logo(App& app, const std::string& maker, const SDL_FRect& dst, float alpha) {
    load(app);
    const Ref* r = find_maker(art_->makers, maker);
    if (!r)
        if (auto it = art_->tuner_logos.find(maker_key(maker)); it != art_->tuner_logos.end()) r = &it->second;
    return draw_ref(app, r, dst, alpha);
}

int PickerArt::maker_region(App& app, const std::string& maker) {
    load(app);
    const int* r = find_maker(art_->maker_region, maker);
    return r ? *r : -1;
}

std::string PickerArt::region_name(App& app, int region) {
    load(app);
    if (region < 0 || size_t(region) >= art_->region_codes.size()) return {};
    const std::string& c = art_->region_codes[size_t(region)];
    static const std::pair<const char*, const char*> kNames[] = {
        {"jpn", "Japan"}, {"jap", "Japan"}, {"japan", "Japan"}, {"usa", "USA"}, {"us", "USA"}, {"ger", "Germany"},
        {"eng", "United Kingdom"}, {"uk", "United Kingdom"}, {"gbr", "United Kingdom"}, {"fra", "France"}, {"ita", "Italy"},
        {"swe", "Sweden"}, {"kor", "Korea"}, {"aus", "Australia"}, {"nld", "Netherlands"}, {"hol", "Netherlands"},
        {"frc", "France"}, {"itl", "Italy"}, {"bel", "Belgium"}};
    for (const auto& [code, name] : kNames)
        if (c == code) return name;
    std::string up = c;
    for (char& ch : up) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    return up;
}

bool PickerArt::region_flag(App& app, int region, const SDL_FRect& dst, float alpha) {
    load(app);
    if (region < 0 || size_t(region) >= art_->region_flags.size()) return false;
    const Ref& r = art_->region_flags[size_t(region)];
    return r.scene >= 0 && draw_ref(app, &r, dst, alpha);
}

namespace {
// The still of a mod's course that has no picture: GT3's logo (`logo`, the title screen's image, read from the player's
// disc) in the middle of white, 4:3. Its last lines (the A-spec line) are left out, as on the home menu.
video::RgbaImage logo_still(const menu::MenuImage& logo) {
    constexpr int W = 1600, H = 1200, kLogoH = 330;
    video::RgbaImage out{W, H, std::vector<u32>(size_t(W) * H, 0xFFFFFFFFu)};
    const int lw = int(logo.width), lh = std::min(int(logo.height), int(logo.height) * 217 / 250);
    if (lw < 2 || lh < 2 || logo.rgba.size() < size_t(lw) * size_t(lh)) return out;
    const int h = kLogoH, w = h * lw / lh, x0 = (W - w) / 2, y0 = (H - h) / 2;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float fx = std::clamp((float(x) + 0.5f) * float(lw) / float(w) - 0.5f, 0.0f, float(lw - 1));
            const float fy = std::clamp((float(y) + 0.5f) * float(lh) / float(h) - 0.5f, 0.0f, float(lh - 1));
            const int ix = std::min(int(fx), lw - 2), iy = std::min(int(fy), lh - 2);
            const float ax = fx - float(ix), ay = fy - float(iy);
            float on_white[3] = {0, 0, 0};
            for (int k = 0; k < 4; ++k) {
                const u32 c = u32(logo.rgba[size_t(iy + k / 2) * size_t(lw) + size_t(ix + k % 2)]);
                const float share = (k % 2 ? ax : 1 - ax) * (k / 2 ? ay : 1 - ay), al = float(c >> 24) / 255.0f;
                for (int i = 0; i < 3; ++i) on_white[i] += share * (float(c >> (8 * i) & 0xFF) * al + 255.0f * (1 - al));
            }
            u32 o = 0xFF000000u;
            for (int i = 0; i < 3; ++i) o |= u32(std::clamp(on_white[i] + 0.5f, 0.0f, 255.0f)) << (8 * i);
            out.rgba[size_t(y0 + y) * W + size_t(x0 + x)] = o;
        }
    return out;
}
} // namespace

bool PickerArt::course_still(App& app, const std::string& course, const SDL_FRect& dst, bool cover, float alpha) {
    load(app);
    const auto mod = art_->mod_stills.find(course);
    if (!art_->previews_ok && mod == art_->mod_stills.end()) return false;
    auto it = stills_.find(course);
    if (it == stills_.end()) {
        SDL_Texture* t = nullptr;
        video::RgbaImage own;
        if (mod != art_->mod_stills.end() && !mod->second.empty()) {
            try {
                if (const std::optional<Bytes> file = read_host_file(mod->second)) {
                    PngImage png = decode_png(*file);
                    own = {int(png.width), int(png.height), std::move(png.rgba)};
                }
            } catch (const std::exception& e) {
                LOG_WARN("course picture %s: %s", mod->second.c_str(), e.what());
            }
        }
        if (own.rgba.empty() && logo_course(app, course))
            own = logo_still(art_->scenes[size_t(art_->gt3_logo.scene)]->images()[size_t(art_->gt3_logo.image)]);
        const video::RgbaImage* img = !own.rgba.empty() ? &own : art_->previews_ok ? art_->previews.image(course) : nullptr;
        if (img) {
            t = SDL_CreateTexture(app.renderer(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, img->width,
                                  img->height);
            if (t) {
                SDL_UpdateTexture(t, nullptr, img->rgba.data(), img->width * 4);
                SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
                SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
            }
        }
        it = stills_.emplace(course, t).first;
    }
    SDL_Texture* t = it->second;
    if (!t) return false;
    float tw = 0, th = 0;
    SDL_GetTextureSize(t, &tw, &th);
    // The stills are 640 x 448 frames shown at 4:3.
    const float aspect = 4.0f / 3.0f;
    SDL_FRect src{0, 0, tw, th}, d = dst;
    if (cover) {
        float da = dst.w / std::max(dst.h, 1.0f);
        if (da > aspect) { // wider: crop top and bottom
            float h = th * aspect / da;
            src = {0, (th - h) * 0.5f, tw, h};
        } else {
            float w = tw * da / aspect;
            src = {(tw - w) * 0.5f, 0, w, th};
        }
    } else {
        d = fit(dst, aspect);
    }
    SDL_SetTextureAlphaModFloat(t, std::clamp(alpha, 0.0f, 1.0f));
    SDL_RenderTexture(app.renderer(), t, &src, &d);
    return true;
}

bool PickerArt::logo_course(App& app, const std::string& course) {
    load(app);
    const auto mod = art_->mod_stills.find(course);
    // (a GT4 disc course has its video instead)
    return mod != art_->mod_stills.end() && mod->second.empty() && !gt4::is_course(course) && art_->gt3_logo.scene >= 0 &&
           !(art_->previews_ok && art_->previews.image(course));
}

bool PickerArt::gt3_logo(App& app, const SDL_FRect& dst, float alpha) {
    load(app);
    if (art_->gt3_logo.scene < 0) return false;
    Ref r = art_->gt3_logo; // without the A-spec line under it
    r.uv.h *= 217.0f / 250, r.aspect *= 250.0f / 217;
    return draw_ref(app, &r, dst, alpha);
}

bool PickerArt::class_logo(App& app, int cls, const SDL_FRect& dst, float alpha) {
    load(app);
    static const char* const kKeys[] = {"home_garage", "class_c", "class_b", "class_a", "class_s", "class_dirt"};
    if (cls < 0 || cls > 5) return false;
    auto it = art_->class_logos.find(kKeys[cls]);
    return it != art_->class_logos.end() && draw_ref(app, &it->second, dst, alpha);
}

PickerArt::Image PickerArt::reflection_map(App& app) {
    load(app);
    const Ref& r = art_->reflection;
    if (r.scene < 0) return kNoImage;
    const menu::MenuImage& img = art_->scenes[size_t(r.scene)]->images()[size_t(r.image)];
    if (img.rgba.empty()) return kNoImage;
    return {img.width, img.height, &img.rgba};
}

// --- the turning car ---

struct CarTurntable::State {
    render::GpuContext* gpu = nullptr;
    std::unique_ptr<render::View3D> view, mirror;
    std::unique_ptr<render::GpuModel> model;
    float bmin[3]{}, bmax[3]{};
    std::string shown, shown_car; // key of the loaded model, its car label
    std::string want;
    int rest = 0;
    render::ShowroomCamera cam;
    bool cam_tried = false;
    SDL_GPUTexture* env = nullptr;
    bool env_tried = false;
    // The arcade showroom's motion (menus §9.5): yaw spinning up from its start, the
    // distance springing out; `frames` drives the fade-in.
    float yaw = 190, yaw_v = 0, dist = 0.4f, dist_v = 0;
    int frames = 0;
    u64 ticks = 0;
};

CarTurntable::CarTurntable() = default;

CarTurntable::~CarTurntable() {
    if (s_ && s_->env && s_->gpu) SDL_ReleaseGPUTexture(s_->gpu->device(), s_->env);
}

bool CarTurntable::draw(App& app, const SDL_FRect& dst, const data::CarDatabase& db, const PickerCar& car, int paint,
                        PickerArt& art) {
    if (!app.gpu() || !app.vfs() || dst.w < 8 || dst.h < 8) return false;
    if (!s_) s_ = std::make_unique<State>();
    State& s = *s_;
    s.gpu = app.gpu();
    if (!s.cam_tried) {
        s.cam_tried = true;
        if (std::optional<Bytes> f = app.vfs()->read("menu/showroom_single.fbi")) s.cam = render::parse_showroom_camera(*f);
    }
    if (!s.env_tried) {
        s.env_tried = true;
        PickerArt::Image img = art.reflection_map(app);
        if (img.rgba && img.width >= 16 && img.height >= 16) {
            render::Uploader up(app.gpu()->device());
            s.env = up.texture_rgba(img.width, img.height, img.rgba->data(), true);
            if (!up.submit()) s.env = nullptr;
        }
    }
    std::string key = car.label + "#" + std::to_string(paint) + "#" + car.wheel;
    if (key != s.want) {
        s.want = key;
        s.rest = 0;
        if (car.label != s.shown_car) { // a new car: nothing until it has loaded, then the intro
            s.model.reset();
            s.shown.clear();
        }
    }
    // The model loads once the choice has rested (scrolling through the strip stays quick).
    if (s.shown != s.want && ++s.rest >= (s.model ? 3 : 8)) {
        bool new_car = car.label != s.shown_car;
        s.shown = s.want;
        s.shown_car = car.label;
        s.model.reset();
        std::optional<Bytes> file;
        bool menu_model = false;
        if (!car.model.empty()) {
            // Menu cars load menu/cars/<model> (the showroom's own models), the race files as a fallback.
            file = app.vfs()->read("menu/cars/" + car.model);
            menu_model = file.has_value();
            if (!file) file = app.vfs()->read("cars/day/" + car.model);
        }
        if (file) try {
                CarModelOptions opt;
                opt.lod = 0;
                opt.menu_tyres = true;
                opt.paint = paint;
                opt.wheel_spec = race::car_setup_from_database(db, car.label).wheels;
                opt.body_mod = body_mod_for_car(db, car.label, paint, data::CarScene::Menu);
                std::optional<Bytes> wheel_file;
                if (!car.wheel.empty()) wheel_file = app.vfs()->read("wheel/" + car.wheel);
                else if (!opt.body_mod.wheel.empty()) wheel_file = app.vfs()->read("wheel/" + opt.body_mod.wheel);
                if (wheel_file) opt.wheel_override = *wheel_file;
                // A fitted wheel goes on all four; else a mod car's own rear rim, when it has one.
                if (!car.wheel.empty()) opt.body_mod.fit_wheel(car.wheel);
                else if (opt.body_mod.own_rear_wheel() && !opt.body_mod.wheel_rear.empty())
                    if (auto rear = app.vfs()->read("wheel/" + opt.body_mod.wheel_rear))
                        opt.body_mod.rear_rim = std::make_shared<const Bytes>(std::move(*rear));
                // A menu rim with nothing to draw: the race car's.
                if (menu_model && !wheel_file)
                    opt.stand_in_rim = [&app, model = car.model] {
                        return race_rim([&app](const std::string& p) { return app.vfs()->read(p); }, model);
                    };
                if (menu_model) // (a texture pack's picture for the race's tyre)
                    opt.other_tyre = [&app, model = car.model] {
                        return race_tyre([&app](const std::string& p) { return app.vfs()->read(p); }, model);
                    };
                scene::Model m = load_car_model(*file, opt, car.model);
                // Showroom pose: the body rides q (ride height) above the floor, the wheels on it.
                if (auto spec = sim::build_car_spec(db, car.label); spec && spec->axle[0].ride_height > 0) {
                    float q = spec->axle[0].ride_height;
                    for (scene::Mesh& mesh : m.meshes)
                        if (mesh.name.rfind("wheel_", 0) != 0) mesh.transform[13] += q;
                    m.bounds_max[1] += q;
                }
                s.model = std::make_unique<render::GpuModel>(*app.gpu(), m);
                std::copy(m.bounds_min, m.bounds_min + 3, s.bmin);
                std::copy(m.bounds_max, m.bounds_max + 3, s.bmax);
            } catch (const std::exception& e) {
                LOG_WARN("online pickers: car %s: %s", car.label.c_str(), e.what());
            }
        if (new_car) {
            s.yaw = s.cam.valid ? s.cam.key(0x3E) : 190;
            s.yaw_v = 0;
            s.dist = 0.4f, s.dist_v = 0;
            s.frames = 0;
            s.ticks = frame_clock::now_ns();
        }
    }
    if (!s.model) return false;
    // 60 Hz steps of the showroom's integrator: v += a / 60, v -= v c / 60, x += v / 60.
    u64 now = frame_clock::now_ns();
    int steps = std::clamp(int(double(now - s.ticks) / 1e9 * 60.0 + 0.5), 0, 30);
    if (steps > 0) s.ticks = now;
    const float yaw_a = s.cam.valid ? s.cam.key(0x42) : -10, damp = s.cam.valid ? s.cam.key(0x43) : 0.5f;
    for (int i = 0; i < steps; ++i) {
        s.dist_v += (1.0f - s.dist) * 6.0f / 60.0f; // the 2 -> 6 m spring, as a fraction of the framing
        s.dist_v -= s.dist_v * 6.0f / 60.0f;
        s.dist += s.dist_v / 60.0f;
        s.yaw_v += yaw_a / 60.0f;
        s.yaw_v -= s.yaw_v * damp / 60.0f;
        s.yaw += s.yaw_v / 60.0f;
        ++s.frames;
    }
    // Camera: the showroom's elevation and field of view, framed on the car.
    const float d2r = 3.14159265f / 180.0f;
    const float hfov = (s.cam.valid ? s.cam.key(0x4B) : 53.13f) * d2r;
    const float elev = (s.cam.valid ? -s.cam.key(0x3D) : 10.0f) * d2r;
    const float aspect = dst.w / dst.h;
    const float vfov = 2.0f * std::atan(std::tan(hfov * 0.5f) / aspect);
    const float sx = s.bmax[0] - s.bmin[0], sy = s.bmax[1] - s.bmin[1], sz = s.bmax[2] - s.bmin[2];
    const float radius = 0.5f * std::sqrt(sx * sx + sz * sz);
    const float fit_d = std::max(radius / std::tan(hfov * 0.5f), (0.5f * sy + 0.35f * radius) / std::tan(vfov * 0.5f));
    const float dist = std::max(0.5f, fit_d * 1.05f * s.dist);
    const render::Vec3 target{0.5f * (s.bmin[0] + s.bmax[0]), 0.45f * sy + s.bmin[1], 0.5f * (s.bmin[2] + s.bmax[2])};
    const float yaw = s.yaw * d2r;
    const render::Vec3 eye = target + render::Vec3{std::sin(yaw) * std::cos(elev), std::sin(elev),
                                                   std::cos(yaw) * std::cos(elev)} * dist;
    const render::Mat4 view = render::look_at(eye, target, {0, 1, 0});
    const render::Mat4 proj = render::perspective(vfov, aspect, 0.1f, 1000.0f);
    const float fade = std::clamp(float(s.frames - 5) / 40.0f, 0.0f, 1.0f);
    if (fade <= 0) return false;
    if (!s.view) s.view = std::make_unique<render::View3D>(*app.gpu());
    if (!s.mirror) s.mirror = std::make_unique<render::View3D>(*app.gpu());
    SDL_Renderer* r = app.renderer();
    // The floor reflection: the car mirrored about the floor (a rotation, so faces keep their
    // winding), faint, drawn first.
    {
        render::DrawOptions o = s.cam.valid ? render::showroom_options(s.cam, view, true, s.env) : render::DrawOptions{};
        o.clear[0] = o.clear[1] = o.clear[2] = o.clear[3] = 0;
        o.composite_alpha = 0.3f * fade;
        render::DrawItem it{s.model.get(), render::scale({-1, -1, 1}), 0};
        s.mirror->draw(r, dst, view, proj, eye, {it}, o);
        SDL_FlushRenderer(r);
    }
    render::DrawOptions o = s.cam.valid ? render::showroom_options(s.cam, view, false, s.env) : render::DrawOptions{};
    o.clear[0] = o.clear[1] = o.clear[2] = o.clear[3] = 0;
    o.composite_alpha = fade;
    s.view->draw(r, dst, view, proj, eye, {{s.model.get(), {}, 0}}, o);
    SDL_FlushRenderer(r);
    return true;
}

std::string mod_car_suffix(const data::ModCar* m) {
    return " (" + (m && !m->tag.empty() ? m->tag : std::string("mod")) + ")";
}

std::string car_icon_name(const PickerCar& c) {
    if (c.arcade.empty()) return c.label;
    game::GtData::ArcadeCar a;
    a.label = c.arcade;
    return a.image();
}

void add_arcade_cars(App& app, const data::CarDatabase& db, const game::GtData& gd, std::vector<PickerCar>& cars) {
    for (int k = 1; k <= game::kArcadeClasses; ++k) {
        auto list = gd.arcade_classes.find(game::arcade_class_tag(k));
        if (list == gd.arcade_classes.end()) continue;
        for (const game::GtData::ArcadeCar& a : list->second) {
            game::OnlineCar oc = game::online_car_from_arcade(db, a.label, 0);
            const data::Car* c = oc.car.empty() ? nullptr : db.car(oc.car);
            if (!c) continue; // mod cars and labels this region lacks
            std::string model = db.model_of(*c);
            if (model.empty() || !app.vfs()->exists("cars/day/" + model)) continue;
            cars.push_back(PickerCar{c->label, ascii(c->latin_name.empty() ? c->label : c->latin_name), model, -1, false, c->maker, 0,
                                     {}, a.label, k, {}});
        }
    }
}

void assign_car_classes(std::vector<PickerCar>& cars, bool dirt, const std::function<const game::CarFacts&(int)>& facts) {
    std::set<std::string> arcade_bases;
    for (const PickerCar& e : cars)
        if (!e.arcade.empty()) arcade_bases.insert(e.label);
    for (size_t i = 0; i < cars.size(); ++i) {
        PickerCar& e = cars[i];
        const game::CarFacts& f = facts(int(i));
        const bool as_arcade = e.arcade.empty() && e.garage < 0 && !f.arcade_class && arcade_bases.count(e.label);
        e.arcade_class = as_arcade ? 0 : game::car_class(f, dirt);
        e.class_text = game::car_class_text(f, dirt);
    }
}

// --- car picker ---

namespace {

// The car page's strip and paint column (menus §9.5).
constexpr float kStripStep = 55, kStripIconW = 51, kStripIconH = 27, kStripY = 272;
constexpr float kPaintX = 34, kPaintY = 120, kPaintPitch = 20;
constexpr float kTabsY = 24, kTabsH = 18;
// The group pages' tiles: 4 x 4 makers, 3 x 2 classes (the class logos are 250 x 130).
struct Grid {
    int cols, rows;
    float w, h, gap, y0;
    float x0() const { return (Ui::kWidth - (float(cols) * w + float(cols - 1) * gap)) / 2; }
};
constexpr Grid kMakerGrid{4, 4, 148, 56, 6, 48};
constexpr Grid kClassGrid{3, 2, 200, 116, 8, 50};
constexpr Grid kRaceGrid{4, 3, 148, 76, 6, 50}; // (Race Edition: the race classes and themes)
const Grid& view_grid(int view) { return view == CarPicker::kMakers ? kMakerGrid : view == CarPicker::kClasses ? kClassGrid : kRaceGrid; }
// The tiles' stripes by a class's group: road, race, rally, one-make, open; other (no class, the garage).
constexpr Color kTones[] = {{86, 156, 232}, {226, 74, 64}, {236, 150, 48}, {96, 190, 110}, {170, 120, 220}, {120, 124, 136}, {176, 110, 235}};
constexpr int kModTone = 6; // (a mod's cars)
int group_tone(const std::string& group) {
    if (group == "mod") return kModTone;
    const char* g[] = {"road", "race", "rally", "one-make", "open"};
    for (int k = 0; k < 5; ++k)
        if (group == g[k]) return k;
    return 5;
}
constexpr const char* kViewNames[] = {"Makers", "Arcade classes", "Race classes", "Themes"};
constexpr const char* kViewKeys[] = {"makers", "classes", "race_classes", "themes"};
constexpr const char* kViewLower[] = {"makers", "arcade classes", "race classes", "themes"};

} // namespace

CarPicker::CarPicker() = default;
CarPicker::~CarPicker() = default;

std::vector<PaintInfo> CarPicker::paints(App& app, const PickerCar& c) const {
    std::vector<PaintInfo> out;
    const game::GtData* gd = nullptr;
    if (game::GtModeSession* gs = game::gt_mode_session()) gd = &gs->gt().data();
    auto info = [&](u32 id) {
        PaintInfo p;
        p.rgb = gd ? gd->color_rgb(id) : 0x808080;
        std::string n = gd ? ascii(gd->color_name_latin(id)) : "";
        if (!n.empty() && n[0] != '-') p.name = n; // names starting with '-' show nothing (menus §9.5)
        return p;
    };
    if (gd) {
        if (c.garage >= 0) {
            u32 id = gd->color_id(c.label, c.paint);
            if (id != 0xFFFFFFFFu) out.push_back(info(id));
        } else {
            int n = gd->color_count(c.label);
            for (int i = 0; i < n; ++i) out.push_back(info(gd->color_id(c.label, i)));
        }
    } else if (const data::ModCar* m = db_ ? db_->mod_car(c.label) : nullptr; m && !m->paints.empty()) {
        // A mod car's own paints ([paints]), as the race draws them (race::CarColors::add_mod_cars).
        auto byte = [](float v) { return u32(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
        for (size_t i = 0; i < m->paints.size(); ++i)
            if (c.garage < 0 || int(i) == c.paint) {
                const std::array<float, 3>& v = m->paints[i].second;
                out.push_back({byte(v[0]) | byte(v[1]) << 8 | byte(v[2]) << 16, m->paints[i].first});
            }
    } else if (app.vfs()) {
        static race::CarColors colors; // the disc's paint table, when GT Mode data is not loaded
        static bool loaded = colors.load(*app.vfs());
        if (loaded)
            if (const std::vector<u32>* ids = colors.ids(c.model)) {
                if (c.garage >= 0) {
                    if (c.paint >= 0 && size_t(c.paint) < ids->size()) out.push_back({colors.rgb((*ids)[size_t(c.paint)]), ""});
                } else {
                    for (u32 id : *ids) out.push_back({colors.rgb(id), ""});
                }
            }
    }
    if (out.empty()) out.push_back({0x808080, ""});
    // The model's custom colours after the disc's (race/custom_paints.h): paint index disc count + k.
    if (c.garage < 0) {
        std::shared_ptr<const race::CustomPaints> custom = race::custom_paints();
        const std::string key = db_ ? race::paint_key(*db_, c.label, c.model) : c.model; // (a mod car's own list)
        if (custom->disc_count(key) == int(out.size()))
            for (const race::CustomPaint& p : custom->of(key))
                if (p.listed()) out.push_back({p.rgb, p.name});
    }
    return out;
}

// Maker page: the garage first, then the makers by dealer region in GT Mode's order (Japan,
// USA, Germany, ...) and name; makers without a dealer last. Class page: the arcade class
// page's order, classes C, B, A, S, rally cars, then the garage. Only the allowed cars when
// filtering; groups left empty are dropped.
const char* CarPicker::page_key() const { return kViewKeys[std::clamp(view_, 0, kViews - 1)]; }

void CarPicker::set_page(const std::string& key) {
    view_ = kMakers;
    for (int v = 0; v < kViews; ++v)
        if (key == kViewKeys[v]) view_ = v;
}

void CarPicker::step_view(int d) {
    for (int k = 1; k < kViews; ++k) {
        const int v = ((view_ + d * k) % kViews + kViews) % kViews;
        if (offered(v)) {
            view_ = v;
            return;
        }
    }
}

// Race Edition's pages (game/race_classes.h): the race classes in the classes file's order, or the themes then the race
// series (a race car's theme is its series); each tile's line under the name its group, or the classes its cars are in.
// The cars as on the maker page (no arcade class cars); cars without a class, then the garage, last.
// The mods' cars, first on the makers', race classes' and themes' pages: a tile a mod, by its title.
void CarPicker::build_mod_groups(const std::function<bool(size_t)>& listed) {
    const game::RaceClasses& rc = game::race_classes();
    std::map<std::string, std::vector<int>> by;
    for (size_t i = 0; i < cars_->size(); ++i) {
        const PickerCar& c = (*cars_)[i];
        if (c.garage >= 0 || !c.arcade.empty() || !listed(i)) continue;
        if (const game::CarClassEntry* e = rc.car(c.label); e && !e->pack.empty()) by[e->pack].push_back(int(i));
    }
    const size_t first = groups_.size();
    for (auto& [id, cars] : by) groups_.push_back({"", game::group_name(id), std::move(cars), -1, -1, "Mod", kModTone});
    std::stable_sort(groups_.begin() + ptrdiff_t(first), groups_.end(), [](const Group& a, const Group& b) {
        return a.cars.size() != b.cars.size() ? a.cars.size() > b.cars.size() : a.title < b.title; // (the packs, then the single cars)
    });
}

void CarPicker::build_race_groups(const std::function<bool(size_t)>& listed) {
    build_mod_groups(listed);
    const game::RaceClasses& rc = game::race_classes();
    std::map<std::string, std::vector<int>> by;
    std::vector<int> none, garage;
    for (size_t i = 0; i < cars_->size(); ++i) {
        const PickerCar& c = (*cars_)[i];
        if (!listed(i)) continue;
        if (c.garage >= 0) { garage.push_back(int(i)); continue; }
        if (!c.arcade.empty()) continue;
        const game::CarClassEntry* e = rc.car(c.label);
        if (!e) { none.push_back(int(i)); continue; }
        const std::string& key = view_ == kRaceClasses ? e->class_id : e->theme_id;
        if (!game::is_mod_key(key)) by[key].push_back(int(i)); // (a mod's: above)
    }
    auto add = [&](const std::string& key, const std::string& title, const std::string& sub, int tone) {
        auto it = by.find(key);
        if (it == by.end()) return;
        Group g{"", title, std::move(it->second), -1, -1, sub, tone};
        by.erase(it);
        groups_.push_back(std::move(g));
    };
    // "Road S-C": the classes a theme's cars are in, by the classes file's order
    auto span = [&](const std::vector<int>& cars) {
        int lo = 1 << 30, hi = -1;
        for (int i : cars)
            if (const game::CarClassEntry* e = rc.car((*cars_)[size_t(i)].label))
                for (size_t k = 0; k < rc.classes().size(); ++k)
                    if (rc.classes()[k].id == e->class_id) lo = std::min(lo, int(k)), hi = std::max(hi, int(k));
        if (hi < 0) return std::string();
        auto shortname = [&](int k) {
            std::string n = rc.classes()[size_t(k)].name;
            if (size_t p = n.find(" ("); p != std::string::npos) n.resize(p);
            return n;
        };
        if (lo == hi) return shortname(lo);
        std::string a = shortname(lo), b = shortname(hi);
        if (a.rfind("Road ", 0) == 0 && b.rfind("Road ", 0) == 0) return a + "-" + b.substr(5);
        return a + " to " + b;
    };
    if (view_ == kRaceClasses) {
        for (const game::RaceClass& k : rc.classes()) {
            std::string g = k.group;
            if (!g.empty()) g[0] = char(std::toupper(static_cast<unsigned char>(g[0])));
            std::string name = k.name; // "Road A (performance)": "Road A", its note under it
            if (size_t p = name.find(" ("); p != std::string::npos && name.back() == ')') {
                g += " - " + name.substr(p + 2, name.size() - p - 3);
                name.resize(p);
            }
            add(k.id, name, g, group_tone(k.group));
        }
    } else {
        for (const game::RaceTheme& t : rc.themes()) {
            auto it = by.find(t.id);
            add(t.id, t.name, it == by.end() ? "" : span(it->second), 0);
        }
        for (const game::RaceClass& k : rc.classes()) add(k.id, k.name, "Race series", group_tone(k.group));
    }
    for (auto& [key, cars] : by) none.insert(none.end(), cars.begin(), cars.end()); // (a theme the file does not name)
    if (!none.empty()) groups_.push_back({"", "No class", std::move(none), -1, -1, "Other cars", 5});
    if (!garage.empty()) groups_.push_back({"", "Garage", std::move(garage), -1, -1, "GT Mode", 5});
}

void CarPicker::build_groups(App& app) {
    groups_.clear();
    auto listed = [&](size_t i) { return !filtering() || allowed_(int(i)); };
    if (view_ == kRaceClasses || view_ == kThemes) {
        build_race_groups(listed);
        return;
    }
    const bool by_class = view_ == kClasses;
    Group garage{"", by_class ? "Garage" : "GARAGE", {}, -1, by_class ? 0 : -1};
    for (size_t i = 0; i < cars_->size(); ++i)
        if ((*cars_)[i].garage >= 0 && listed(i)) garage.cars.push_back(int(i));
    if (by_class) {
        for (int k = 1; k <= game::kArcadeClasses; ++k) {
            Group g{"", game::arcade_class_name(k), {}, -1, k};
            for (size_t i = 0; i < cars_->size(); ++i) {
                const PickerCar& c = (*cars_)[i];
                if (c.garage < 0 && c.arcade_class == k && listed(i)) g.cars.push_back(int(i));
            }
            if (!g.cars.empty()) groups_.push_back(std::move(g));
        }
        if (!garage.cars.empty()) groups_.push_back(std::move(garage));
        return;
    }
    // By maker_key(): the database spells some makers two ways ("CHEVROLET" with and without
    // a trailing space).
    std::map<std::string, std::pair<std::string, std::vector<int>>> by_maker;
    build_mod_groups(listed);
    for (size_t i = 0; i < cars_->size(); ++i) {
        const PickerCar& c = (*cars_)[i];
        if (c.garage >= 0 || !c.arcade.empty() || !listed(i)) continue; // arcade cars: the class page
        if (const game::CarClassEntry* e = game::race_classes().car(c.label); e && !e->pack.empty()) continue; // (its mod's tile)
        std::string maker = ascii(c.maker);
        while (!maker.empty() && maker.back() == ' ') maker.pop_back();
        if (maker.empty()) maker = "OTHER";
        auto& g = by_maker[maker_key(maker)];
        if (g.first.empty()) g.first = maker;
        g.second.push_back(int(i));
    }
    if (!garage.cars.empty()) groups_.push_back(std::move(garage));
    size_t first = groups_.size();
    for (auto& [key, g] : by_maker)
        groups_.push_back({g.first, title_case(g.first), std::move(g.second), art_->maker_region(app, g.first), -1});
    std::stable_sort(groups_.begin() + ptrdiff_t(first), groups_.end(), [](const Group& a, const Group& b) {
        return unsigned(a.region) < unsigned(b.region); // -1 (no dealer) last
    });
}

void CarPicker::regroup(App& app) {
    build_groups(app);
    from_search_ = false, keys_.clear();
    bool found = false;
    for (const bool mods : {false, true}) // (a mod's road car: in its class or theme before its mod)
        for (size_t g = 0; g < groups_.size() && !found; ++g)
            for (size_t k = 0; k < groups_[g].cars.size() && !found && (groups_[g].tone == kModTone) == mods; ++k)
                if (groups_[g].cars[k] == car_) group_ = int(g), pos_ = int(k), found = true;
    if (!found) {
        in_group_ = false;
        group_ = std::clamp(group_, 0, std::max(0, int(groups_.size()) - 1));
        pos_ = 0;
    }
    if (groups_.empty()) in_group_ = false;
    group_scroll_ = 0;
    drag_pos_ = -1;
    if (in_group_) strip_x_ = strip_target(int(groups_[size_t(group_)].cars.size()), pos_, kStripStep, kStripIconW);
}

void CarPicker::open(App& app, PickerArt& art, const data::CarDatabase& db, const std::vector<PickerCar>& cars, int selected,
                     int paint, std::function<std::string(int, int)> note, std::function<bool(int)> allowed) {
    art_ = &art;
    db_ = &db;
    cars_ = &cars;
    note_ = std::move(note);
    allowed_ = std::move(allowed);
    car_ = std::clamp(selected, 0, std::max(0, int(cars.size()) - 1));
    paint_ = paint;
    from_groups_ = on_groups_button_ = false;
    pointer_.clear();
    search_.clear(), found_.cars.clear(), typing_ = false, keyboard_.close();
    if (const char* t = SDL_getenv("GT3R_CAR_SEARCH")) script_ = t, frame_ = 0;
    wheel_ = 0;
    has_classes_ = std::any_of(cars.begin(), cars.end(), [](const PickerCar& c) { return c.arcade_class > 0; });
    has_race_ = std::any_of(cars.begin(), cars.end(), [](const PickerCar& c) { return game::race_classes().car(c.label); });
    if (!offered(view_)) view_ = kMakers;
    // Open at the car: on the page that lists it (this view, else the next one that does).
    const int first = view_;
    in_group_ = true;
    regroup(app);
    for (int k = 1; k < kViews && !in_group_; ++k) {
        const int v = (first + k) % kViews;
        if (!offered(v)) continue;
        view_ = v;
        in_group_ = true;
        regroup(app);
    }
    if (!in_group_) { // on none: this page's tiles (or the makers', when this one is empty)
        view_ = first;
        regroup(app);
        if (groups_.empty() && view_ != kMakers) view_ = kMakers, regroup(app);
    }
    paint_y_ = float(paint_);
    pulse_ = 0;
}

void CarPicker::enter_group(int g, int pos) {
    group_ = g;
    pos_ = pos;
    in_group_ = true;
    car_ = groups_[size_t(g)].cars[size_t(pos)];
    paint_ = 0;
    paint_y_ = 0;
    strip_x_ = strip_target(int(groups_[size_t(g)].cars.size()), pos, kStripStep, kStripIconW);
    pulse_ = 0;
}

void CarPicker::set_pos(App& app, int pos) {
    const Group& g = group();
    int to = std::clamp(pos, 0, int(g.cars.size()) - 1);
    if (to == pos_) {
        picker_sound(app, "disable"); // the strip clamps at its ends
        return;
    }
    pos_ = to;
    car_ = g.cars[size_t(pos_)];
    paint_ = 0; // each new car starts at its first paint
    pulse_ = 0;
    picker_sound(app, "cursor");
}

void CarPicker::set_paint(App& app, int paint) {
    const PickerCar& c = (*cars_)[size_t(car_)];
    int count = c.garage >= 0 ? 1 : int(paints(app, c).size());
    int to = std::clamp(paint, 0, count - 1);
    if (to != paint_) paint_ = to, picker_sound(app, "cursor");
    else picker_sound(app, "disable");
}

CarPicker::Result CarPicker::footer_action(App& app, int which) {
    switch (which) {
    case kChoose:
        if (in_group_) {
            picker_sound(app, "ok");
            return Result::Chosen;
        }
        if (!groups_.empty()) { // the focused group's cars, at the lobby's car when it is there
            picker_sound(app, "ok");
            int pos = 0;
            for (size_t k = 0; k < groups_[size_t(group_)].cars.size(); ++k)
                if (groups_[size_t(group_)].cars[k] == car_) pos = int(k);
            int keep_paint = groups_[size_t(group_)].cars[size_t(pos)] == car_ ? paint_ : 0;
            enter_group(group_, pos);
            paint_ = keep_paint, paint_y_ = float(paint_);
            from_groups_ = true;
        }
        break;
    case kBack:
        picker_sound(app, "cancel");
        if (!in_group_ && !search_.empty()) { // (the results: the tiles again)
            search_.clear(), found_.cars.clear();
            break;
        }
        if (!in_group_ || (groups_.empty() && !from_search_) || !from_groups_) return Result::Cancelled;
        in_group_ = from_search_ = false;
        break;
    case kGroups:
        picker_sound(app, "ok");
        in_group_ = on_groups_button_ = from_search_ = false;
        break;
    case kToggleFilter:
        if (!allowed_ || !lock_label_.empty()) break;
        allowed_only_ = !allowed_only_;
        picker_sound(app, "ok");
        regroup(app);
        break;
    case kSwitchView:
    case kSwitchViewBack:
        if (!has_classes_ && !has_race_) break;
        step_view(which == kSwitchViewBack ? -1 : 1);
        picker_sound(app, "cursor");
        in_group_ = false;
        group_ = 0; // the other page from its first tile (or at the car)
        regroup(app);
        in_group_ = false; // the other page's tiles
        break;
    default: break;
    }
    return Result::None;
}

CarPicker::Result CarPicker::pointer_actions(App& app) {
    using K = PointerInput::Action::Kind;
    for (const PointerInput::Action& a : pointer_.take()) {
        if (a.kind == K::Back) return footer_action(app, kBack);
        if (a.kind == K::Wheel) {
            wheel_ += a.wheel;
            int steps = int(wheel_);
            wheel_ -= float(steps);
            if (!in_group_ && !search_.empty()) {
                if (const int to = std::clamp(found_sel_ - steps * 3, 0, std::max(0, int(found_.cars.size()) - 1)); steps && to != found_sel_)
                    found_sel_ = to, picker_sound(app, "cursor");
                continue;
            }
            if (!steps || (groups_.empty() && !in_group_)) continue;
            if (!in_group_) { // a row of tiles per step (wheel down: the next row)
                const Grid& gr = view_grid(view_);
                int to = std::clamp(group_ - steps * gr.cols, 0, int(groups_.size()) - 1);
                if (sport_) {
                    to = group_;
                    for (int k = 0; k < std::abs(steps); ++k) to = sport_vertical(to, steps > 0 ? -1 : 1);
                }
                if (to != group_) group_ = to, picker_sound(app, "cursor");
            } else if (sport_ ? sport_paint_box_.contains(a.x, a.y)
                              : a.x < kPaintX + 30 && a.y > kPaintY - 3 * kPaintPitch && a.y < kPaintY + 5 * kPaintPitch) {
                set_paint(app, paint_ - steps);
            } else {
                set_pos(app, pos_ - steps);
            }
            continue;
        }
        if (a.kind == K::Drag || a.kind == K::DragEnd) { // along the strip: one car per step
            if (!in_group_) continue;
            if (sport_ ? !sport_strip_box_.contains(a.sx, a.sy) : a.sy < kStripY - 6 || a.sy > kStripY + kStripIconH + 6) continue;
            if (drag_pos_ < 0) drag_pos_ = pos_;
            const float step = sport_ && sport_step_ > 0 ? sport_step_ : kStripStep;
            int to = std::clamp(drag_pos_ - int(std::lround((a.x - a.sx) / step)), 0,
                                int(group().cars.size()) - 1);
            if (to != pos_) set_pos(app, to);
            if (a.kind == K::DragEnd) drag_pos_ = -1;
            continue;
        }
        const HitArea* h = hits_.at(a.x, a.y);
        if (typing_ && a.kind == K::Click && (!h || h->id != kSearch)) { // (a click elsewhere: the text stays as typed)
            end_search(app, true);
            if (!h) continue;
        }
        if (!h) continue;
        if (a.kind == K::Hover && h->id == kFound && h->arg != found_sel_) found_sel_ = h->arg, picker_sound(app, "cursor");
        if (a.kind == K::Hover) { // fixed tiles follow a hovering pointer; the strip does not
            if (h->id == kTile && !in_group_ && h->arg != group_) group_ = h->arg, picker_sound(app, "cursor");
            continue;
        }
        if (a.kind != K::Click) continue;
        switch (h->id) {
        case kTile:
            if (in_group_) break;
            if (a.finger && h->arg != group_) { // a finger: the first tap focuses
                group_ = h->arg;
                picker_sound(app, "cursor");
                break;
            }
            group_ = h->arg;
            footer_action(app, kChoose);
            pointer_.clear();
            return Result::None; // a new page: its own areas
        case kTab:
            if (h->arg != view_ && offered(h->arg)) {
                view_ = h->arg;
                picker_sound(app, "cursor");
                in_group_ = false;
                group_ = 0;
                regroup(app);
                in_group_ = false;
            }
            pointer_.clear();
            return Result::None;
        case kSearch:
            begin_search(app);
            pointer_.clear();
            return Result::None;
        case kFound:
            if (a.finger && h->arg != found_sel_) { // a finger: the first tap focuses
                found_sel_ = h->arg;
                picker_sound(app, "cursor");
                break;
            }
            open_found(app, h->arg);
            pointer_.clear();
            return Result::None;
        case kFilter: footer_action(app, kToggleFilter); return Result::None;
        case kStrip:
            if (!in_group_) break;
            if (h->arg == pos_) return footer_action(app, kChoose); // a second click chooses
            set_pos(app, h->arg);
            break;
        case kStripArrow:
            if (in_group_) set_pos(app, pos_ + h->arg);
            break;
        case kPaint:
            if (in_group_) on_groups_button_ = false, set_paint(app, h->arg);
            break;
        case kGroupsButton:
            footer_action(app, kGroups);
            pointer_.clear();
            return Result::None; // a new page: its own areas
        case kFooter: {
            Result r = footer_action(app, h->arg);
            pointer_.clear();
            return r;
        }
        default: break;
        }
    }
    return Result::None;
}

CarPicker::Result CarPicker::update(App& app) {
    const MenuInput& m = app.menu();
    ++pulse_, ++frame_;
    if (!script_.empty() && can_search() && frame_ >= 60 && frame_ % 8 == 0) { // (tests, recordings)
        const char c = script_[0];
        script_.erase(0, 1);
        in_group_ = false;
        if (c == '#') via_pad_ = true, begin_search(app); // (as with a controller: the game's keys)
        else search_ += c, find_cars();
    }
    if (keyboard_.is_open()) {
        const std::string was = search_;
        const TextKeyboard::Result r = keyboard_.update(m, key_pointer_.take(), search_);
        if (search_ != was) find_cars();
        if (r != TextKeyboard::Result::None) end_search(app, r == TextKeyboard::Result::Done);
        return Result::None;
    }
    if (Result r = pointer_actions(app); r != Result::None) return r;
    if (typing_) return Result::None;
    if (can_search() && m.pressed(PadButton::Square)) return begin_search(app), Result::None;
    if (!in_group_ && !search_.empty()) return update_found(app);
    if (allowed_ && m.pressed(PadButton::Square)) footer_action(app, kToggleFilter);
    if (!in_group_ && m.pressed(PadButton::L1)) footer_action(app, kSwitchViewBack);
    if (!in_group_ && m.pressed(PadButton::R1)) footer_action(app, kSwitchView);
    if (groups_.empty() && !in_group_) {
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) return footer_action(app, kBack);
        return Result::None;
    }
    if (!in_group_) {
        const Grid& gr = view_grid(view_);
        int n = int(groups_.size());
        int h = m.horizontal(), v = m.vertical();
        if (h || v) {
            int to = std::clamp(group_ + h + v * gr.cols, 0, n - 1);
            if (sport_) to = std::clamp(v ? sport_vertical(group_, v) : group_ + h, 0, n - 1);
            if (to != group_) group_ = to, picker_sound(app, "cursor");
            else picker_sound(app, "disable");
        }
        if (m.pressed(PadButton::Cross)) footer_action(app, kChoose);
        else if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) return footer_action(app, kBack);
        return Result::None;
    }
    int h = m.horizontal();
    if (m.pressed(PadButton::L1)) h = -10;
    if (m.pressed(PadButton::R1)) h = 10;
    if (h) on_groups_button_ = false, set_pos(app, pos_ + h);
    if (int v = m.vertical()) { // the button above the colours is one step up from the first
        if (on_groups_button_ ? v > 0 : v < 0 && paint_ <= 0) on_groups_button_ = !on_groups_button_, picker_sound(app, "cursor");
        else if (on_groups_button_) picker_sound(app, "disable");
        else set_paint(app, paint_ + v);
    }
    if (m.pressed(PadButton::Cross)) return footer_action(app, on_groups_button_ ? kGroups : kChoose);
    if (m.pressed(PadButton::Triangle)) return footer_action(app, kBack);
    if (m.pressed(PadButton::Circle)) return footer_action(app, from_groups_ ? kBack : kGroups);
    return Result::None;
}

void CarPicker::render(App& app, Ui& ui) {
    hits_.clear();
    if (!cars_ || cars_->empty()) {
        ui.clear();
        ui.header("CAR SELECT", "");
        ui.text_center(150, "No cars", colors::kBad);
        footer_actions(ui, "", {{"{Triangle}: back", kBack}}, hits_, kFooter, pointer_);
        return;
    }
    if (sport_) {
        if (in_group_ && (from_search_ || !groups_.empty())) render_sport_cars(app, ui);
        else render_sport_groups(app, ui);
        if (keyboard_.is_open()) keyboard_.draw_sport(ui, "SEARCH CARS", "Part of a name, a maker, a class or a mod", search_, "Done");
        return;
    }
    if (in_group_ && !groups_.empty()) render_cars(app, ui);
    else render_groups(app, ui);
}

// The Makers / Classes tabs and, with the lobby's rules, the allowed-cars switch.
void CarPicker::render_tabs(App& app, Ui& ui, float y) {
    (void)app;
    float x = 12;
    const bool tabs = has_classes_ || has_race_;
    for (int t = 0; t < kViews && tabs; ++t) {
        if (!offered(t)) continue;
        const char* label = kViewNames[t];
        const bool active = t == view_;
        const UiRect r{x, y, ui.tab_width(label), kTabsH};
        ui.tab(r.x, r.y, r.h, label, active, !active && hovering(pointer_, r));
        hits_.add(r, kTab, t);
        x += r.w + 4;
    }
    if (tabs) ui.text(x + 6, y + 5, "L1/R1", colors::kDim);
    if (!allowed_) return;
    const std::string label = "Only cars this lobby allows";
    const float w = Ui::text_width(label) + 10 + ui.toggle_width();
    const UiRect r{Ui::kWidth - 12 - w, y, w, kTabsH};
    if (hovering(pointer_, r)) ui.fill_round(r.x - 4, r.y, r.w + 8, r.h, 4, colors::kHighlight);
    ui.text(r.x, y + 5, label, allowed_only_ ? colors::kText : colors::kDim);
    ui.toggle_pill(r.right() - ui.toggle_width(), y + kTabsH / 2, allowed_only_);
    hits_.add(r, kFilter);
}

void CarPicker::render_groups(App& app, Ui& ui) {
    ui.clear();
    fill_gradient(ui, 0, 20, Ui::kWidth, Ui::kHeight - 36, Color{24, 28, 40}, Color{8, 9, 12});
    const bool by_class = view_ == kClasses;
    static constexpr const char* kPrompt[] = {"Choose a maker", "Choose a class", "Choose a race class", "Choose a theme"};
    ui.header("CAR SELECT", kPrompt[view_]);
    render_tabs(app, ui, kTabsY);
    std::vector<FooterAction> foot;
    if (!groups_.empty()) foot.push_back({"{Cross}: its cars", kChoose});
    if (has_classes_ || has_race_) foot.push_back({"{L1}/{R1}: pages", kSwitchView});
    if (allowed_) foot.push_back({allowed_only_ ? "{Square}: all cars" : "{Square}: allowed only", kToggleFilter});
    foot.push_back({"{Triangle}: back", kBack});
    if (groups_.empty()) {
        if (!filtering()) {
            ui.text_center(130, "No cars here.", colors::kText);
        } else {
            ui.text_center(130, "No car on this page meets this lobby's rules.", colors::kText);
            ui.text_center(146, !has_classes_ && !has_race_ ? "Show all cars ({Square})."
                                                            : "Try another page ({L1}/{R1}), or show all cars ({Square}).",
                           colors::kDim);
        }
        footer_actions(ui, "", foot, hits_, kFooter, pointer_);
        return;
    }
    const Grid& gr = view_grid(view_);
    int row = group_ / gr.cols;
    if (row < group_scroll_) group_scroll_ = row;
    if (row >= group_scroll_ + gr.rows) group_scroll_ = row - gr.rows + 1;
    for (int i = group_scroll_ * gr.cols; i < int(groups_.size()) && i < (group_scroll_ + gr.rows) * gr.cols; ++i) {
        const Group& g = groups_[size_t(i)];
        const float x = gr.x0() + float(i % gr.cols) * (gr.w + gr.gap);
        const float y = gr.y0 + float(i / gr.cols - group_scroll_) * (gr.h + gr.gap);
        const bool f = i == group_;
        ui.fill_round(x, y, gr.w, gr.h, 6, f ? Color{58, 64, 92} : Color{30, 33, 44, 230});
        if (f) ui.frame_round(x, y, gr.w, gr.h, 6, 2, colors::kAccent);
        hits_.add({x, y, gr.w, gr.h}, kTile, i);
        std::string count = std::to_string(g.cars.size()) + (g.cars.size() == 1 ? " car" : " cars");
        if (g.tone >= 0) { // Race Edition's race class / theme: a stripe of its group, its name, the line under it, the count
            const Color tone = kTones[std::clamp(g.tone, 0, kModTone)];
            ui.fill_round(x + 6, y + 8, 4, gr.h - 16, 2, f ? tone : Color{tone.r, tone.g, tone.b, 150});
            const std::string t = Ui::clip(g.title, gr.w - 22);
            const float tw = Ui::text_width(t, 2);
            if (tw <= gr.w - 22) ui.text_big(x + 16, y + 10, t, 2, f ? colors::kAccent : colors::kText);
            else ui.text(x + 16, y + 16, t, f ? colors::kAccent : colors::kText);
            if (!g.sub.empty()) ui.text(x + 16, y + gr.h - 34, Ui::clip(g.sub, gr.w - 22), colors::kText);
            ui.text(x + 16, y + gr.h - 20, count, colors::kDim);
            continue;
        }
        if (by_class) { // the class page's logo, its name and count under it
            if (!art_->class_logo(app, g.cls, SDL_FRect{x + 8, y + 6, gr.w - 16, gr.h - 30}, f ? 1.0f : 0.75f))
                ui.text_big(x + (gr.w - Ui::text_width(g.title, 2)) / 2, y + 36, g.title, 2, f ? colors::kAccent : colors::kText);
            ui.text_center_in(x, gr.w, y + gr.h - 20, g.title + "  -  " + count, f ? colors::kAccent : colors::kDim);
            continue;
        }
        if (!g.maker.empty()) art_->region_flag(app, g.region, SDL_FRect{x + 5, y + 4, 15, 12}, f ? 1.0f : 0.7f);
        SDL_FRect logo{x + 22, y + 4, gr.w - 44, gr.h - 19};
        bool drawn = !g.maker.empty() && art_->maker_logo(app, g.maker, logo, f ? 1.0f : 0.8f);
        if (!drawn) {
            std::string t = Ui::clip(g.title, gr.w - 12);
            float tw = Ui::text_width(t, 2);
            if (tw <= gr.w - 12) ui.text_big(x + (gr.w - tw) / 2, y + 13, t, 2, f ? colors::kAccent : colors::kText);
            else ui.text_center_in(x, gr.w, y + 17, t, f ? colors::kAccent : colors::kText);
        }
        if (g.maker.empty()) count = "GT Mode, " + count;
        else if (drawn) count = g.title + "  -  " + count; // makers may share a logo (two "Chevrolet")
        ui.text_center_in(x, gr.w, y + gr.h - 13, count, colors::kDim);
    }
    int rows = (int(groups_.size()) + gr.cols - 1) / gr.cols;
    if (rows > gr.rows) {
        UiRect view{Ui::kWidth - 8, gr.y0, 4, float(gr.rows) * (gr.h + gr.gap) - gr.gap};
        ui.scrollbar(view, float(rows) * (gr.h + gr.gap), float(group_scroll_) * (gr.h + gr.gap));
    }
    ui.text_center(gr.y0 + float(gr.rows) * (gr.h + gr.gap) + 2, groups_[size_t(group_)].title, colors::kAccent);
    footer_actions(ui, "{Arrows}: choose", foot, hits_, kFooter, pointer_);
}

std::vector<std::pair<std::string, std::string>> CarPicker::specs(App& app, const PickerCar& c) const {
    std::vector<std::pair<std::string, std::string>> out;
    const data::Car* dc = db_->car(c.label);
    if (!dc) return out;
    data::CarDatabase::Summary sm = db_->summarize(*dc);
    auto spec = [&](const char* label, const std::string& value) {
        if (!value.empty()) out.emplace_back(label, value);
    };
    char buf[64];
    // Race Edition: the car's race class and theme (game/race_classes.h); a car without them, GT3's class.
    const game::CarClassEntry* rce = c.arcade.empty() && c.garage < 0 ? game::race_classes().car(c.label) : nullptr;
    if (rce) {
        const game::RaceClasses& rc = game::race_classes();
        const game::RaceClass* k = rc.find_class(rce->class_id);
        const game::RaceTheme* t = rc.find_theme(rce->theme_id);
        const game::RaceClass* series = t ? nullptr : rc.find_class(rce->theme_id);
        spec("Class", k ? k->name : rce->class_id);
        spec("Theme", t ? t->name : series ? series->name : rce->theme_id);
    } else if (!c.arcade.empty()) {
        spec("Class", std::string(game::arcade_class_name(c.arcade_class)) + ", arcade car");
    } else {
        spec("Class", c.class_text);
    }
    if (sm.year) spec("Year", std::to_string(sm.year));
    spec("Drive", ascii(sm.drive));
    // Power as the game's menus show it: a garage car's computed peak (parts and
    // condition), else the catalogue figure; truncated, in the language's unit.
    game::GtModeSession* gs = game::gt_mode_session();
    const Units units = gs ? gs->gt().data().units : language_units(app.vfs() ? app.vfs()->language() : Language::US);
    const std::string unit = std::string(" ") + game::power_unit(units);
    if (c.garage >= 0 && gs && c.garage < int(gs->gt().state().garage.size())) {
        game::PowerPeak p = gs->gt().power_peak(gs->gt().state().garage[size_t(c.garage)]);
        spec("Power", std::to_string(game::display_power(p.ps, units)) + unit + " / " + std::to_string(p.rpm) + "rpm");
    } else if (sm.power_ps) {
        spec("Power", std::to_string(game::display_power(float(sm.power_ps), units)) + unit +
                          (sm.power_rpm.empty() ? "" : " / " + ascii(sm.power_rpm)));
    }
    if (sm.torque_kgfm > 0) {
        std::snprintf(buf, sizeof buf, "%.1f kgfm", double(sm.torque_kgfm));
        spec("Torque", buf + (sm.torque_rpm.empty() ? "" : " / " + ascii(sm.torque_rpm)));
    }
    if (sm.weight_kg) spec("Weight", std::to_string(sm.weight_kg) + " kg");
    if (c.garage >= 0) spec("Setup", "garage parts and settings");
    else if (c.mod) spec("Mod car", "others are offered it");
    return out;
}

void CarPicker::render_cars(App& app, Ui& ui) {
    const Group& g = groups_[size_t(group_)];
    const PickerCar& c = (*cars_)[size_t(car_)];
    ui.clear();
    // The showroom: a dark backdrop with a lit floor.
    fill_gradient(ui, 0, 20, Ui::kWidth, 200, Color{30, 34, 48}, Color{58, 62, 76});
    fill_gradient(ui, 0, 220, Ui::kWidth, Ui::kHeight - 236, Color{40, 42, 52}, Color{10, 10, 14});
    ui.header("CAR SELECT", g.title);

    std::vector<PaintInfo> pal = paints(app, c);
    int paint = c.garage >= 0 ? c.paint : std::clamp(paint_, 0, int(pal.size()) - 1);
    turntable_.draw(app, SDL_FRect{70, 40, 430, 222}, *db_, c, paint, *art_);

    // Name and maker (an arcade car: its class's logo).
    std::string name = c.name.rfind("Garage: ", 0) == 0 ? c.name.substr(8) : c.name;
    if (!art_->maker_logo(app, c.maker, SDL_FRect{12, 24, 96, 32}))
        ui.text(16, 34, title_case(c.maker), colors::kDim);
    ui.text_big(118, 28, Ui::clip(name, 500), 2, colors::kText);

    // Paint column (menus §9.5: the current paint, up to two slots above and four below), eased.
    paint_y_ += (float(c.garage >= 0 ? 0 : paint) - paint_y_) * 0.3f;
    {
        int n = c.garage >= 0 ? 1 : int(pal.size());
        int cur = c.garage >= 0 ? 0 : paint;
        for (int i = 0; i < n; ++i) {
            float off = float(i) - paint_y_;
            if (off < -2.5f || off > 4.5f) continue;
            float y = kPaintY + off * kPaintPitch;
            float a = off < -1.5f || off > 3.5f ? 0.4f : 1.0f;
            u32 rgb = c.garage >= 0 ? pal[0].rgb : pal[size_t(i)].rgb;
            float sz = i == cur ? 16.0f : 12.0f;
            Color k{u8(rgb), u8(rgb >> 8), u8(rgb >> 16), u8(255 * a)};
            if (i == cur) ui.fill_round(kPaintX - sz / 2 - 2, y - sz / 2 - 2, sz + 4, sz + 4, 3, on_groups_button_ ? colors::kOutline : colors::kAccent);
            ui.fill_round(kPaintX - sz / 2 - 1, y - sz / 2 - 1, sz + 2, sz + 2, 2, Color{0, 0, 0, u8(255 * a)});
            ui.fill_round(kPaintX - sz / 2, y - sz / 2, sz, sz, 2, k);
            if (c.garage < 0) hits_.add({kPaintX - 10, y - kPaintPitch / 2, 20, kPaintPitch}, kPaint, i);
        }
        if (c.garage < 0 && cur > 0) {
            ui.text_center_in(kPaintX - 10, 20, kPaintY - kPaintPitch * 1.0f - 20, "^", colors::kDim);
            hits_.add({kPaintX - 10, kPaintY - kPaintPitch - 24, 20, 14}, kPaint, cur - 1);
        }
        if (c.garage < 0 && cur + 1 < n) {
            ui.text_center_in(kPaintX - 10, 20, kPaintY + kPaintPitch * 4.6f, "v", colors::kDim);
            hits_.add({kPaintX - 10, kPaintY + kPaintPitch * 4.6f - 3, 20, 14}, kPaint, cur + 1);
        }
        std::string pname = pal[size_t(c.garage >= 0 ? 0 : cur)].name;
        std::string line = c.garage >= 0 ? "the garage car's own paint"
                                         : std::to_string(cur + 1) + " / " + std::to_string(n);
        if (!pname.empty()) ui.text(14, 238, Ui::clip(pname, 220), colors::kText);
        ui.text(14, 250, line, colors::kDim);
    }
    // The way to the maker or class page, above the colours.
    {
        const UiRect r{12, 56, 72, 18};
        static constexpr const char* kBackTo[] = {"< Makers", "< Classes", "< Classes", "< Themes"};
        ui.button(r, kBackTo[view_], on_groups_button_ || hovering(pointer_, r), false);
        hits_.add({r.x - 4, r.y - 4, r.w + 8, r.h + 8}, kGroupsButton);
    }

    // Specs.
    {
        float x = 512, y = 70;
        for (const auto& [label, value] : specs(app, c)) {
            ui.text(x, y, label, colors::kDim);
            ui.text(x, y + 11, Ui::clip(value, 120), colors::kText);
            y += 27;
        }
    }

    // The icon strip.
    int n = int(g.cars.size());
    strip_x_ += (strip_target(n, pos_, kStripStep, kStripIconW) - strip_x_) * 0.3f;
    ui.fill(0, kStripY - 5, Ui::kWidth, kStripIconH + 10, kStripBack);
    SDL_Rect clip{20, int(kStripY - 4), 600, int(kStripIconH + 8)};
    SDL_SetRenderClipRect(app.renderer(), &clip);
    for (int i = 0; i < n; ++i) {
        float x = strip_x_ + float(i) * kStripStep;
        if (x + kStripIconW < 20 || x > 620) continue;
        const PickerCar& e = (*cars_)[size_t(g.cars[size_t(i)])];
        bool f = i == pos_;
        float bright = f ? pulse(pulse_) * 0.4f + 0.6f : 0.7f;
        SDL_FRect d{x, kStripY, kStripIconW, kStripIconH};
        if (!art_->car_icon(app, car_icon_name(e), d, 1, bright) && !art_->car_icon(app, e.label, d, 1, bright)) {
            ui.fill_round(x, kStripY, kStripIconW, kStripIconH, 3, Color{50, 54, 70});
            std::string nm = e.name.rfind("Garage: ", 0) == 0 ? e.name.substr(8) : e.name;
            ui.text_center_in(x, kStripIconW, kStripY + 9, Ui::clip(nm, kStripIconW - 4), f ? colors::kAccent : colors::kDim);
        }
        if (f) ui.frame_round(x - 2, kStripY - 2, kStripIconW + 4, kStripIconH + 4, 3, 1, colors::kAccent);
        else if (hovering(pointer_, {x, kStripY, kStripIconW, kStripIconH}))
            ui.frame_round(x - 2, kStripY - 2, kStripIconW + 4, kStripIconH + 4, 3, 1, colors::kOutline);
        const float x0 = std::max(x, 20.0f), x1 = std::min(x + kStripIconW, 620.0f);
        if (x1 > x0) hits_.add({x0, kStripY - 2, x1 - x0, kStripIconH + 4}, kStrip, i);
    }
    SDL_SetRenderClipRect(app.renderer(), nullptr);
    if (pos_ > 0) {
        ui.text(6, kStripY + 9, "<", colors::kAccent);
        hits_.add({0, kStripY - 4, 20, kStripIconH + 8}, kStripArrow, -1);
    }
    if (pos_ + 1 < n) {
        ui.text_right(Ui::kWidth - 6, kStripY + 9, ">", colors::kAccent);
        hits_.add({Ui::kWidth - 20, kStripY - 4, 20, kStripIconH + 8}, kStripArrow, 1);
    }
    std::string note = note_ ? note_(car_, paint) : "";
    if (!note.empty()) ui.text_center(kStripY + 38, Ui::clip(note, 600), colors::kBad);
    else ui.text_center(kStripY + 38, std::to_string(pos_ + 1) + " / " + std::to_string(n), colors::kDim);
    std::vector<FooterAction> foot{{"{Cross}: choose", kChoose}};
    if (allowed_) foot.push_back({allowed_only_ ? "{Square}: all cars" : "{Square}: allowed only", kToggleFilter});
    const char* groups = kViewLower[view_];
    if (!from_groups_) foot.push_back({std::string("{Circle}: ") + groups, kGroups});
    foot.push_back({from_groups_ ? std::string("{Triangle}: ") + groups : std::string("{Triangle}: back"), kBack});
    footer_actions(ui, "{Left/Right}: car ({L1}/{R1}: x10)   {Up/Down}: paint", foot, hits_, kFooter, pointer_);
}

// --- course picker ---

void CoursePicker::open(const std::vector<PickerCourse>& courses, int selected,
                        std::function<u32(const std::string&)> length_m) {
    courses_ = &courses;
    length_m_ = std::move(length_m);
    sel_ = std::clamp(selected, 0, std::max(0, int(courses.size()) - 1));
    prev_ = -1;
    tracks_.clear();
    level_ = 1, tab_ = 0, track_ = 0, focus_ = sel_, offer_lit_ = false;
    if (sport_ && !courses.empty()) {
        std::vector<std::string> labels, names;
        for (const PickerCourse& c : courses) labels.push_back(c.label), names.push_back(c.name);
        tracks_ = game::course_tracks(labels, names);
        for (size_t k = 0; k < tracks_.size(); ++k)
            for (int i : tracks_[k].layouts)
                if (i == sel_) track_ = int(k);
        tab_ = int(tracks_[size_t(track_)].game);
        level_ = 0;
        const std::vector<int> it = items();
        focus_ = int(std::find(it.begin(), it.end(), track_) - it.begin());
    }
    strip_x_ = strip_target(int(courses.size()), sel_, 59, 55);
    pulse_ = 0;
    fade_ = 100;
    drag_sel_ = -1;
    wheel_ = 0;
    pointer_.clear();
}

void CoursePicker::select(App& app, int to) {
    int n = courses_ ? int(courses_->size()) : 0;
    if (!n) return;
    to = std::clamp(to, 0, n - 1);
    if (to != sel_) {
        prev_ = sel_;
        sel_ = to;
        pulse_ = fade_ = 0;
        picker_sound(app, "cursor");
    } else {
        picker_sound(app, "disable");
    }
}

std::vector<int> CoursePicker::items() const {
    std::vector<int> out;
    if (!grouped()) {
        for (int i = 0; courses_ && i < int(courses_->size()); ++i) out.push_back(i);
    } else if (level_ == 0) {
        for (size_t k = 0; k < tracks_.size(); ++k)
            if (int(tracks_[k].game) == tab_) out.push_back(int(k));
    } else {
        out = tracks_[size_t(track_)].layouts;
    }
    return out;
}

int CoursePicker::shown() const {
    const std::vector<int> it = items();
    if (it.empty()) return sel_;
    const int f = it[size_t(std::clamp(focus_, 0, int(it.size()) - 1))];
    return grouped() && level_ == 0 ? tracks_[size_t(f)].layouts.front() : f;
}

void CoursePicker::move(App& app, int to) {
    if (!grouped()) return select(app, to), void(focus_ = sel_);
    const int n = int(items().size());
    if (!n) return;
    to = std::clamp(to, 0, n - 1);
    if (to == focus_) return picker_sound(app, "disable");
    const int was = shown();
    focus_ = to;
    if (shown() != was) prev_ = was, pulse_ = fade_ = 0;
    picker_sound(app, "cursor");
}

CoursePicker::Result CoursePicker::activate(App& app) {
    const std::vector<int> it = items();
    if (it.empty()) return Result::None;
    const int f = it[size_t(std::clamp(focus_, 0, int(it.size()) - 1))];
    if (grouped() && level_ == 0) {
        const game::CourseTrack& tr = tracks_[size_t(f)];
        if (tr.layouts.size() == 1) { // a single layout: chosen
            sel_ = tr.layouts.front();
            picker_sound(app, "ok");
            return Result::Chosen;
        }
        track_ = f, level_ = 1; // its layouts' page, on the race's own when it is one of them
        const auto at = std::find(tr.layouts.begin(), tr.layouts.end(), sel_);
        focus_ = at == tr.layouts.end() ? 0 : int(at - tr.layouts.begin());
        prev_ = -1, pulse_ = 0, fade_ = 100;
        picker_sound(app, "ok");
        return Result::None;
    }
    sel_ = f;
    picker_sound(app, "ok");
    return Result::Chosen;
}

bool CoursePicker::offers_gt4(App& app) const {
#if defined(SDL_PLATFORM_IOS)
    return false; // (App::show_gt4_dialog: not there yet)
#else
    return grouped() && level_ == 0 && app.gt4_disc().empty();
#endif
}

void CoursePicker::set_tab(App& app, int tab) {
    if (!grouped() || level_ != 0) return;
    if (offer_lit_ && tab == tab_) return offer_lit_ = false, picker_sound(app, "cursor");
    if (tab == tab_) return;
    offer_lit_ = false;
    bool any = false;
    for (const game::CourseTrack& tr : tracks_) any = any || int(tr.game) == tab;
    if (!any) return picker_sound(app, "disable");
    const int was = shown();
    tab_ = tab;
    const std::vector<int> it = items(); // on the race's track when it is in this game
    const auto at = std::find(it.begin(), it.end(), track_);
    focus_ = at != it.end() && int(tracks_[size_t(track_)].game) == tab ? int(at - it.begin()) : 0;
    if (shown() != was) prev_ = was, pulse_ = fade_ = 0;
    picker_sound(app, "cursor");
}

CoursePicker::Result CoursePicker::update(App& app) {
    const Result res = update_input(app);
    if (res != Result::None) movie_.stop(); // (the page closes)
    return res;
}

bool Gt4CourseMovie::draw(App& app, const std::string& label, const SDL_FRect& dst, float alpha, bool start) {
    drawn_ = true;
    if (!gt4::is_course(label)) {
        stop();
        return false;
    }
    if (label_ != label) {
        if (!start) return false;
        if (!player_) player_ = std::make_unique<video::MoviePlayer>();
        player_->stop();
        label_ = label;
        try {
            player_->start_loop(
                [label, disc = app.gt4_disc()]() -> std::unique_ptr<video::Movie> {
                    std::function<void(u64, void*, size_t)> rd;
                    u64 sz = 0;
                    if (!gt4::course_movie(label, disc, rd, sz)) throw FormatError("no GT4 course video for " + label);
                    return std::make_unique<video::Movie>(std::move(rd), sz);
                },
                0.0f);
        } catch (const std::exception& e) {
            LOG_WARN("GT4 course video %s: %s", label.c_str(), e.what());
            player_->stop();
        }
    }
    if (!player_ || !player_->active()) return false;
    SDL_Renderer* r = app.ui().renderer();
    player_->update(r);
    SDL_Texture* t = player_->texture();
    if (!t) return false;
    // Filling `dst` (the movie shows at 4:3), its middle kept.
    float w = dst.w, h = w * 3 / 4;
    if (h < dst.h) h = dst.h, w = h * 4 / 3;
    const SDL_FRect display{dst.x + (dst.w - w) / 2, dst.y + (dst.h - h) / 2, w, h};
    SDL_Rect old{};
    const bool had_clip = SDL_RenderClipEnabled(r);
    if (had_clip) SDL_GetRenderClipRect(r, &old);
    const SDL_Rect clip{int(dst.x), int(dst.y), int(std::ceil(dst.w)), int(std::ceil(dst.h))};
    SDL_SetRenderClipRect(r, &clip);
    SDL_SetTextureAlphaMod(t, u8(std::clamp(alpha, 0.0f, 1.0f) * 255));
    if (!player_->field_split()) {
        // GT4's course videos hold an interlaced picture's two fields as the frame's halves; letterboxed, the seam the
        // player tells them by is black, so it may never find out: the first field, as GT4 Revisited draws it.
        float tw = 0, th = 0;
        SDL_GetTextureSize(t, &tw, &th);
        const SDL_FRect src{0, 0, tw, th / 2};
        SDL_RenderTexture(r, t, &src, &display);
    } else
        player_->draw(r, display);
    SDL_SetTextureAlphaMod(t, 255);
    SDL_SetRenderClipRect(r, had_clip ? &old : nullptr);
    return true;
}

void Gt4CourseMovie::end_frame() {
    if (!drawn_) stop();
    drawn_ = false;
}

void Gt4CourseMovie::stop() {
    if (player_ && player_->active()) player_->stop();
    label_.clear();
}

CoursePicker::Result CoursePicker::update_input(App& app) {
    const MenuInput& m = app.menu();
    ++pulse_, ++fade_;
    if (grouped()) {
        auto back = [&]() {
            picker_sound(app, "cancel");
            if (level_ == 0) return Result::Cancelled;
            const int was = shown();
            level_ = 0; // the tracks, on this one
            const std::vector<int> it = items();
            focus_ = int(std::find(it.begin(), it.end(), track_) - it.begin());
            if (shown() != was) prev_ = was, pulse_ = fade_ = 0;
            return Result::None;
        };
        const int gn = int(items().size());
        using K = PointerInput::Action::Kind;
        for (const PointerInput::Action& a : pointer_.take()) {
            if (a.kind == K::Back) return back();
            if (a.kind == K::Wheel) {
                wheel_ += a.wheel;
                const int steps = int(wheel_);
                wheel_ -= float(steps);
                if (steps) move(app, focus_ - steps);
                continue;
            }
            if (a.kind == K::Drag || a.kind == K::DragEnd) {
                if (drag_sel_ < 0) drag_sel_ = focus_;
                const float step = sport_step_ > 0 ? sport_step_ : 59.0f;
                const int to = std::clamp(drag_sel_ - int(std::lround((a.x - a.sx) / step)), 0, std::max(0, gn - 1));
                if (to != focus_) move(app, to);
                if (a.kind == K::DragEnd) drag_sel_ = -1;
                continue;
            }
            const HitArea* h = a.kind == K::Click ? hits_.at(a.x, a.y) : nullptr;
            if (!h) continue;
            if (h->id == kStrip) {
                if (h->arg != focus_) move(app, h->arg);
                else if (const Result r = activate(app); r != Result::None) return r;
            } else if (h->id == kStripArrow) {
                move(app, focus_ + h->arg);
            } else if (h->id == kTab) {
                if (h->arg == 1 && offers_gt4(app)) offer_lit_ = true, picker_sound(app, "ok"), app.show_gt4_dialog();
                else set_tab(app, h->arg);
            }
        }
        if (offer_lit_ && !offers_gt4(app)) offer_lit_ = false;
        if (offer_lit_) { // on the GT4 tab's offer
            if (m.pressed(PadButton::Cross)) picker_sound(app, "ok"), app.show_gt4_dialog();
            else if (m.horizontal() || m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle) || m.pressed(PadButton::L2) ||
                     m.pressed(PadButton::R2))
                offer_lit_ = false, picker_sound(app, "cursor");
            return Result::None;
        }
        int hz = m.horizontal();
        if (m.pressed(PadButton::L1)) hz = -10;
        if (m.pressed(PadButton::R1)) hz = 10;
        if (hz && gn) move(app, focus_ + hz);
        if (level_ == 0 && (m.pressed(PadButton::L2) || m.pressed(PadButton::R2))) { // the next game that has tracks
            const int d = m.pressed(PadButton::R2) ? 1 : -1;
            if (tab_ == 0 && d > 0 && offers_gt4(app)) return offer_lit_ = true, picker_sound(app, "cursor"), Result::None;
            for (int k = 1; k < game::kCourseGames; ++k) {
                const int g = (tab_ + d * k + game::kCourseGames) % game::kCourseGames;
                bool any = false;
                for (const game::CourseTrack& tr : tracks_) any = any || int(tr.game) == g;
                if (any) {
                    set_tab(app, g);
                    break;
                }
            }
        }
        if (m.pressed(PadButton::Cross) && gn)
            if (const Result r = activate(app); r != Result::None) return r;
        if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) return back();
        return Result::None;
    }
    int n = courses_ ? int(courses_->size()) : 0;
    using K = PointerInput::Action::Kind;
    for (const PointerInput::Action& a : pointer_.take()) {
        if (a.kind == K::Back) {
            picker_sound(app, "cancel");
            return Result::Cancelled;
        }
        if (a.kind == K::Wheel) {
            wheel_ += a.wheel;
            int steps = int(wheel_);
            wheel_ -= float(steps);
            if (steps) select(app, sel_ - steps);
            continue;
        }
        if (a.kind == K::Drag || a.kind == K::DragEnd) { // along the strip (or anywhere above it)
            if (drag_sel_ < 0) drag_sel_ = sel_;
            const float step = sport_ && sport_step_ > 0 ? sport_step_ : 59.0f;
            int to = std::clamp(drag_sel_ - int(std::lround((a.x - a.sx) / step)), 0, std::max(0, n - 1));
            if (to != sel_) select(app, to);
            if (a.kind == K::DragEnd) drag_sel_ = -1;
            continue;
        }
        const HitArea* h = a.kind == K::Click ? hits_.at(a.x, a.y) : nullptr;
        if (!h) continue;
        if (h->id == kStrip) {
            if (h->arg != sel_) select(app, h->arg);
            else if (n) { // a second click chooses
                picker_sound(app, "ok");
                return Result::Chosen;
            }
        } else if (h->id == kStripArrow) {
            select(app, sel_ + h->arg);
        } else if (h->id == kFooter) {
            picker_sound(app, h->arg ? "cancel" : "ok");
            if (h->arg || n) return h->arg ? Result::Cancelled : Result::Chosen;
        }
    }
    int h = m.horizontal();
    if (m.pressed(PadButton::L1)) h = -10;
    if (m.pressed(PadButton::R1)) h = 10;
    if (h && n) select(app, sel_ + h);
    if (m.pressed(PadButton::Cross) && n) {
        picker_sound(app, "ok");
        return Result::Chosen;
    }
    if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) {
        picker_sound(app, "cancel");
        return Result::Cancelled;
    }
    return Result::None;
}

void CoursePicker::render(App& app, Ui& ui, PickerArt& art) {
    hits_.clear();
    if (sport_ && courses_ && !courses_->empty()) return render_sport(app, ui, art);
    ui.clear();
    int n = courses_ ? int(courses_->size()) : 0;
    if (!n) {
        ui.header("COURSE SELECT", "");
        ui.text_center(150, "No courses", colors::kBad);
        footer_actions(ui, "", {{"{Triangle}: back", 1}}, hits_, kFooter, pointer_);
        return;
    }
    const PickerCourse& c = (*courses_)[size_t(sel_)];
    // The course's still behind everything; the previous one fades out over a few frames.
    const SDL_FRect screen{0, 0, Ui::kWidth, Ui::kHeight};
    float t = std::clamp(float(fade_) / 12.0f, 0.0f, 1.0f);
    if (prev_ >= 0 && t < 1) art.course_still(app, (*courses_)[size_t(prev_)].label, screen, true, 1);
    if (!art.course_still(app, c.label, screen, true, t))
        fill_gradient(ui, 0, 0, Ui::kWidth, Ui::kHeight, Color{24, 28, 40, u8(255 * t)}, Color{8, 9, 12, u8(255 * t)});
    fill_gradient(ui, 0, 20, Ui::kWidth, 90, Color{0, 0, 0, 150}, Color{0, 0, 0, 0});
    fill_gradient(ui, 0, 200, Ui::kWidth, 70, Color{0, 0, 0, 0}, Color{0, 0, 0, 170});
    ui.header("COURSE SELECT", hint_);

    // Logo (or the name) at the top left, the map at the right.
    float slide = (1 - t) * 24;
    if (!art.course_logo(app, c.label, SDL_FRect{14 - slide, 26, 240, 80}, t))
        ui.text_big(20 - slide, 44, Ui::clip(c.name, 400), 3, colors::kText);
    {
        SDL_FRect box{456 + slide, 28, 168, 126};
        ui.fill_round(box.x, box.y, box.w, box.h, 6, Color{0, 0, 0, u8(140 * t)});
        if (!art.course_map(app, c.label, SDL_FRect{box.x + 6, box.y + 6, box.w - 12, box.h - 12}, t))
            ui.text_center_in(box.x, box.w, box.y + box.h / 2 - 4, "no map", colors::kDim);
    }
    // Name and length.
    {
        Color k = colors::kText;
        k.a = u8(255 * t);
        ui.fill_round(14, 214, 380, 40, 6, Color{0, 0, 0, u8(150 * t)});
        ui.text(24, 222, Ui::clip(c.name, 360), k);
        u32 m = length_m_ ? length_m_(c.label) : 0;
        if (m) {
            char buf[64];
            std::snprintf(buf, sizeof buf, "Length %.3f km  (%.3f miles)", double(m) / 1000.0, double(m) / 1609.344);
            ui.text(24, 238, buf, colors::kDim);
        } else {
            ui.text(24, 238, c.label.rfind("r_", 0) == 0 ? "Reverse layout" : " ", colors::kDim);
        }
    }

    // The icon strip.
    constexpr float kStep = 59, kIconW = 55, kIconH = 42, kY = 266;
    strip_x_ += (strip_target(n, sel_, kStep, kIconW) - strip_x_) * 0.3f;
    ui.fill(0, kY - 5, Ui::kWidth, kIconH + 10, kStripBack);
    SDL_Rect clip{20, int(kY - 4), 600, int(kIconH + 8)};
    SDL_SetRenderClipRect(app.renderer(), &clip);
    for (int i = 0; i < n; ++i) {
        float x = strip_x_ + float(i) * kStep;
        if (x + kIconW < 20 || x > 620) continue;
        const PickerCourse& e = (*courses_)[size_t(i)];
        bool f = i == sel_;
        if (!art.course_icon(app, e.label, SDL_FRect{x, kY, kIconW, kIconH}, f ? 1.0f : 0.7f)) {
            ui.fill_round(x, kY, kIconW, kIconH, 3, Color{50, 54, 70});
            std::vector<std::string> lines = Ui::wrap(e.name, kIconW - 4);
            for (size_t l = 0; l < lines.size() && l < 3; ++l)
                ui.text_center_in(x, kIconW, kY + 4 + float(l) * 12, lines[l], f ? colors::kAccent : colors::kDim);
        }
        if (f) {
            ui.frame_round(x - 2, kY - 2, kIconW + 4, kIconH + 4, 3, 1, colors::kAccent);
            Color glow{255, 255, 255, u8(70 * (pulse(pulse_) - 0.5f) * 2)};
            ui.fill(x, kY, kIconW, kIconH, glow);
        } else if (hovering(pointer_, {x, kY, kIconW, kIconH})) {
            ui.frame_round(x - 2, kY - 2, kIconW + 4, kIconH + 4, 3, 1, colors::kOutline);
        }
        const float x0 = std::max(x, 20.0f), x1 = std::min(x + kIconW, 620.0f);
        if (x1 > x0) hits_.add({x0, kY - 2, x1 - x0, kIconH + 4}, kStrip, i);
    }
    SDL_SetRenderClipRect(app.renderer(), nullptr);
    if (sel_ > 0) {
        ui.text(6, kY + 17, "<", colors::kAccent);
        hits_.add({0, kY - 4, 20, kIconH + 8}, kStripArrow, -1);
    }
    if (sel_ + 1 < n) {
        ui.text_right(Ui::kWidth - 6, kY + 17, ">", colors::kAccent);
        hits_.add({Ui::kWidth - 20, kY - 4, 20, kIconH + 8}, kStripArrow, 1);
    }
    footer_actions(ui, "{Left/Right}: course ({L1}/{R1}: x10)", {{"{Cross}: choose", 0}, {back_, 1}}, hits_,
                   kFooter, pointer_);
}


// --- Race Edition: the pickers in Gran Turismo 3: Sport's look (set_sport; the mockup approved 2026-12-10) ----------------
// Over the home menu (its scene and top bar) like the custom race: the tilted heading, glass cards, the red torn bar on what
// is focused. Design units (sport::View) throughout; the hits in UI units as the other pages'.

namespace {

double sport_dt(u64& tick) {
    const u64 now = SDL_GetTicksNS();
    const double dt = tick ? double(now - tick) / 1e9 : 1.0 / 60;
    tick = now;
    return std::clamp(dt, 0.0, 0.1);
}

sport::View sport_begin(App& app, Ui& ui, u64& tick, float* sx, float* sy, bool dim = true) {
    using namespace sport;
    g_pixel = 1.0f / ui_font::pixels_per_unit(ui.renderer());
    const sport::View v = fit_view(ui, sx, sy);
    if (!draw_backdrop(app, ui, sport_dt(tick), g_tab))
        quad(ui.renderer(), 0, 0, ui.width(), ui.height(), Color{34, 22, 20}, Color{22, 18, 20}, Color{10, 8, 9}, Color{16, 10, 9});
    if (dim) ui.fill(0, v.y(100), ui.width(), ui.height() - v.y(100), Color{0, 0, 0, 60});
    return v;
}

constexpr Color kSportGlass{18, 14, 15, 196};

// The red torn bar under what is focused (the shard's look, held still), with its white sliver above; UI units.
void focus_bar(SDL_Renderer* r, const sport::View& v, float X, float Y, float W, float H, float alpha = 1) {
    using namespace sport;
    const SDL_FPoint p[6] = {{X, Y + H * 0.08f}, {X + W * 0.58f, Y}, {X + W, Y + H * 0.06f},
                             {X + W * 0.98f, Y + H}, {X + W * 0.36f, Y + H * 0.92f}, {X + W * 0.01f, Y + H}};
    const Color hi = with_alpha(kRedHi, alpha), mid = with_alpha(kRed, alpha), lo = with_alpha(kRedDeep, alpha);
    const Color c[6] = {hi, mid, mid, lo, mid, mid};
    fan(r, p, 6, c);
    poly(r, {{X + W * 0.03f, Y + v.s(3)}, {X + W * 1.01f, Y - v.s(6)}, {X + W, Y - v.s(2)}, {X + W * 0.05f, Y + v.s(4)}},
         with_alpha(Color{255, 255, 255}, alpha));
}

// `s` cut to `w` (UI units) in style `st`.
std::string fit(const sport::Style& st, std::string s, float w) {
    if (sport::text_w(st, s) <= w) return s;
    while (s.size() > 1 && sport::text_w(st, s + "...") > w) s.pop_back();
    return s + "...";
}

void sport_prompts(Ui& ui, const sport::View& v, float sy, const std::string& left, const std::string& right = {}) {
    ui.text_face(FontFace::Wide, v.s(16), v.x(44), v.y(1054 + sy), left, Color{214, 210, 206});
    if (!right.empty()) {
        const float w = ui_font::width(FontFace::Wide, v.s(16), Ui::expand_prompts(right));
        ui.text_face(FontFace::Wide, v.s(16), v.x(1876 + v.w - sport::kDesignW) - w, v.y(1054 + sy), right, Color{214, 210, 206});
    }
}

std::string upper_ascii(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

int CarPicker::sport_vertical(int from, int v) const {
    const int n = int(groups_.size());
    if (sport_tiles_.size() != size_t(n)) return std::clamp(from + v * 6, 0, std::max(0, n - 1));
    const int row = sport_tiles_[size_t(from)].first + v, col = sport_tiles_[size_t(from)].second;
    int best = -1;
    for (int i = 0; i < n; ++i)
        if (sport_tiles_[size_t(i)].first == row && (best < 0 || std::abs(sport_tiles_[size_t(i)].second - col) <
                                                                   std::abs(sport_tiles_[size_t(best)].second - col)))
            best = i;
    return best < 0 ? from : best;
}

void CarPicker::render_sport_groups(App& app, Ui& ui) {
    using namespace sport;
    float sx = 0, sy = 0;
    const sport::View v = sport_begin(app, ui, sport_tick_, &sx, &sy);
    SDL_Renderer* r = ui.renderer();
    heading(ui, v, "CHOOSE A CAR", sport_context_, 1);
    const float box_w = can_search() ? 546 : 0;
    if (can_search()) render_search_box(ui, v, 1876 + sx - box_w, 222, box_w);
    if (!search_.empty()) return render_found(app, ui, v, sx, sy);

    // The pages: Makers, Race classes, Themes (L1 / R1).
    const float ty = 262;
    float tx = 44;
    if (has_classes_ || has_race_) {
        for (int t = 0; t < kViews; ++t) {
            if (!offered(t)) continue;
            const std::string name = upper_ascii(kViewNames[t]);
            const bool on = t == view_;
            Style st;
            st.em = v.s(28), st.color = on ? Color{255, 255, 255} : kDim;
            const float w = text_w(st, name) / v.k;
            label(ui, v.x(tx + 20), v.y(ty), name, st);
            if (on)
                poly(r, {{v.x(tx + 12), v.y(ty + 14)}, {v.x(tx + 28 + w), v.y(ty + 6)}, {v.x(tx + 27 + w), v.y(ty + 10)}, {v.x(tx + 14), v.y(ty + 15)}},
                     kRed);
            hits_.add({v.x(tx), v.y(ty - 34), v.s(w + 40), v.s(50)}, kTab, t);
            tx += w + 40;
        }
        ui.text_face(FontFace::Wide, v.s(11), v.x(tx + 14), v.y(ty - 6), "L1 / R1", kFaint);
    }
    if (!lock_label_.empty()) {
        const std::string f = "ONLY " + upper_ascii(lock_label_) + " CARS";
        const float w = ui_font::width(FontFace::Wide, v.s(12), f);
        ui.text_face(FontFace::Wide, v.s(12), v.x(1876 + sx - (box_w > 0 ? box_w + 24 : 0)) - w, v.y(ty - 6), f, kAmber);
    } else if (allowed_) {
        const std::string f = std::string("{Square} ONLY CARS THIS LOBBY ALLOWS: ") + (allowed_only_ ? "ON" : "OFF");
        const float w = ui_font::width(FontFace::Wide, v.s(12), Ui::expand_prompts(f));
        ui.text_face(FontFace::Wide, v.s(12), v.x(1876 + sx) - w, v.y(ty - 6), f, kDim);
        hits_.add({v.x(1876 + sx) - w, v.y(ty - 30), w, v.s(40)}, kFilter);
    }

    std::string left = groups_.empty() ? "" : "{Cross} Its cars    ";
    left += "{Triangle} Back";
    if (has_classes_ || has_race_) left += "    {L1} {R1} Makers \xc2\xb7 Race classes \xc2\xb7 Themes";
    if (can_search()) left += "    {Square} Search";
    if (groups_.empty()) {
        const std::string msg = !lock_label_.empty() ? "No " + lock_label_ + " cars on this page: try another ({L1} {R1})."
                                : filtering() ? "No car on this page meets this lobby's rules." : "No cars here.";
        ui.text_face(FontFace::Body, v.s(22), v.x(44), v.y(360), msg, kInk);
        sport_tiles_.clear();
        sport_prompts(ui, v, sy, left);
        return;
    }

    // The tiles, under a heading at each region (makers) or kind of class; the rows break at each heading.
    const float X0 = 44, X1 = 1876 + sx, top = 296, bottom = 984 + sy, gap = 10, th = 120, head = 40;
    const int cols = std::max(4, int((X1 - X0 + gap) / 290));
    const float tw = (X1 - X0 - gap * float(cols - 1)) / float(cols);
    auto section = [&](const Group& g) -> std::string {
        if (g.tone == kModTone) return "YOUR MODS";
        if (view_ == kMakers) return g.maker.empty() ? "GT MODE GARAGE" : g.region >= 0 ? upper_ascii(art_->region_name(app, g.region)) : "OTHER MAKERS";
        if (view_ == kRaceClasses) {
            static const char* const kKinds[] = {"ROAD", "RACE", "RALLY", "ONE-MAKE", "OPEN", "OTHER"};
            return kKinds[std::clamp(g.tone, 0, 5)];
        }
        if (view_ == kThemes) return g.sub == "Race series" ? "RACE SERIES" : g.tone == 5 ? "OTHER" : "THEMES";
        return {};
    };
    struct Head {
        float y;
        std::string text;
        int region;
    };
    std::vector<Head> heads;
    std::vector<float> ys(groups_.size());
    sport_tiles_.assign(groups_.size(), {0, 0});
    float y = 0;
    int row = 0, col = 0;
    std::string prev = "\x01";
    for (size_t i = 0; i < groups_.size(); ++i) {
        const std::string sec = section(groups_[i]);
        if (sec != prev) {
            if (col) col = 0, ++row, y += th + gap;
            if (!sec.empty()) heads.push_back({y, sec, view_ == kMakers ? groups_[i].region : -1}), y += head;
            prev = sec;
        }
        ys[i] = y, sport_tiles_[i] = {row, col};
        if (++col == cols) col = 0, ++row, y += th + gap;
    }
    const float content = y + (col ? th : 0), view_h = bottom - top;
    {
        const float fy = ys[size_t(group_)];
        float target = std::clamp(sport_scroll_, fy + th - view_h, fy - head);
        target = std::clamp(target, 0.0f, std::max(0.0f, content - view_h));
        sport_scroll_ += (target - sport_scroll_) * 0.3f;
        if (std::abs(target - sport_scroll_) < 0.5f) sport_scroll_ = target;
    }
    const SDL_Rect clip{int(v.x(X0 - 20)), int(v.y(top)), int(std::ceil(v.s(X1 - X0 + 40))), int(std::ceil(v.s(view_h)))};
    SDL_SetRenderClipRect(r, &clip);
    for (const Head& h : heads) {
        const float hy = top + h.y - sport_scroll_;
        if (hy + head < top || hy > bottom) continue;
        float hx = v.x(X0 + 4);
        if (h.region >= 0 && art_->region_flag(app, h.region, SDL_FRect{hx, v.y(hy + 12), v.s(22), v.s(16)})) hx += v.s(32);
        ui.text_face(FontFace::Wide, v.s(11), hx, v.y(hy + 26), h.text, kFaint);
        const float lw = ui_font::width(FontFace::Wide, v.s(11), h.text);
        ui.fill(hx + lw + v.s(12), v.y(hy + 21), v.x(X1) - (hx + lw + v.s(12)), std::max(1.0f, v.s(1)), kLine);
    }
    for (size_t i = 0; i < groups_.size(); ++i) {
        const float x = X0 + float(sport_tiles_[i].second) * (tw + gap), yy = top + ys[i] - sport_scroll_;
        if (yy + th < top || yy > bottom) continue;
        const Group& g = groups_[i];
        const bool f = int(i) == group_;
        const float X = v.x(x), Y = v.y(yy), W = v.s(tw), H = v.s(th);
        ui.fill(X, Y, W, H, kSportGlass);
        if (f) focus_bar(r, v, X, Y, W, H);
        const std::string count = std::to_string(g.cars.size()) + (g.cars.size() == 1 ? " CAR" : " CARS");
        const Color white{255, 255, 255};
        if (g.tone >= 0) { // a race class or theme: its group's stripe, its name, the line under it, the count
            const Color tone = kTones[std::clamp(g.tone, 0, kModTone)];
            poly(r, {{X + v.s(16), Y + v.s(18)}, {X + v.s(22), Y + v.s(18)}, {X + v.s(18), H + Y - v.s(18)}, {X + v.s(12), Y + H - v.s(18)}},
                 f ? white : tone);
            Style ns;
            ns.em = v.s(28), ns.color = f ? white : kCream;
            const bool mod = g.tone == kModTone;
            std::string first = g.title, second; // (a mod's title: on two lines when it needs them)
            while (mod && text_w(ns, first) > W - v.s(48)) {
                const size_t p = first.rfind(' ');
                if (p == std::string::npos || p == 0) break;
                second = first.substr(p + 1) + (second.empty() ? "" : " " + second), first.resize(p);
            }
            label(ui, X + v.s(34), Y + v.s(second.empty() ? 48 : 42), fit(ns, first, W - v.s(48)), ns);
            if (!second.empty()) label(ui, X + v.s(34), Y + v.s(74), fit(ns, second, W - v.s(48)), ns);
            else if (!g.sub.empty() && !mod) ui.text_face(FontFace::Body, v.s(16), X + v.s(34), Y + v.s(76), g.sub, f ? white : kDim);
            ui.text_face(FontFace::Wide, v.s(10), X + v.s(34), Y + v.s(108), count, f ? white : kDim);
        } else {
            bool drawn = false;
            if (view_ == kClasses) drawn = art_->class_logo(app, g.cls, SDL_FRect{X + v.s(20), Y + v.s(12), W - v.s(40), v.s(78)});
            else if (!g.maker.empty()) {
                art_->region_flag(app, g.region, SDL_FRect{X + v.s(10), Y + v.s(10), v.s(24), v.s(18)}, f ? 1.0f : 0.8f);
                drawn = art_->maker_logo(app, g.maker, SDL_FRect{X + v.s(36), Y + v.s(12), W - v.s(72), v.s(74)});
            }
            if (!drawn) { // (no logo: the name in its place)
                Style ns;
                ns.em = v.s(30), ns.color = f ? white : kCream;
                const std::string t = fit(ns, g.maker.empty() && view_ == kMakers ? "Garage" : g.title, W - v.s(30));
                label(ui, X + W / 2 - text_w(ns, t) / 2, Y + v.s(64), t, ns);
            }
            const float cw = ui_font::width(FontFace::Wide, v.s(10), count);
            ui.text_face(FontFace::Wide, v.s(10), X + W / 2 - cw / 2, Y + v.s(108), count, f ? white : kDim);
        }
        const float y0 = std::max(Y, v.y(top)), y1 = std::min(Y + H, v.y(bottom));
        if (y1 > y0) hits_.add({X, y0, W, y1 - y0}, kTile, int(i));
    }
    SDL_SetRenderClipRect(r, nullptr);
    if (content > view_h) { // a thin scrollbar
        const float bh = view_h * view_h / content, by = top + (view_h - bh) * sport_scroll_ / (content - view_h);
        ui.fill(v.x(X1 + 14), v.y(by), v.s(3), v.s(bh), Color{255, 255, 255, 70});
    }
    sport_prompts(ui, v, sy, left);
}

void CarPicker::event(App& app, const SDL_Event& e) {
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) via_pad_ = true;
    else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) via_pad_ = false;
    if (keyboard_.is_open()) {
        key_pointer_.event(e);
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.key != SDLK_UP && e.key.key != SDLK_DOWN && e.key.key != SDLK_LEFT && e.key.key != SDLK_RIGHT)
            app.menu().suppress();
    } else {
        pointer_.event(e);
    }
    if (!typing_) return;
    if (e.type == SDL_EVENT_KEY_DOWN && !keyboard_.is_open()) app.menu().suppress(); // the keys typed are no menu input
    const std::string was = search_;
    const TextKeyboard::Result r = text_field_event(e, search_, false);
    if (search_ != was) find_cars();
    if (r != TextKeyboard::Result::None) end_search(app, r == TextKeyboard::Result::Done);
}

void CarPicker::begin_search(App& app) {
    if (typing_) return;
    picker_sound(app, "ok");
    in_group_ = from_search_ = on_groups_button_ = false; // (the results take the tiles' page)
    from_groups_ = true;
    typing_ = true;
    const bool ours = use_game_keyboard(app, via_pad_);
    start_text_input(app.window(), ours);
    if (ours) keyboard_.open("Search cars", "Done", false);
}

void CarPicker::end_search(App& app, bool keep) {
    if (!keep) search_.clear(), found_.cars.clear();
    typing_ = false;
    keyboard_.close(), key_pointer_.clear();
    stop_text_input(app.window());
    app.menu().suppress();
}

void CarPicker::find_cars() {
    const game::RaceClasses& rc = game::race_classes();
    if (keys_.size() != cars_->size()) {
        keys_.assign(cars_->size(), "");
        for (size_t i = 0; i < cars_->size(); ++i) {
            const PickerCar& c = (*cars_)[i];
            if (!c.arcade.empty() || (filtering() && !allowed_(int(i)))) continue;
            std::string k = c.name + " " + net::plain_name(c.name) + " " + ascii(c.maker);
            if (const game::CarClassEntry* e = rc.car(c.label))
                for (const std::string& id : {e->class_id, std::string(e->theme_id), e->pack})
                    if (!id.empty()) k += " " + game::group_name(id);
            keys_[i] = to_lower(k);
        }
    }
    std::vector<std::string> words;
    const std::string search = to_lower(search_);
    for (std::string_view w : split(search, ' '))
        if (!w.empty()) words.emplace_back(w);
    found_ = {};
    found_.title = "\"" + search_ + "\"";
    found_sel_ = 0;
    if (words.empty()) return;
    std::vector<int> rest; // (a car whose class or mod has the words, after those whose own name does)
    for (size_t i = 0; i < keys_.size(); ++i) {
        const auto has = [&](const std::string& in) {
            return std::all_of(words.begin(), words.end(), [&](const std::string& w) { return in.find(w) != std::string::npos; });
        };
        if (keys_[i].empty() || !has(keys_[i])) continue;
        const PickerCar& c = (*cars_)[i];
        (has(to_lower(ascii(c.maker) + " " + c.name + " " + net::plain_name(c.name))) ? found_.cars : rest).push_back(int(i));
    }
    found_.cars.insert(found_.cars.end(), rest.begin(), rest.end());
}

void CarPicker::open_found(App& app, int i) {
    if (i < 0 || i >= int(found_.cars.size())) return;
    picker_sound(app, "ok");
    const int car = found_.cars[size_t(i)], keep = car == car_ ? paint_ : 0;
    found_sel_ = i;
    from_search_ = from_groups_ = in_group_ = true;
    pos_ = i, car_ = car, paint_ = keep, paint_y_ = float(keep), pulse_ = 0;
    strip_x_ = strip_target(int(found_.cars.size()), i, kStripStep, kStripIconW);
}

CarPicker::Result CarPicker::update_found(App& app) {
    const MenuInput& m = app.menu();
    const int n = int(found_.cars.size());
    if (const int d = m.horizontal() + m.vertical() * 3; d && n) {
        int to = found_sel_ + d;
        if (to >= n && d >= 3 && found_sel_ / 3 < (n - 1) / 3) to = n - 1; // (down into a shorter last row)
        if (to < 0 || to >= n) picker_sound(app, "disable");
        else picker_sound(app, "cursor"), found_sel_ = to;
    }
    if (m.pressed(PadButton::Cross)) open_found(app, found_sel_);
    else if (m.pressed(PadButton::Triangle) || m.pressed(PadButton::Circle)) return footer_action(app, kBack);
    return Result::None;
}

// The search box, as the Mod Shop's.
void CarPicker::render_search_box(Ui& ui, const sport::View& v, float x, float y, float w) {
    using namespace sport;
    const float h = 48, t = typing_ || !search_.empty() ? 2 : 1;
    ui.fill(v.x(x), v.y(y), v.s(w), v.s(h), kSportGlass);
    const Color line = typing_ || !search_.empty() ? kRedHi : Color{255, 255, 255, 70};
    ui.fill(v.x(x), v.y(y), v.s(w), v.s(t), line), ui.fill(v.x(x), v.y(y + h - t), v.s(w), v.s(t), line);
    ui.fill(v.x(x), v.y(y), v.s(t), v.s(h), line), ui.fill(v.x(x + w - t), v.y(y), v.s(t), v.s(h), line);
    std::string s = search_;
    while (s.size() > 1 && ui_font::width(FontFace::Title, v.s(21), s) > v.s(w - 170)) s.erase(0, 1); // (its end stays in view)
    float tw = 0;
    if (!s.empty()) tw = ui_font::width(FontFace::Title, v.s(21), s), ui.text_face(FontFace::Title, v.s(21), v.x(x + 20), v.y(y + 32), s, kInk);
    else if (!typing_) ui.text_face(FontFace::Title, v.s(21), v.x(x + 20), v.y(y + 32), "Search all cars", kFaint);
    if (typing_ && frame_ / 30 % 2 == 0) ui.fill(v.x(x + 21) + tw, v.y(y + 12), v.s(2), v.s(24), kInk);
    if (!typing_) {
        const std::string p = Ui::expand_prompts("{Square}");
        ui.text_face(FontFace::Wide, v.s(13), v.x(x + w - 16) - ui_font::width(FontFace::Wide, v.s(13), p), v.y(y + 30), p, kDim);
    }
    hits_.add({v.x(x), v.y(y), v.s(w), v.s(h)}, kSearch);
}

// The results: a card a car, three across, with its picture, name, maker and class.
void CarPicker::render_found(App& app, Ui& ui, const sport::View& v, float sx, float sy) {
    using namespace sport;
    SDL_Renderer* r = ui.renderer();
    const Color white{255, 255, 255};
    const int n = int(found_.cars.size());
    Style hs;
    hs.em = v.s(28), hs.color = white;
    label(ui, v.x(64), v.y(262), "SEARCH RESULTS", hs);
    ui.text_face(FontFace::Wide, v.s(12), v.x(64) + text_w(hs, "SEARCH RESULTS") + v.s(28), v.y(256), std::to_string(n) + (n == 1 ? " CAR" : " CARS"), kDim);
    const float X0 = 44, X1 = 1876 + sx, top = 296, bottom = 984 + sy, gap = 16, th = 158, tw = (X1 - X0 - gap * 2) / 3, view_h = bottom - top;
    if (!n) {
        ui.fill(v.x(X0), v.y(top), v.s(X1 - X0), v.s(150), kSportGlass);
        Style ns;
        ns.em = v.s(36), ns.color = kCream;
        label(ui, v.x(X0 + 40), v.y(top + 66), "No cars found", ns);
        ui.text_face(FontFace::Body, v.s(21), v.x(X0 + 40), v.y(top + 108),
                     lock_label_.empty() ? "Try part of a name, a maker, a class or a mod." : "Only " + lock_label_ + " cars are looked in here.", kInk);
    }
    const float content = float((n + 2) / 3) * (th + gap) - gap, fy = float(found_sel_ / 3) * (th + gap);
    const float target = std::clamp(std::clamp(found_scroll_, fy + th - view_h, fy), 0.0f, std::max(0.0f, content - view_h));
    found_scroll_ += (target - found_scroll_) * 0.3f;
    if (std::abs(target - found_scroll_) < 0.5f) found_scroll_ = target;
    const SDL_Rect clip{int(v.x(X0 - 20)), int(v.y(top - 8)), int(std::ceil(v.s(X1 - X0 + 40))), int(std::ceil(v.s(view_h + 8)))};
    SDL_SetRenderClipRect(r, &clip);
    for (int i = 0; i < n; ++i) {
        const float x = X0 + float(i % 3) * (tw + gap), y = top + float(i / 3) * (th + gap) - found_scroll_;
        if (y + th < top - 8 || y > bottom) continue;
        const PickerCar& c = (*cars_)[size_t(found_.cars[size_t(i)])];
        const bool f = i == found_sel_;
        const float X = v.x(x), Y = v.y(y), W = v.s(tw), H = v.s(th);
        ui.fill(X, Y, W, H, kSportGlass);
        if (f) focus_bar(r, v, X, Y, W, H);
        const SDL_FRect pic{X + v.s(18), Y + v.s(22), v.s(210), v.s(114)};
        ui.fill(pic.x, pic.y, pic.w, pic.h, Color{0, 0, 0, 90});
        if (!art_->car_icon(app, car_icon_name(c), pic)) art_->car_icon(app, c.label, pic);
        // (its tag, "(GT4)" after its name in the lists, in the corner)
        std::string name = c.name.rfind("Garage: ", 0) == 0 ? c.name.substr(8) : c.name, tag = c.garage >= 0 ? "GARAGE" : "";
        if (const size_t p = name.rfind(" ("); c.mod && p != std::string::npos && name.back() == ')') tag = upper_ascii(name.substr(p + 2, name.size() - p - 3)), name.resize(p);
        const float tx = X + v.s(250), room = W - v.s(268);
        if (!tag.empty()) ui.text_face(FontFace::Wide, v.s(11), X + W - v.s(18) - ui_font::width(FontFace::Wide, v.s(11), tag), Y + v.s(28), tag, f ? white : kDim);
        Style ns;
        ns.em = v.s(30), ns.color = f ? white : kCream;
        label(ui, tx, Y + v.s(66), fit(ns, name, room), ns);
        std::string maker = ascii(c.maker);
        if (maker == upper_ascii(maker)) maker = title_case(maker); // (the database's are in capitals; a mod's as it writes it)
        ui.text_face(FontFace::Body, v.s(18), tx, Y + v.s(94), maker, f ? white : kInk);
        std::string cls;
        if (const game::CarClassEntry* e = game::race_classes().car(c.label)) cls = game::group_name(e->pack.empty() ? e->class_id : e->pack);
        cls = upper_ascii(cls);
        while (cls.size() > 4 && ui_font::width(FontFace::Wide, v.s(11), cls) > room) cls.pop_back();
        ui.text_face(FontFace::Wide, v.s(11), tx, Y + v.s(124), cls, f ? white : kAmber);
        const float y0 = std::max(Y, v.y(top)), y1 = std::min(Y + H, v.y(bottom));
        if (y1 > y0) hits_.add({X, y0, W, y1 - y0}, kFound, i);
    }
    SDL_SetRenderClipRect(r, nullptr);
    if (content > view_h) { // a thin scrollbar
        const float bh = view_h * view_h / content, by = top + (view_h - bh) * found_scroll_ / (content - view_h);
        ui.fill(v.x(X1 + 14), v.y(by), v.s(3), v.s(bh), Color{255, 255, 255, 70});
    }
    sport_prompts(ui, v, sy, typing_ ? "Type a name, a maker, a class or a mod" : (n ? "{Cross} See the car    " : "") + std::string("{Square} Type again    {Triangle} Clear the search"));
}

void CarPicker::render_sport_cars(App& app, Ui& ui) {
    using namespace sport;
    float sx = 0, sy = 0;
    const sport::View v = sport_begin(app, ui, sport_tick_, &sx, &sy);
    SDL_Renderer* r = ui.renderer();
    const Group& g = group();
    const PickerCar& c = (*cars_)[size_t(car_)];
    const int n = int(g.cars.size());
    if (can_search()) render_search_box(ui, v, 1876 + sx - 546, 154, 546);
    const Color white{255, 255, 255};
    heading(ui, v, "CHOOSE A CAR",
            sport_context_ + (sport_context_.empty() ? "" : " \xc2\xb7 ") + g.title + " \xc2\xb7 " + std::to_string(n) + (n == 1 ? " car" : " cars"), 1);

    const float right = 1876 + sx, cardw = 624, cx = right - cardw, stage_r = cx - 28, stage_b = 844 + sy;
    const std::vector<PaintInfo> pal = paints(app, c);
    const int paint = c.garage >= 0 ? c.paint : std::clamp(paint_, 0, std::max(0, int(pal.size()) - 1));

    // The stage: the car turning, its maker, name and facts over it.
    {
        const float X = v.x(44), Y = v.y(226), W = v.s(stage_r - 44), H = v.y(stage_b) - v.y(226);
        ui.fill(X, Y, W, H, Color{18, 14, 15, 150});
        quad(r, X, Y + H * 0.55f, W, H * 0.45f, Color{0, 0, 0, 0}, Color{0, 0, 0, 0}, Color{0, 0, 0, 120}, Color{0, 0, 0, 120});
        turntable_.draw(app, SDL_FRect{X + W * 0.2f, Y + v.s(70), W * 0.78f, H - v.s(80)}, *db_, c, paint, *art_);
        float ny = 0;
        if (art_->maker_logo(app, c.maker, SDL_FRect{X + v.s(30), Y + v.s(24), v.s(200), v.s(50)})) ny = 60;
        else if (!c.arcade.empty() && art_->class_logo(app, c.arcade_class, SDL_FRect{X + v.s(30), Y + v.s(24), v.s(120), v.s(50)})) ny = 60;
        Style ns;
        ns.em = v.s(52), ns.color = kCream;
        const std::string name = c.name.rfind("Garage: ", 0) == 0 ? c.name.substr(8) : c.name;
        label(ui, X + v.s(30), Y + v.s(74 + ny), fit(ns, name, W - v.s(60)), ns);
        std::string facts;
        for (const auto& [k, val] : specs(app, c))
            if (k == "Class" || k == "Drive" || k == "Weight") facts += (facts.empty() ? "" : " \xc2\xb7 ") + val;
            else if (k == "Power") facts += (facts.empty() ? "" : " \xc2\xb7 ") + val.substr(0, val.find(" /"));
        ui.text_face(FontFace::Wide, v.s(12), X + v.s(30), Y + v.s(104 + ny), upper_ascii(facts), kAmber);
        const std::string cnt = "CAR " + std::to_string(pos_ + 1) + " OF " + std::to_string(n);
        const float cw = ui_font::width(FontFace::Wide, v.s(11), cnt);
        ui.text_face(FontFace::Wide, v.s(11), X + W - cw - v.s(24), Y + v.s(40), cnt, kFaint);
        // The way to the maker / class page (also Up from the first colour).
        const std::string go = "{Circle} " + (from_search_ ? std::string("SEARCH RESULTS") : "ALL " + upper_ascii(kViewLower[view_])) + " \xe2\x80\xba";
        const float gw = ui_font::width(FontFace::Wide, v.s(11), Ui::expand_prompts(go));
        const float gx = X + v.s(30), gy = Y + H - v.s(52);
        ui.fill(gx, gy, gw + v.s(20), v.s(30), on_groups_button_ ? kRed : Color{0, 0, 0, 140});
        ui.text_face(FontFace::Wide, v.s(11), gx + v.s(10), gy + v.s(20), go, white);
        hits_.add({gx, gy, gw + v.s(20), v.s(30)}, kGroupsButton);
        const std::string note = note_ ? note_(car_, paint) : "";
        if (!note.empty()) ui.text_face(FontFace::Body, v.s(17), gx + gw + v.s(40), gy + v.s(21), note, Color{255, 120, 100});
    }

    // The car's facts.
    const std::vector<std::pair<std::string, std::string>> sp = specs(app, c);
    const float spec_h = 34 + float(sp.size()) * 50;
    {
        const float X = v.x(cx), Y = v.y(226), W = v.s(cardw);
        ui.fill(X, Y, W, v.s(spec_h), kSportGlass);
        ui.fill(X, Y, W, v.s(34), Color{0, 0, 0, 64});
        ui.text_face(FontFace::Wide, v.s(11), X + v.s(24), Y + v.s(25), "THE CAR", kFaint);
        float y = 34;
        for (size_t k = 0; k < sp.size(); ++k, y += 50) {
            ui.text_face(FontFace::Wide, v.s(11), X + v.s(24), Y + v.s(y + 31), upper_ascii(sp[k].first), kFaint);
            if (k == 0) {
                Style vs;
                vs.em = v.s(24), vs.color = kCream;
                label(ui, X + v.s(174), Y + v.s(y + 33), fit(vs, sp[k].second, W - v.s(190)), vs);
            } else {
                ui.text_face(FontFace::Body, v.s(19), X + v.s(174), Y + v.s(y + 32), sp[k].second, kInk);
            }
            if (k + 1 < sp.size()) ui.fill(X, Y + v.s(y + 50) - v.s(1), W, v.s(1), kLine);
        }
    }

    // The colours: a swatch and name each, the focused one on the red bar.
    {
        const float top = 226 + spec_h + 14, X = v.x(cx), Y = v.y(top), W = v.s(cardw), H = v.y(stage_b) - Y;
        ui.fill(X, Y, W, H, kSportGlass);
        ui.fill(X, Y, W, v.s(34), Color{0, 0, 0, 64});
        const int count = c.garage >= 0 ? 1 : int(pal.size()), cur = c.garage >= 0 ? 0 : paint;
        ui.text_face(FontFace::Wide, v.s(11), X + v.s(24), Y + v.s(25), "COLOUR", kFaint);
        const std::string of = std::to_string(cur + 1) + " OF " + std::to_string(count);
        const float ow = ui_font::width(FontFace::Wide, v.s(11), of);
        ui.text_face(FontFace::Wide, v.s(11), X + W - ow - v.s(24), Y + v.s(25), of, kFaint);
        sport_paint_box_ = {X, Y, W, H};
        const float rowh = 44, list_h = (H / v.k) - 40;
        const int vis = std::max(1, int(list_h / rowh));
        const float target = std::clamp(float(cur) - float(vis - 1) / 2, 0.0f, float(std::max(0, count - vis)));
        sport_paints_y_ += (target - sport_paints_y_) * 0.3f;
        const SDL_Rect clip{int(X), int(Y + v.s(38)), int(std::ceil(W)), int(std::ceil(H - v.s(38)))};
        SDL_SetRenderClipRect(r, &clip);
        for (int i = 0; i < count; ++i) {
            const float ry = Y + v.s(40 + (float(i) - sport_paints_y_) * rowh);
            if (ry + v.s(rowh) < Y + v.s(38) || ry > Y + H) continue;
            const bool f = i == cur;
            if (f && !on_groups_button_) focus_bar(r, v, X + v.s(6), ry + v.s(3), W - v.s(12), v.s(rowh - 6));
            const u32 rgb = pal[size_t(c.garage >= 0 ? 0 : i)].rgb;
            const Color sw{u8(rgb), u8(rgb >> 8), u8(rgb >> 16), 255};
            const float sx0 = X + v.s(24), sy0 = ry + v.s(13), k = v.s(4);
            poly(r, {{sx0 + k - v.s(1), sy0 - v.s(1)}, {sx0 + v.s(29) + k, sy0 - v.s(1)}, {sx0 + v.s(29) - k, sy0 + v.s(19)}, {sx0 - k - v.s(1), sy0 + v.s(19)}},
                 Color{255, 255, 255, 130});
            poly(r, {{sx0 + k, sy0}, {sx0 + v.s(28) + k, sy0}, {sx0 + v.s(28) - k, sy0 + v.s(18)}, {sx0 - k, sy0 + v.s(18)}}, sw);
            std::string nm = c.garage >= 0 ? "Its own paint" : pal[size_t(i)].name;
            if (nm.empty()) nm = "Colour " + std::to_string(i + 1);
            ui.text_face(FontFace::Body, v.s(17), X + v.s(68), ry + v.s(28), nm, f ? white : kDim);
            if (c.garage < 0) hits_.add({X, std::max(ry, Y + v.s(38)), W, v.s(rowh)}, kPaint, i);
        }
        SDL_SetRenderClipRect(r, nullptr);
    }

    // The strip of the group's cars.
    {
        const float X0 = 44, X1 = right, sy0 = 860 + sy, sh = 124, step = 182, iw = 170, ih = 92;
        ui.fill(v.x(X0), v.y(sy0), v.s(X1 - X0), v.s(sh), kSportGlass);
        sport_strip_box_ = {v.x(X0), v.y(sy0), v.s(X1 - X0), v.s(sh)};
        sport_step_ = v.s(step);
        const float ax = X0 + 50, aw = X1 - X0 - 100;
        const float span = float(n) * step - (step - iw); // (a short strip sits in the middle)
        const float target = span <= aw ? (span - aw) / 2 : std::clamp(float(pos_) * step - (aw - iw) / 2, 0.0f, span - aw);
        sport_strip_ += (target - sport_strip_) * 0.3f;
        const SDL_Rect clip{int(v.x(ax)), int(v.y(sy0)), int(std::ceil(v.s(aw))), int(std::ceil(v.s(sh)))};
        SDL_SetRenderClipRect(r, &clip);
        for (int i = 0; i < n; ++i) {
            const float x = ax + float(i) * step - sport_strip_;
            if (x + iw < ax || x > ax + aw) continue;
            const bool f = i == pos_;
            const float grow = f ? 1.1f : 1;
            const float w = iw * grow, h = ih * grow, X = v.x(x + iw / 2 - w / 2), Y = v.y(sy0 + sh / 2 - h / 2);
            if (f) focus_bar(r, v, X, Y, v.s(w), v.s(h));
            const PickerCar& e = (*cars_)[size_t(g.cars[size_t(i)])];
            const SDL_FRect d{X + v.s(10), Y + v.s(8), v.s(w - 20), v.s(h - 16)};
            if (!art_->car_icon(app, car_icon_name(e), d, f ? 1.0f : 0.65f) && !art_->car_icon(app, e.label, d, f ? 1.0f : 0.65f)) {
                Style ns;
                ns.em = v.s(18), ns.color = f ? white : kDim;
                const std::string nm = fit(ns, e.name.rfind("Garage: ", 0) == 0 ? e.name.substr(8) : e.name, v.s(w - 16));
                label(ui, X + v.s(w) / 2 - text_w(ns, nm) / 2, Y + v.s(h / 2 + 6), nm, ns);
            }
            const float x0 = std::max(X, v.x(ax)), x1 = std::min(X + v.s(w), v.x(ax + aw));
            if (x1 > x0) hits_.add({x0, Y, x1 - x0, v.s(h)}, kStrip, i);
        }
        SDL_SetRenderClipRect(r, nullptr);
        if (pos_ > 0) {
            ui.text_face(FontFace::Body, v.s(30), v.x(X0 + 16), v.y(sy0 + sh / 2 + 10), "\xe2\x80\xb9", white);
            hits_.add({v.x(X0), v.y(sy0), v.s(50), v.s(sh)}, kStripArrow, -1);
        }
        if (pos_ + 1 < n) {
            ui.text_face(FontFace::Body, v.s(30), v.x(X1 - 30), v.y(sy0 + sh / 2 + 10), "\xe2\x80\xba", white);
            hits_.add({v.x(X1 - 50), v.y(sy0), v.s(50), v.s(sh)}, kStripArrow, 1);
        }
    }
    std::string left = "{Cross} Choose    {Triangle} Back    {Circle} " + (from_search_ ? std::string("Search results") : "All " + std::string(kViewLower[view_])) +
                       "    {Left/Right} Car    {Up/Down} Colour";
    if (can_search()) left += "    {Square} Search";
    if (allowed_ && lock_label_.empty()) left += allowed_only_ ? "    {Square} All cars" : "    {Square} Allowed only";
    sport_prompts(ui, v, sy, left, "{L1} {R1} \xc3\x97" "10");
}

void CoursePicker::render_sport(App& app, Ui& ui, PickerArt& art) {
    using namespace sport;
    float sx = 0, sy = 0;
    const sport::View v = sport_begin(app, ui, sport_tick_, &sx, &sy, false);
    SDL_Renderer* r = ui.renderer();
    const std::vector<int> strip = items();
    const int n = int(strip.size());
    const bool tracks = grouped() && level_ == 0, layouts = grouped() && level_ == 1;
    const PickerCourse& c = (*courses_)[size_t(shown())];
    const game::CourseTrack* track = tracks && n ? &tracks_[size_t(strip[size_t(std::clamp(focus_, 0, n - 1))])]
                                     : layouts ? &tracks_[size_t(track_)] : nullptr;
    const Color white{255, 255, 255};
    // The course's still under the top bar (the previous one fading out), darkened at the left and the bottom.
    {
        const float top = v.y(89);
        const SDL_FRect dst{0, top, ui.width(), ui.height() - top};
        const float t = std::clamp(float(fade_) / 12.0f, 0.0f, 1.0f);
        ui.fill(dst.x, dst.y, dst.w, dst.h, Color{10, 8, 9, 255});
        // (a course without a picture: white, GT3's logo clear of the name at the left and the map at the right)
        const bool plain = art.logo_course(app, c.label);
        auto still = [&](const std::string& label, float a) {
            if (!art.logo_course(app, label)) return void(art.course_still(app, label, dst, true, a));
            ui.fill(dst.x, dst.y, dst.w, dst.h, Color{255, 255, 255, u8(a * 255)});
            const float lx = tracks ? 1080.0f : 860.0f, lw = tracks ? 640.0f : 380.0f;
            art.gt3_logo(app, SDL_FRect{v.x(lx + sx * (tracks ? 0.7f : 0.4f)), v.y(250 + sy * 0.4f), v.s(lw), v.s(350)}, a);
        };
        if (prev_ >= 0 && t < 1) still((*courses_)[size_t(prev_)].label, 1);
        still(c.label, t);
        movie_.draw(app, c.label, dst, std::clamp(float(fade_ - 20) / 15.0f, 0.0f, 1.0f), fade_ >= 20);
        if (plain) { // dark under the text only: the left, and from the count over the strip down
            const float mid = v.x(560), end = v.x(1000), by = v.y(770 + sy), low = v.y(812 + sy);
            const Color dark{10, 8, 9, 235}, none{10, 8, 9, 0};
            ui.fill(0, top, mid, dst.h, dark);
            quad(r, mid, top, end - mid, dst.h, dark, none, none, dark);
            quad(r, 0, by, ui.width(), low - by, none, none, dark, dark);
            ui.fill(0, low, ui.width(), ui.height() - low, dark);
        } else {
        quad(r, 0, top, ui.width() * 0.6f, dst.h, Color{0, 0, 0, 190}, Color{0, 0, 0, 60}, Color{0, 0, 0, 60}, Color{0, 0, 0, 190});
        quad(r, ui.width() * 0.6f, top, ui.width() * 0.4f, dst.h, Color{0, 0, 0, 60}, Color{0, 0, 0, 120}, Color{0, 0, 0, 120}, Color{0, 0, 0, 60});
        const float by = v.y(560 + sy);
        quad(r, 0, by, ui.width(), ui.height() - by, Color{0, 0, 0, 0}, Color{0, 0, 0, 0}, Color{0, 0, 0, 200}, Color{0, 0, 0, 200});
        }
    }
    const std::string context = sport_context_.empty() ? hint_ : sport_context_;
    if (layouts) heading(ui, v, "CHOOSE A LAYOUT", context + " \xe2\x80\xba " + track->name, 1);
    else heading(ui, v, "CHOOSE A COURSE", context, 1);

    // Its logo, name and facts at the left, its map at the right.
    const float slide = (1 - std::clamp(float(fade_) / 12.0f, 0.0f, 1.0f)) * 30;
    art.course_logo(app, c.label, SDL_FRect{v.x(44 - slide), v.y(226), v.s(560), v.s(180)});
    Style ns;
    ns.em = v.s(60), ns.color = kCream;
    label(ui, v.x(44), v.y(480), fit(ns, tracks ? track->name : c.name, v.s(1100)), ns);
    {
        struct Fact {
            std::string cap, num, unit;
        };
        std::vector<Fact> facts;
        if (tracks && track->layouts.size() > 1) facts.push_back({"LAYOUTS", std::to_string(track->layouts.size()), ""});
        const u32 m = length_m_ ? length_m_(c.label) : 0;
        char buf[32];
        if (m) {
            std::snprintf(buf, sizeof buf, "%.2f", double(m) / 1000);
            facts.push_back({"LENGTH", buf, "KM"});
            std::snprintf(buf, sizeof buf, "%.2f", double(m) / 1609.344);
            facts.push_back({"MILES", buf, "MI"});
        }
        if (app.vfs() && !tracks) {
            auto it = grid_sizes_.find(c.label);
            if (it == grid_sizes_.end()) it = grid_sizes_.emplace(c.label, course_field_size(*app.vfs(), c.label)).first;
            if (it->second > 0) facts.push_back({"GRID", std::to_string(it->second), "CARS"});
        }
        if (!tracks && c.label.rfind("r_", 0) == 0) facts.push_back({"LAYOUT", "", "REVERSE"});
        float x = 44;
        const float y = 510, h = 76;
        for (const Fact& f : facts) {
            Style fs;
            fs.em = v.s(30), fs.color = kAmber;
            const float nw = f.num.empty() ? 0 : text_w(fs, f.num) / v.k + 6;
            const float uw = ui_font::width(FontFace::Wide, v.s(11), f.unit) / v.k;
            const float cw = ui_font::width(FontFace::Wide, v.s(10), f.cap) / v.k;
            const float w = std::max(cw, nw + uw) + 52;
            ui.fill(v.x(x), v.y(y), v.s(w), v.s(h), kSportGlass);
            ui.text_face(FontFace::Wide, v.s(10), v.x(x + 26), v.y(y + 26), f.cap, kFaint);
            if (!f.num.empty()) label(ui, v.x(x + 26), v.y(y + 62), f.num, fs);
            ui.text_face(FontFace::Wide, v.s(11), v.x(x + 26 + nw), v.y(y + 60), f.unit, f.num.empty() ? kInk : kDim);
            x += w + 1;
        }
    }
    if (!tracks) { // (the tracks' page has no map: each layout's is on the layouts' page)
        const float X = v.x(1876 + sx - 600), Y = v.y(226), W = v.s(600), H = v.s(330);
        ui.fill(X, Y, W, H, kSportGlass);
        ui.text_face(FontFace::Wide, v.s(11), X + v.s(22), Y + v.s(30), "LAYOUT", kFaint);
        if (!art.course_map(app, c.label, SDL_FRect{X + v.s(30), Y + v.s(46), W - v.s(60), H - v.s(66)}))
            ui.text_face(FontFace::Body, v.s(17), X + v.s(22), Y + H / 2, "No map", kDim);
    }

    // The strip of the courses.
    {
        const float X0 = 0, X1 = v.w, sy0 = 844 + sy, sh = 140, step = 222, iw = 208, ih = 112;
        ui.fill(0, v.y(sy0), ui.width(), v.s(sh), Color{10, 8, 9, 150});
        const std::string cnt = std::string(tracks ? "TRACK " : layouts ? "LAYOUT " : "COURSE ") + std::to_string(focus_ + 1) + " OF " +
                                std::to_string(n);
        const float cw = ui_font::width(FontFace::Wide, v.s(11), cnt);
        ui.text_face(FontFace::Wide, v.s(11), v.x(1876 + sx) - cw, v.y(sy0 - 16), cnt, kDim);
        sport_step_ = v.s(step);
        const float ax = X0 + 60, aw = X1 - X0 - 120;
        const float span = float(n) * step - (step - iw);
        const float target = span <= aw ? (span - aw) / 2 : std::clamp(float(focus_) * step - (aw - iw) / 2, 0.0f, span - aw);
        sport_strip_ += (target - sport_strip_) * 0.3f;
        const SDL_Rect clip{int(v.x(ax)), int(v.y(sy0 - 24)), int(std::ceil(v.s(aw))), int(std::ceil(v.s(sh + (layouts ? 64 : 24))))};
        SDL_SetRenderClipRect(r, &clip);
        for (int i = 0; i < n; ++i) {
            const float x = ax + float(i) * step - sport_strip_;
            if (x + iw < ax || x > ax + aw) continue;
            const bool f = i == focus_;
            const float grow = f ? 1.14f : 1, w = iw * grow, h = ih * grow;
            const float X = v.x(x + iw / 2 - w / 2), Y = v.y(sy0 + sh / 2 - h / 2 - (f ? 10 : 0));
            if (f) focus_bar(r, v, X - v.s(4), Y - v.s(4), v.s(w + 8), v.s(h + 8));
            const int ci = tracks ? tracks_[size_t(strip[size_t(i)])].layouts.front() : strip[size_t(i)];
            const PickerCourse& e = (*courses_)[size_t(ci)];
            const SDL_FRect d{X + v.s(8), Y + v.s(8), v.s(w - 16), v.s(h - 16)};
            if (!art.course_icon(app, e.label, d, f ? 1.0f : 0.6f)) {
                ui.fill(d.x, d.y, d.w, d.h, Color{40, 34, 34, 220});
                Style es;
                es.em = v.s(18), es.color = f ? white : kDim;
                const std::string nm = fit(es, e.name, d.w - v.s(10));
                label(ui, d.x + d.w / 2 - text_w(es, nm) / 2, d.y + d.h / 2 + v.s(6), nm, es);
            }
            if (layouts) { // the layout's name less the track's ("East Course", "Reverse"), under the tile
                std::string cap = e.name;
                const std::string& tn = tracks_[size_t(track_)].name;
                if (cap.rfind(tn, 0) == 0) cap = cap.substr(tn.size());
                while (!cap.empty() && (cap[0] == ' ' || cap[0] == '-')) cap.erase(0, 1);
                if (cap.empty()) cap = "Full Course";
                for (char& ch : cap) ch = char(std::toupper(static_cast<unsigned char>(ch)));
                const float fs = v.s(10);
                std::string shown_cap = cap;
                while (shown_cap.size() > 3 && ui_font::width(FontFace::Wide, fs, shown_cap) > d.w - v.s(12)) shown_cap.pop_back();
                const float cw = ui_font::width(FontFace::Wide, fs, shown_cap);
                ui.text_face(FontFace::Wide, fs, d.x + (d.w - cw) / 2, d.y + d.h + v.s(26), shown_cap, f ? white : kDim);
            }
            if (tracks) // a track's layouts, at its tile's corner
                if (const size_t k = tracks_[size_t(strip[size_t(i)])].layouts.size(); k > 1) {
                    const std::string b = std::to_string(k);
                    const float bw = ui_font::width(FontFace::Wide, v.s(11), b) + v.s(10);
                    ui.fill(d.x + d.w - bw, d.y + d.h - v.s(18), bw, v.s(18), Color{0, 0, 0, 150});
                    ui.text_face(FontFace::Wide, v.s(11), d.x + d.w - bw + v.s(5), d.y + d.h - v.s(4), b, f ? white : kDim);
                }
            const float x0 = std::max(X, v.x(ax)), x1 = std::min(X + v.s(w), v.x(ax + aw));
            if (x1 > x0) hits_.add({x0, Y, x1 - x0, v.s(h)}, kStrip, i);
        }
        SDL_SetRenderClipRect(r, nullptr);
        if (focus_ > 0) {
            ui.text_face(FontFace::Body, v.s(30), v.x(20), v.y(sy0 + sh / 2 + 10), "\xe2\x80\xb9", white);
            hits_.add({0, v.y(sy0), v.s(60), v.s(sh)}, kStripArrow, -1);
        }
        if (focus_ + 1 < n) {
            ui.text_face(FontFace::Body, v.s(30), ui.width() - v.s(36), v.y(sy0 + sh / 2 + 10), "\xe2\x80\xba", white);
            hits_.add({ui.width() - v.s(60), v.y(sy0), v.s(60), v.s(sh)}, kStripArrow, 1);
        }
    }
    // The games' tabs over the strip (the tracks' page; with courses of more than one game): each its name (a mod's
    // course: "MODS") and its tracks; the game shown lit as the strip's focus.
    int games = 0;
    std::array<int, game::kCourseGames> count{};
    for (const game::CourseTrack& tr : tracks_) ++count[size_t(tr.game)];
    for (int k : count) games += k > 0;
    const gt4::Prebuild* adding = count[1] ? nullptr : app.gt4_adding(); // (the disc added, its courses not made yet)
    const bool offer = (offers_gt4(app) || adding) && !count[1];
    games += offer;
    if (tracks && games > 1) {
        float x = 44;
        const float y = 700, h = 92;
        for (int g = 0; g < game::kCourseGames; ++g) {
            if (g == 1 && offer) { // no GT4 disc: the tab offers to add one
                const float X = v.x(x), Y = v.y(y), W = v.s(400), H = v.s(h);
                if (offer_lit_) focus_bar(r, v, X, Y, W, H);
                else ui.fill(X, Y, W, H, Color{20, 18, 22, 184});
                Style gs;
                gs.em = v.s(36), gs.color = offer_lit_ ? white : kDim;
                label(ui, v.x(x + 26), v.y(y + 58), "GT4", gs);
                ui.text_face(FontFace::Wide, v.s(12), v.x(x + 130), v.y(y + 40), 
                             adding ? "BEING ADDED: " + std::to_string(adding->done()) + " OF " + std::to_string(adding->total()) : "+ ADD YOUR GT4 DISC",
                             offer_lit_ ? white : kAmber);
                ui.text_face(FontFace::Body, v.s(17), v.x(x + 130), v.y(y + 66), 
                             adding ? "They join on the home menu" : std::to_string(gt4::course_list().size()) + " more courses",
                             offer_lit_ ? white : kDim);
                if (!adding) hits_.add({X, Y, W, H}, kTab, g);
                x += 404;
                continue;
            }
            if (!count[size_t(g)]) continue;
            const bool on = g == tab_ && !offer_lit_;
            const char* const word = g == 0 ? "GT3" : g == 1 ? "GT4" : "MODS"; // (the disc's courses, by its short name)
            Style gs;
            gs.em = v.s(34), gs.color = on ? white : kDim;
            const float lw = text_w(gs, word) / v.k;
            const std::string num = std::to_string(count[size_t(g)]) + (count[size_t(g)] == 1 ? " TRACK" : " TRACKS");
            const float nw = ui_font::width(FontFace::Wide, v.s(10), num) / v.k;
            const float tw = lw + 18 + nw + 52;
            const float X = v.x(x), Y = v.y(y), W = v.s(tw), H = v.s(h);
            if (on) focus_bar(r, v, X, Y, W, H);
            else ui.fill(X, Y, W, H, Color{20, 18, 22, 184});
            float cx = x + 26;
            label(ui, v.x(cx), v.y(y + h / 2 + 12), word, gs);
            cx += lw + 18;
            ui.text_face(FontFace::Wide, v.s(10), v.x(cx), v.y(y + h / 2 + 4), num, on ? white : kFaint);
            hits_.add({X, Y, W, H}, kTab, g);
            x += tw + 4;
        }
    }
    if (tracks)
        sport_prompts(ui, v, sy, offer_lit_ ? "{Cross} Add your GT4 disc    {Triangle} Back" : games > 1 ? "{Cross} Choose    {Triangle} Back    {Left/Right} Track    {L2}/{R2} Game"
                                           : "{Cross} Choose    {Triangle} Back    {Left/Right} Track",
                      "{L1} {R1} \xc3\x97" "10");
    else if (layouts)
        sport_prompts(ui, v, sy, "{Cross} Choose    {Triangle} Tracks    {Left/Right} Layout", "");
    else
        sport_prompts(ui, v, sy, "{Cross} Choose    {Triangle} Back    {Left/Right} Course", "{L1} {R1} \xc3\x97" "10");
}

} // namespace gt3r
