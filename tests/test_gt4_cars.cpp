// Gran Turismo 4's cars made by the game (gt4/gt4_cars.h): the database's reader on made-up tables, the list, and, with a
// GT4 disc (GT3R_GT4_DISC), one car made from it.

#include "test_framework.h"

#include "base/config.h"
#include "base/file.h"
#include "formats/model/gltf.h"
#include "gt4/gt4_cars.h"
#include "gt4/spec_db.h"

#include <cstdlib>
#include <filesystem>
#include <set>

using namespace gt3r;

namespace {

void put(Bytes& b, u32 v, int n) {
    for (int i = 0; i < n; ++i) b.push_back(u8(v >> (8 * i)));
}
void magic(Bytes& b, const char* m) { b.insert(b.end(), m, m + 4); }

// Two rows of four bytes: the base row {1, 2, 3, 4} itself, and it with its third byte 9.
Bytes table() {
    Bytes b;
    magic(b, "GTDB");
    put(b, 0x00080001, 4), put(b, 2, 4), put(b, 4, 4);
    put(b, 70, 4), put(b, 0, 4), put(b, 71, 4), put(b, 2, 4); // ids, the packed rows' offsets
    // Codes of two bits (first bit lowest): 00 symbol 0, 10 symbol 0x80, 01 symbol 0x04 (the mask), 11 symbol 9.
    put(b, 520 + 4 * 8, 4), put(b, 4, 4);
    b.resize(b.size() + 512);
    for (auto [symbol, code] : {std::pair<u32, u32>{0, 0}, {0x80, 1}, {0x04, 2}, {9, 3}}) put(b, 2 | symbol << 8, 4), put(b, code, 4);
    put(b, 12, 4), put(b, 1, 4), put(b, 0x04030201, 4);
    b.push_back(1), b.push_back(0);
    b.push_back(3), b.push_back(1 | 2 << 2 | 3 << 4);
    return b;
}

} // namespace

TEST(gt4_spec_table) {
    const gt4::SpecTable t = gt4::SpecTable::parse(table());
    CHECK(t.rows.size() == 2);
    CHECK(t.find(70) && *t.find(70) == (Bytes{1, 2, 3, 4}));
    CHECK(t.find(71) && *t.find(71) == (Bytes{1, 2, 9, 4}));
    CHECK(!t.find(72));
    // Cut short anywhere it throws, and reads nothing past its end.
    const Bytes whole = table();
    for (size_t n = 0; n < whole.size(); n += 7) {
        bool threw = false;
        try {
            gt4::SpecTable::parse(ByteSpan(whole.data(), n));
        } catch (const FormatError&) {
            threw = true;
        }
        CHECK(threw);
    }
}

TEST(gt4_car_list) { CHECK(gt4::car_count() == 96); }

TEST(gt4_car_from_disc) {
    const char* disc = std::getenv("GT3R_GT4_DISC");
    if (!disc || !*disc) SKIP("no GT4 disc (GT3R_GT4_DISC)");
    const auto dir = std::filesystem::temp_directory_path() / "gt3r_test_gt4_cars";
    std::filesystem::remove_all(dir);
    std::string failed;
    CHECK(gt4::make_cars(disc, dir.string(), {"_155_v6ti_dtm_93"}, [&](size_t, size_t, const std::string&, const std::string& e) {
        failed += e;
        return true;
    }));
    CHECK(failed.empty());
    const auto ini = IniDocument::load((dir / "cars/_155_v6ti_dtm_93_gt4.ini").string());
    CHECK(ini.has_value());
    CHECK(ini->get("body", "weight_kg") == "1010");
    CHECK(ini->get("body", "front_weight_pct") == "50");
    CHECK(ini->get("powertrain", "max_rpm") == "12500");
    CHECK(ini->get("drivetrain", "gears") == "4.969 3.328 2.422 1.849 1.481 1.244"); // (computed: a race gearbox)
    CHECK(ini->get("tires", "front") == "240/40R18");
    CHECK(ini->get("model", "wheel") == "gt4_alfa0005");
    for (const char* f : {"models/_155_v6ti_dtm_93_gt4.glb", "models/_155_v6ti_dtm_93_gt4_lights.glb", "models/_155_v6ti_dtm_93_gt4_menu.glb",
                          "models/gt4_alfa0005.glb", "images/_155_v6ti_dtm_93_gt4_icon.png", "mod.ini"})
        CHECK(std::filesystem::exists(dir / f));
    std::filesystem::remove_all(dir);
}

// A car of many paints gets six of them at most, its first first, each drawn from textures of its own; its rims follow.
TEST(gt4_car_paints) {
    const char* disc = std::getenv("GT3R_GT4_DISC");
    if (!disc || !*disc) SKIP("no GT4 disc (GT3R_GT4_DISC)");
    const auto dir = std::filesystem::temp_directory_path() / "gt3r_test_gt4_paints";
    std::filesystem::remove_all(dir);
    CHECK(gt4::make_cars(disc, dir.string(), {"charger_superbee_426_hemi_71", "s800_66", "_155_v6ti_dtm_93"},
                         [](size_t, size_t, const std::string&, const std::string& e) { return e.empty(); }));
    auto paints = [&](const std::string& car) {
        const auto ini = IniDocument::load((dir / ("cars/" + car + "_gt4.ini")).string());
        std::vector<std::string> out;
        for (const auto& s : ini->sections())
            if (s.name == "paints")
                for (const auto& [name, colour] : s.entries) out.push_back(name);
        return out;
    };
    const std::vector<std::string> charger = paints("charger_superbee_426_hemi_71"); // (GT4 has 29)
    CHECK(charger.size() == size_t(gt4::kMaxPaints) && charger[0] == "Hemi-Orange");
    CHECK(std::set<std::string>(charger.begin(), charger.end()).size() == charger.size());
    CHECK(paints("_155_v6ti_dtm_93").size() == 1);
    const auto s800 = IniDocument::load((dir / "cars/s800_66_gt4.ini").string());
    CHECK(s800->get("model", "paint_wheels") == "gt4_hond0015 gt4_hond0015_2");
    CHECK(std::filesystem::exists(dir / "models/gt4_hond0015_2.glb"));
    for (const char* kind : {"", "_lights", "_menu"}) {
        const auto file = read_host_file((dir / ("models/charger_superbee_426_hemi_71_gt4" + std::string(kind) + ".glb")).string());
        CHECK(file.has_value());
        std::set<std::vector<u32>> seen;
        size_t vertices = 0;
        for (int k = 0; k < gt4::kMaxPaints; ++k) {
            GlbOptions o;
            o.paint_images = k;
            const scene::Model m = load_glb(*file, o);
            if (!k) vertices = m.meshes[0].vertices.size();
            CHECK(m.meshes[0].vertices.size() == vertices);
            std::vector<u32> texels;
            for (const scene::Texture& t : m.textures) texels.insert(texels.end(), t.rgba.begin(), t.rgba.end());
            seen.insert(std::move(texels));
        }
        CHECK(seen.size() == size_t(gt4::kMaxPaints));
        GlbOptions past; // (a paint the file has not: its first)
        past.paint_images = 99;
        CHECK(load_glb(*file, past).textures.size() == load_glb(*file).textures.size());
    }
    std::filesystem::remove_all(dir);
}

// The Xanavi GT-R's lit brake rings show through the holes of its rear panel: no shine pass leaves a depth.
TEST(gt4_car_shine_leaves_no_depth) {
    const char* disc = std::getenv("GT3R_GT4_DISC");
    if (!disc || !*disc) SKIP("no GT4 disc (GT3R_GT4_DISC)");
    const auto dir = std::filesystem::temp_directory_path() / "gt3r_test_gt4_shine";
    std::filesystem::remove_all(dir);
    CHECK(gt4::make_cars(disc, dir.string(), {"xanavi_nismo_gtr_03"}, [](size_t, size_t, const std::string&, const std::string&) { return true; }));
    const auto glb = read_host_file((dir / "models/xanavi_nismo_gtr_03_gt4.glb").string());
    CHECK(glb.has_value());
    const scene::Model m = glb ? load_glb(*glb, {}, "xanavi") : scene::Model{};
    int shine = 0, lit = 0;
    for (const scene::Mesh& mesh : m.meshes)
        for (const scene::Primitive& p : mesh.primitives) {
                lit += (p.flags & scene::kBrakeLit) != 0;
                if (!p.material.valid || !p.material.specular_local || !(p.flags & scene::kAlphaBlend)) continue;
                ++shine;
                CHECK((p.flags & scene::kNoDepthWrite) != 0);
            }
    CHECK(shine > 0 && lit > 0);
    std::filesystem::remove_all(dir);
}
