// Gran Turismo 4's cars, made from the player's GT4 disc (gt4_cars.h).

#include "gt4/gt4_cars.h"

#include "base/config.h"
#include "base/file.h"
#include "base/log.h"
#include "gt4/car_body.h"
#include "gt4/car_driver.h"
#include "gt4/car_picture.h"
#include "gt4/spec_db.h"
#include "gt4r/disc/disc.h"
#include "gt4r/formats/model/car_model.h"
#include "sim/car_spec.h"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <set>

namespace gt3r::gt4_cars_data {
extern const unsigned char kCars[];
extern const std::size_t kCars_size;
} // namespace gt3r::gt4_cars_data

namespace gt3r::gt4 {
namespace {

const IniDocument& list() {
    static const IniDocument doc = IniDocument::parse({reinterpret_cast<const char*>(gt4_cars_data::kCars), gt4_cars_data::kCars_size});
    return doc;
}
bool is_maker(const std::string& section) { return section.rfind("maker ", 0) == 0; }

template <class... A>
std::string format(const char* f, A... a) {
    const int n = std::snprintf(nullptr, 0, f, a...);
    std::string s(size_t(std::max(n, 0)), '\0');
    std::snprintf(s.data(), s.size() + 1, f, a...);
    return s;
}

float rdf(ByteSpan d, size_t at) {
    const u32 v = rd32(d, at);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

// DEFAULT_PARTS: {u32 row, u32 table}, by the table's place in the database's own list.
enum PartTable : u32 { kChassis = 6, kRacingModify = 7, kDrivetrain = 10, kGear = 11, kEngine = 12, kFrontTire = 25, kRearTire = 26 };

// A paint of a car's: its place in the car's paint file, its colour in GT4's lists, its name ("" for a race car's).
struct Paint {
    u32 index = 0;
    std::array<u8, 3> rgb{};
    std::string name;
};

struct Specs {
    explicit Specs(gt4r::Disc& d) : disc(d) {
        // (specdb/<version>/: its folder differs between the releases)
        for (const gt4r::ImageFile& f : d.files())
            if (f.path.rfind("specdb/", 0) == 0 && f.path.size() > 12 && f.path.compare(f.path.size() - 12, 12, "/CHASSIS.dbt") == 0)
                folder = f.path.substr(0, f.path.size() - 11);
        if (folder.empty()) throw FormatError("the disc has no car database");
        generic = table("GENERIC_CAR"), parts = table("DEFAULT_PARTS"), chassis = table("CHASSIS"), engine = table("ENGINE");
        gear = table("GEAR"), drivetrain = table("DRIVETRAIN"), modify = table("RACINGMODIFY"), suspension = table("SUSPENSION");
        front = table("FRONTTIRE"), rear = table("REARTIRE"), size = table("TIRESIZE");
        cars = parse_spec_labels(read("GENERIC_CAR.idi"));
        springs = parse_spec_labels(read("SUSPENSION.idi"));
        strings = parse_spec_strings(read("UnistrDB.sdb"));
        // The paint tables, one set per language: English colour names where the disc has them.
        std::string language;
        const std::string head = folder + "CAR_VARIATION_";
        for (const gt4r::ImageFile& f : d.files()) {
            if (f.path.rfind(head, 0) != 0 || f.path.compare(f.path.size() - 4, 4, ".idi") != 0) continue;
            const std::string l = f.path.substr(head.size(), f.path.size() - head.size() - 4);
            if (language.empty() || l == "american" || (l == "british" && language != "american")) language = l;
        }
        if (language.empty()) return;
        std::vector<std::pair<u32, Bytes>> rows; // (a row per paint, those of one car under one id)
        SpecTable::parse(read("VARIATION" + language + ".dbt"), &rows);
        std::vector<std::string> names;
        if (vol_has(language + "_StrDB.sdb")) names = parse_spec_strings(read(language + "_StrDB.sdb"));
        std::map<u32, std::vector<Paint>> paints_of;
        for (const auto& [id, row] : rows) {
            if (row.size() < 39 || rd32(row, 4) == 0) continue;
            Paint p;
            p.index = rd32(row, 4) - 1;
            for (size_t k = 0; k < 3; ++k) p.rgb[k] = row[36 + k];
            if (const u32 n = rd32(row, 12); n < names.size()) p.name = names[n];
            paints_of[id].push_back(p);
        }
        // The body's file: the car's first paint's name ("bntl0001_0"), whatever the language of the paint tables.
        std::map<u32, std::string> labels;
        for (const auto& [name, id] : parse_spec_labels(read("VARIATION" + language + ".idi"))) labels[id] = name;
        const SpecTable first = table("CAR_VARIATION_" + language);
        for (const auto& [car, id] : parse_spec_labels(read("CAR_VARIATION_" + language + ".idi")))
            if (const Bytes* row = first.find(id))
                if (auto n = labels.find(rd32(*row, 0)); n != labels.end()) {
                    models[car] = n->second.substr(0, n->second.rfind('_'));
                    paints[car] = paints_of[n->first];
                }
    }
    bool vol_has(const std::string& name) { return disc.volume().find(folder + name) != nullptr; }
    Bytes read(const std::string& name) {
        const Volume::Entry* e = disc.volume().find(folder + name);
        if (!e) throw FormatError("the disc has no " + folder + name);
        return disc.volume().read(*e);
    }
    SpecTable table(const std::string& name) { return SpecTable::parse(read(name + ".dbt")); }
    std::string string(u32 i) const { return i < strings.size() ? strings[i] : std::string(); }

    gt4r::Disc& disc;
    std::string folder;
    SpecTable generic, parts, chassis, engine, gear, drivetrain, modify, suspension, front, rear, size;
    std::map<std::string, u32> cars, springs;
    std::map<std::string, std::string> models;
    std::map<std::string, std::vector<Paint>> paints;
    std::vector<std::string> strings;
};

struct Tyre {
    int width = 0, aspect = 0, rim = 0, width_code = 0, aspect_code = 0;
    std::string text() const { return format("%d/%dR%d", width, aspect, rim); }
    float diameter() const { return (float(rim) * 25.4f + float(width * aspect) * 0.02f) * 0.001f; }
};

const Bytes& need(const Bytes* row, const char* what) {
    if (!row) throw FormatError(std::string("the disc's database has no ") + what + " for it");
    return *row;
}

// The car as sold, as GT4's database has it.
struct Car {
    std::string model;
    int year = 0, price = 0, weight = 0, front_pct = 0, length = 0, width = 0, height = 0, wheelbase = 0, tread[2] = {};
    float ride = 0; // mm, the mean of front and rear
    std::string displacement, layout, aspiration, drive, gears, final_drive;
    std::vector<std::pair<int, double>> curve; // rpm, N m
    int max_rpm = 0, power_hp = 0;
    Tyre tyre[2];
};

Car read_car(const Specs& db, const std::string& label) {
    auto it = db.cars.find(label);
    if (it == db.cars.end()) throw FormatError("the disc has no such car");
    const Bytes& g = need(db.generic.find(it->second), "car");
    const Bytes& pt = need(db.parts.find(rd32(g, 0)), "parts");
    auto part = [&](const SpecTable& t, u32 table, const char* what) -> const Bytes& {
        for (size_t o = 0; o + 8 <= pt.size(); o += 8)
            if (rd32(pt, o + 4) == table) return need(t.find(rd32(pt, o)), what);
        throw FormatError(std::string("the disc's database has no ") + what + " for it");
    };
    const Bytes &ch = part(db.chassis, kChassis, "chassis"), &en = part(db.engine, kEngine, "engine"), &ge = part(db.gear, kGear, "gearbox"),
                &dt = part(db.drivetrain, kDrivetrain, "drivetrain"), &rm = part(db.modify, kRacingModify, "body"),
                &ft = part(db.front, kFrontTire, "front tyre"), &rt = part(db.rear, kRearTire, "rear tyre");
    Car c;
    if (auto m = db.models.find(label); m != db.models.end()) c.model = m->second;
    if (c.model.empty()) throw FormatError("the disc's database has no body for it");
    c.price = int(rd32(g, 8));
    c.year = rd16(g, 12);
    c.wheelbase = rd16(ch, 4);
    c.weight = rd16(ch, 12) ? rd16(ch, 12) : rd16(ch, 6); // (blank on the spec sheet: the simulation's)
    c.length = rd16(ch, 8), c.height = rd16(ch, 10);
    c.front_pct = ch.at(28);
    c.tread[0] = rd16(rm, 2), c.tread[1] = rd16(rm, 4), c.width = rd16(rm, 8);
    if (auto su = db.springs.find("su_" + label + "_a"); su != db.springs.end()) {
        const Bytes& s = need(db.suspension.find(su->second), "suspension");
        c.ride = float(rd16(s, 4) + rd16(s, 10)) / 2;
    } else throw FormatError("the disc's database has no ride height for it");

    c.displacement = db.string(rd32(en, 0));
    c.layout = db.string(rd32(en, 4));
    if (const std::string valves = db.string(rd32(en, 8)); valves != "-") c.layout += " " + valves;
    c.aspiration = db.string(rd32(en, 12));
    c.power_hp = int(double(rd16(en, 26)) * 0.98632);
    const size_t points = std::min<size_t>(en.at(0x54), 24);
    for (size_t i = 0; i < points; ++i)
        c.curve.emplace_back(en.at(0x55 + i) * 100, double(rd16(en, 0x1E + 2 * i)) * 0.01 * 9.80665);
    c.max_rpm = en.at(0x51) * 100;
    if (c.curve.empty() || !c.max_rpm) throw FormatError("the disc's database has no torque curve for it");
    if (c.curve.size() > 16) { // (GT3's curve holds at most 16 points: evenly spread ones, the peak's kept)
        const int last = int(c.curve.size()) - 1;
        const int peak = int(std::max_element(c.curve.begin(), c.curve.end(), [](auto& a, auto& b) { return a.second < b.second; }) - c.curve.begin());
        std::set<int> keep = {peak};
        for (int i = 0; i < 15; ++i) keep.insert(int(std::nearbyint(double(i * last) / 14)));
        while (keep.size() > 16) {
            int drop = -1;
            for (int i : keep)
                if (i && i != last && i != peak && (drop < 0 || std::abs(i - peak) < std::abs(drop - peak))) drop = i;
            keep.erase(drop);
        }
        std::vector<std::pair<int, double>> kept;
        for (int i : keep) kept.push_back(c.curve[size_t(i)]);
        c.curve = std::move(kept);
    }

    for (int axle = 0; axle < 2; ++axle) {
        const Bytes& s = need(db.size.find(rd32(axle ? rt : ft, 0)), "tyre size");
        Tyre& t = c.tyre[axle];
        t.aspect_code = s.at(0), t.width_code = s.at(3);
        t.aspect = t.aspect_code * 5, t.width = t.width_code * 5, t.rim = s.at(2) / 10;
    }
    static const char* const kDrive[] = {"FR", "FF", "AWD", "MR", "RR"};
    const int drive = dt.at(16);
    if (drive > 4) throw FormatError("an unknown drivetrain");
    c.drive = kDrive[drive];
    const int gears = std::clamp<int>(ge.at(36), 1, 7), final_word = rd16(ge, 28);
    s16 ratio[8] = {};
    if (rd16(ge, 0))
        for (int i = 0; i < gears; ++i) ratio[i + 1] = s16(rd16(ge, size_t(i) * 2));
    else { // a race car's: made from the top speed slider, as GT3's are
        const Tyre& t = c.tyre[drive == 1 || (drive == 2 && dt.at(17) == 0) ? 0 : 1];
        sim::generate_gear_ratios(gears, en.at(0x51), final_word, t.rim, t.width_code, t.aspect_code, ge.at(40), ratio, drive, dt.at(17));
    }
    for (int i = 1; i <= gears; ++i) c.gears += format("%s%.3f", i > 1 ? " " : "", ratio[i] * 0.001);
    c.final_drive = format("%.3f", final_word * 0.001);
    return c;
}

// The car file's lamps (its info block: a count and an offset each of head, tail and brake lamps at +0x18, 0x70 bytes a
// lamp: a 3x4 frame, the point, two sizes, the point its light is tested at, the colour, the power, and bits: it fades, it
// goes with the spoiler), as a mod car's [lamps]: the frame turned half round, the body lifted.
std::string lamps(ByteSpan file, float lift) {
    const gt4r::car::CarFile cf = gt4r::car::CarFile::parse(file);
    std::string out = "[lamps]\n";
    auto n = [](float v) { return format("%.9g", double(v + 0.0f)); }; // (no "-0")
    for (int kind = 0; kind < 3; ++kind) {
        const u32 count = rd32(file, cf.info + 0x18 + size_t(kind) * 8), at = rd32(file, cf.info + 0x1C + size_t(kind) * 8);
        if (count > 64) throw FormatError("bad lamps");
        out += std::string(kind == 0 ? "head" : kind == 1 ? "tail" : "brake") + " = ";
        for (u32 i = 0; i < count; ++i) {
            const size_t o = at + size_t(i) * 0x70;
            auto f = [&](size_t k) { return rdf(file, o + k); };
            auto place = [&](size_t k) { return n(-f(k)) + " " + n(f(k + 4) + lift) + " " + n(-f(k + 8)); };
            if (i) out += ", ";
            out += place(0x30) + " faces " + n(f(0x20)) + " " + n(-f(0x24)) + " " + n(f(0x28)) + " across " + n(-f(0)) + " " +
                   n(f(4)) + " " + n(-f(8)) + " scale " + n(f(0x40)) + " " + n(f(0x44)) + " test " + place(0x48) + " color " +
                   n(f(0x54)) + " " + n(f(0x58)) + " " + n(f(0x5C)) + format(" power %u fade %u", rd32(file, o + 0x60), rd32(file, o + 0x64) & 1);
            if (rd32(file, o + 0x64) & 2) out += " spoiler 1";
        }
        out += "\n";
    }
    return out;
}

// The room over the front and rear tyres in a body's arches (mm): the lowest point of the body over each tyre's tread
// (within 12 cm of the axle along the car) less the tyre's top, the body standing as built. The game draws the wheels no
// further up into the arches ([body] wheel_room_mm), where the springs compress further. 999: no limit.
int wheel_room(const scene::Model& body, const Car& c, int axle) {
    const float radius = c.tyre[axle].diameter() / 2, z = (axle ? 0.0005f : -0.0005f) * float(c.wheelbase); // (the nose towards -z)
    const float x = float(c.tread[axle]) * 0.0005f, half = float(c.tyre[axle].width) * 0.0005f - 0.03f;
    float low = 1e9f;
    for (const scene::Mesh& mesh : body.meshes)
        for (const scene::Primitive& p : mesh.primitives) {
            if (p.flags & scene::kEnvironmentMap) continue;
            for (u32 i = p.first_index; i < p.first_index + p.index_count; ++i) {
                const float* v = mesh.vertices[mesh.indices[i]].pos;
                if (std::abs(std::abs(v[0]) - x) < half && std::abs(v[2] - z) < 0.12f && v[1] > radius) low = std::min(low, v[1]);
            }
        }
    if (low > 1e8f) return 999;
    // (bodywork already below the tyre's top as built is an inner liner or a spat, not an arch's top: no limit)
    const int room = int(std::lround((low - 2 * radius) * 1000));
    return room >= 0 ? std::max(0, room - 5) : 999;
}

std::array<double, 3> lab(const std::array<u8, 3>& rgb) {
    double l[3];
    for (size_t k = 0; k < 3; ++k) l[k] = std::pow(rgb[k] / 255.0, 2.2);
    auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116; };
    const double x = f((0.4124 * l[0] + 0.3576 * l[1] + 0.1805 * l[2]) / 0.9505), y = f(0.2126 * l[0] + 0.7152 * l[1] + 0.0722 * l[2]),
                 z = f((0.0193 * l[0] + 0.1192 * l[1] + 0.9505 * l[2]) / 1.089);
    return {116 * y - 16, 500 * (x - y), 200 * (y - z)};
}

// The paints a car is given of GT4's (up to 29): its first, then each time the one least like those taken.
std::vector<Paint> choose_paints(std::vector<Paint> all, u32 count) {
    std::erase_if(all, [&](const Paint& p) { return p.index >= std::max(count, 1u); });
    std::stable_sort(all.begin(), all.end(), [](const Paint& a, const Paint& b) { return a.index < b.index; });
    all.erase(std::unique(all.begin(), all.end(), [](const Paint& a, const Paint& b) { return a.index == b.index; }), all.end());
    std::vector<Paint> out;
    if (all.empty() || all[0].index != 0) return out;
    out.push_back(all[0]), all.erase(all.begin());
    auto apart = [&](const Paint& p) {
        double least = 1e9;
        const auto a = lab(p.rgb);
        for (const Paint& o : out) {
            const auto b = lab(o.rgb);
            least = std::min(least, std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]));
        }
        return least;
    };
    while (!all.empty() && int(out.size()) < kMaxPaints) {
        const auto next = std::max_element(all.begin(), all.end(), [&](const Paint& a, const Paint& b) { return apart(a) < apart(b); });
        out.push_back(*next), all.erase(next);
    }
    // The lists' names, plain and each once ("Colour 2" for a paint without).
    std::set<std::string> used;
    for (size_t k = 0; k < out.size(); ++k) {
        std::string& n = out[k].name;
        const bool plain = std::all_of(n.begin(), n.end(), [](char c) { return c >= 0x20 && c < 0x7F && !std::strchr("=;#[]", c); });
        while (!n.empty() && n.back() == ' ') n.pop_back();
        while (!n.empty() && n.front() == ' ') n.erase(n.begin());
        if (!plain || n.empty() || !used.insert(to_lower(n)).second) n = "Colour " + std::to_string(k + 1);
    }
    return out;
}

struct Writer {
    std::string root;
    void operator()(const std::string& path, ByteSpan data) const {
        if (data.empty()) throw FormatError("nothing to write to " + path);
        if (!write_host_file(root + "/" + path, data)) throw FormatError("cannot write " + root + "/" + path);
    }
    void operator()(const std::string& path, const std::string& text) const {
        (*this)(path, ByteSpan(reinterpret_cast<const u8*>(text.data()), text.size()));
    }
};

std::string stamp(const std::string& digest) { return format("; Made by the game (%d) from the player's own Gran Turismo 4 disc (%s).\n", kCarsVersion, digest.c_str()); }

std::string text_of(const std::optional<Bytes>& b) { return b ? std::string(b->begin(), b->end()) : std::string(); }

void make_car(Specs& db, const IniDocument::Section& entry, const Writer& write, const std::string& made_by) {
    const std::string& label = entry.name;
    const std::string gt3 = label + "_gt4"; // (as its courses' labels)
    auto own = [&](const char* k) { return list().get(label, k).value_or(""); };
    const Car c = read_car(db, label);
    Volume& vol = db.disc.volume();
    auto car_file = [&](const std::string& path) {
        const Volume::Entry* e = vol.find(path);
        return e ? vol.read(*e) : Bytes();
    };
    const Bytes race = car_file("car/lod/" + c.model), race_pat = car_file("car/lod/" + c.model + ".pat");
    const Bytes menu = car_file("car/menu/" + c.model), menu_pat = car_file("car/menu/" + c.model + ".pat");
    if (race.empty() || menu.empty()) throw FormatError("the disc has no body " + c.model);
    const float lift = c.ride * 0.001f;
    // The races' body with the lights off, the evening's and night's with them on, the showroom's.
    // With its driver, as GT4's races have; the showroom's is empty.
    const std::string figure_file = car_driver_file(race);
    const scene::Model driver = car_driver(race, figure_file.empty() ? Bytes() : car_file(figure_file), c.model);
    const scene::Model body = car_body(race, race_pat, c.model, 0, lift, false, driver);
    // Its paints: a body's textures in each go with its model.
    const auto listed = db.paints.find(label);
    const std::vector<Paint> paints = choose_paints(listed == db.paints.end() ? std::vector<Paint>{} : listed->second,
                                                    std::min(car_paint_count(race, race_pat), car_paint_count(menu, menu_pat)));
    auto others = [&](const Bytes& file, const Bytes& pat, bool lights, const scene::Model& seated) {
        std::vector<std::vector<scene::Texture>> out;
        for (size_t k = 1; k < paints.size(); ++k) out.push_back(car_body_textures(file, pat, c.model, paints[k].index, lights, seated));
        return out;
    };
    write("models/" + gt3 + ".glb", car_body_glb(body, others(race, race_pat, false, driver)));
    write("models/" + gt3 + "_lights.glb", car_body_glb(car_body(race, race_pat, c.model, 0, lift, true, driver), others(race, race_pat, true, driver)));
    const scene::Model show = car_body(menu, menu_pat, c.model, 0, lift, false);
    write("models/" + gt3 + "_menu.glb", car_body_glb(show, others(menu, menu_pat, false, {})));
    // Its own rims, a mod wheel only it wears (a wheel's label is at most 32 characters: the body's name), another for each
    // paint whose rims look different.
    const std::string rim = "gt4_" + c.model;
    std::vector<std::pair<u32, std::string>> rims; // (the paint it was made in, its label)
    std::string paint_wheels;
    for (size_t k = 0; k < std::max<size_t>(paints.size(), 1); ++k) {
        const u32 paint = k ? paints[k].index : 0;
        const auto same = std::find_if(rims.begin(), rims.end(), [&](const auto& r) { return !car_rim_differs(race, r.first, paint) && !car_rim_differs(menu, r.first, paint); });
        if (same != rims.end()) {
            paint_wheels += " " + same->second;
            continue;
        }
        const std::string name = k ? rim + "_" + std::to_string(k + 1) : rim;
        rims.emplace_back(paint, name);
        paint_wheels += " " + name;
        write("models/" + name + ".glb", car_rim_glb(race, c.model, c.tyre[0].text(), paint));
        write("models/" + name + "_menu.glb", car_rim_glb(menu, c.model, c.tyre[0].text(), paint));
        write("wheels/" + name + ".ini", "[wheel]\nlabel = " + name + "\nfor_sale = no\nrace = models/" + name + ".glb\nmenu = models/" + name + "_menu.glb\n");
    }
    // Its picture.
    gt4r::car::Wheels w;
    w.wheelbase = float(c.wheelbase) * 0.001f;
    for (int a = 0; a < 2; ++a) {
        w.tire_diameter[a] = c.tyre[a].diameter(), w.tire_width[a] = float(c.tyre[a].width) * 0.001f;
        w.outer_width[a] = float(c.tread[a] + c.tyre[a].width) * 0.001f;
    }
    const scene::Model wheels = scene::extract(gt4r::car::build_car(menu, menu_pat, &w, {}, c.model),
                                               [](const scene::Mesh& m) { return m.name == "tire" || m.name == "wheel"; });
    if (const Bytes png = car_picture({&show, &wheels}); !png.empty()) write("images/" + gt3 + "_icon.png", png);

    // Where GT4 leaves a figure blank: ours, else the body's own.
    auto figure = [&](int disc, const char* key, float body_m) {
        if (disc) return disc;
        const std::string v = own(key);
        return v.empty() ? int(std::lround(body_m * 1000)) : std::atoi(v.c_str());
    };
    const int length = figure(c.length, "length", show.bounds_max[2] - show.bounds_min[2]);
    const int width = figure(c.width, "width", show.bounds_max[0] - show.bounds_min[0]);
    const int height = figure(c.height, "height", show.bounds_max[1]);
    const int price = c.price ? c.price : std::atoi(own("price").c_str());
    double peak = 0;
    std::string curve;
    for (const auto& [rpm, nm] : c.curve) {
        curve += format("%s%d:%.0f", curve.empty() ? "" : " ", rpm, nm);
        peak = std::max(peak, rpm * nm / 7120.9);
    }
    // (some race cars' spec sheets are blank, their power word another tune's: the curve's peak)
    const int hp = std::abs(c.power_hp - peak) < peak * 0.03 ? c.power_hp : int(std::lround(peak));
    const bool no_engine = c.layout.empty() || c.layout[0] == '-'; // (Polyphony's own formula car: the disc names none)
    const std::string category = own("category"), drive = own("drive"), grip = own("grip");
    std::string t = made_by + "[car]\nlabel = " + gt3 + "\nname = " + own("name") + "\ntag = GT4\nmaker = " + own("maker") +
                    format("\nyear = %d\nprice = %d\n", c.year, price) + "category = " + (category.empty() ? "production" : category) +
                    "\ndonor = " + own("donor") + "\n\n";
    t += format("[body]\nweight_kg = %d\nfront_weight_pct = %d\nlength_mm = %d\nwidth_mm = %d\nheight_mm = %d\nwheelbase_mm = %d\n"
                "front_track_mm = %d\nrear_track_mm = %d\n",
                c.weight, c.front_pct, length, width, height, c.wheelbase, c.tread[0], c.tread[1]);
    t += "cd = " + own("cd") + "\nfrontal_area_m2 = " + own("area") + format("\nride_height_mm = %d\nscale_suspension = yes\nscale_brakes = yes\n", int(c.ride));
    if (const int f = wheel_room(body, c, 0), r = wheel_room(body, c, 1); std::min(f, r) < 100) // (roomy arches need no limit)
        t += format("wheel_room_mm = %d %d\n", std::min(f, 400), std::min(r, 400));
    t += "\n[powertrain]\ntype = engine\ncurve = " + curve + format("\nmax_rpm = %d\nidle_rpm = %d\noutput_pct = 100\n", c.max_rpm, own("idle").empty() ? 700 : std::atoi(own("idle").c_str())) +
         (no_engine ? "" : "layout = " + c.layout + "\n") + "aspiration = " + c.aspiration + (no_engine ? "" : "\ndisplacement = " + c.displacement) +
         "\n\n[drivetrain]\ndrive = " +
         (drive.empty() ? c.drive : drive) + "\ngears = " + c.gears + "\nfinal_drive = " + c.final_drive + "\n\n[tires]\nfront = " +
         c.tyre[0].text() + "\nrear = " + c.tyre[1].text() + "\n" + (grip.empty() ? "" : "grip_pct = " + grip + "\n");
    t += "\n[model]\nrace = models/" + gt3 + ".glb\nmenu = models/" + gt3 + "_menu.glb\neve = models/" + gt3 + "_lights.glb\nnight = models/" +
         gt3 + "_lights.glb\nwheel = " + rim + "\n" + (rims.size() > 1 ? "paint_wheels =" + paint_wheels + "\n" : "") + "\n" + lamps(race, lift);
    if (!paints.empty()) t += "\n[paints]\n";
    for (const Paint& p : paints) t += p.name + format(" = #%02X%02X%02X\n", p.rgb[0], p.rgb[1], p.rgb[2]);
    t += "\n[dealer]\nfor_sale = yes\ndescription = From Gran Turismo 4: " + format("%d HP", hp) +
         (no_engine ? "" : " from a " + c.displacement + " " + c.layout.substr(0, c.layout.find(' '))) + ".\nicon = images/" + gt3 + "_icon.png\n\n[arcade]\nclass = auto\n";
    std::string ref;
    for (const char* k : {"zero_to_60_s", "quarter_mile_s", "top_speed_kmh"})
        if (const std::string v = own(k); !v.empty()) ref += std::string(k) + " = " + v + "\n";
    if (!ref.empty()) t += "\n[reference]\n" + ref;
    std::string maker_id = to_lower(own("maker"));
    std::replace(maker_id.begin(), maker_id.end(), ' ', '_');
    if (const auto region = list().get("maker " + own("maker"), "region"))
        write("makers/" + maker_id + ".ini", "[maker]\nname = " + own("maker") + "\nregion = " + *region + "\ndescription = " +
                                                               list().get("maker " + own("maker"), "description").value_or("") + "\n");
    write("cars/" + gt3 + ".ini", t); // (last: a car with its file is whole)
}

} // namespace

size_t car_count() {
    static const size_t n = size_t(std::count_if(list().sections().begin(), list().sections().end(),
                                                 [](const IniDocument::Section& s) { return !s.name.empty() && !is_maker(s.name); }));
    return n;
}

bool make_cars(const std::string& disc_path, const std::string& out, const std::vector<std::string>& only, const CarProgress& progress) {
    const std::unique_ptr<gt4r::Disc> disc = gt4r::Disc::open(disc_path);
    if (disc->info().game != gt4r::Game::GT4) throw FormatError("this is not Gran Turismo 4");
    std::vector<const IniDocument::Section*> cars;
    for (const IniDocument::Section& s : list().sections())
        if (!s.name.empty() && !is_maker(s.name) && (only.empty() || std::find(only.begin(), only.end(), s.name) != only.end())) cars.push_back(&s);
    for (const char* d : {"", "/cars", "/models", "/makers", "/wheels", "/images"}) SDL_CreateDirectory((out + d).c_str());
    const std::string made_by = stamp(disc->info().digest);
    const Writer write{out};
    std::optional<Specs> db;
    size_t done = 0, good = 0;
    for (const IniDocument::Section* s : cars) {
        std::string error;
        if (text_of(read_host_file(out + "/cars/" + s->name + "_gt4.ini")).rfind(made_by, 0) != 0) {
            if (!db) db.emplace(*disc);
            try {
                make_car(*db, *s, write, made_by);
            } catch (const std::exception& e) {
                error = e.what();
                LOG_WARN("GT4 car %s: %s", s->name.c_str(), e.what());
            }
        }
        good += error.empty();
        if (!progress(++done, cars.size(), s->name, error)) return false;
    }
    if (!good) return false;
    write("mod.ini", made_by + "[mod]\nname = Gran Turismo 4 cars\nversion = " + format("%d", kCarsVersion) +
                         "\nauthor = made by the game on this machine\ndescription = Cars from Gran Turismo 4 that Gran Turismo 3 lacks, read from your "
                         "own GT4 disc.\npriority = 5\n");
    return true;
}

std::string cars_building(const std::string& cache_dir) { return cache_dir + "/cars.new"; }

std::string cars_folder(const std::string& cache_dir) {
    const std::string now = cache_dir + "/cars", next = cars_building(cache_dir);
    if (host_path_exists(next + "/mod.ini")) {
        std::error_code ec;
        std::filesystem::remove_all(std::filesystem::path(std::u8string(now.begin(), now.end())), ec);
        if (!SDL_RenamePath(next.c_str(), now.c_str())) LOG_WARN("GT4 cars: cannot rename %s: %s", next.c_str(), SDL_GetError());
    }
    return host_path_exists(now + "/mod.ini") ? now : std::string();
}

bool cars_made(const std::string& cache_dir, const std::string& disc_path) {
    const std::string have = text_of(read_host_file(cache_dir + "/cars/mod.ini"));
    if (have.empty()) return false;
    try {
        return have.rfind(stamp(gt4r::Disc::open(disc_path)->info().digest), 0) == 0;
    } catch (const std::exception&) {
        return true; // (the disc cannot be read: the cars made before stay)
    }
}

} // namespace gt3r::gt4
