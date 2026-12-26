// Gran Turismo 4's cars made by the game (gt4/gt4_cars.h): the database's reader on made-up tables, the list, and, with a
// GT4 disc (GT3R_GT4_DISC), one car made from it.

#include "test_framework.h"

#include "base/config.h"
#include "gt4/gt4_cars.h"
#include "gt4/spec_db.h"

#include <cstdlib>
#include <filesystem>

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

TEST(gt4_car_list) { CHECK(gt4::car_count() == 95); }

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
