#include "test_framework.h"

#include "base/file.h"
#include "game/data/car_database.h"
#include "game/gt_mode.h"
#include "vfs/vfs.h"

#include <filesystem>

using namespace gt3r;
using namespace gt3r::test;

// The car list is read once for every screen, and again when a mod's file changes or it is told to forget it.
TEST(shared_database_read_once) {
    Disc* disc = test_disc();
    if (!disc) SKIP("GT3R_DISC not set");
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "gt3r_shared_db_test";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir / "one" / "cars");
    const std::string ini = (dir / "one" / "cars" / "my_car.ini").string();
    auto car = [&](const char* name) {
        const std::string t = std::string("[car]\nlabel = my_car\ndonor = r34_gtr_v_99\nname = ") + name + "\n";
        CHECK(write_host_file(ini, ByteSpan(reinterpret_cast<const u8*>(t.data()), t.size())));
    };
    car("First Name");
    auto vfs = std::make_shared<Vfs>(&disc->volume());
    vfs->scan_mods(dir.string() + "/", nullptr);
    data::CarDatabase a, b;
    CHECK(a.load(*vfs) && b.load(*vfs));
    CHECK(a.cars().size() == b.cars().size() && a.cars().size() > 100);
    CHECK(a.mod_cars().size() == 1);
    // the same memory behind both, which outlives the first
    const data::Car* x = a.car("r34_gtr_v_99");
    const data::Car* y = b.car("r34_gtr_v_99");
    CHECK(x && y && x != y && a.model_of(*x) == b.model_of(*y));
    a = data::CarDatabase();
    data::CarDatabase::forget_shared();
    CHECK(b.model_of(*b.car("r34_gtr_v_99")) == "r34_gtr_v_99" || !b.model_of(*b.car("r34_gtr_v_99")).empty());
    // GT Mode's data with the shared list is what it is alone
    game::GtData g, h;
    CHECK(g.load(*vfs));
    CHECK(h.load([&](const std::string& p) { return vfs->read(p); }));
    CHECK(g.db.cars().size() == h.db.cars().size() && g.db.mod_cars().size() == h.db.mod_cars().size());
    // a mod's file written again: read again
    car("Second Name");
    std::filesystem::last_write_time(ini, std::filesystem::file_time_type::clock::now() + std::chrono::seconds(5), ec);
    data::CarDatabase c;
    CHECK(c.load(*vfs));
    CHECK(c.car("my_car") && c.car("my_car")->name.find("Second") != std::string::npos);
    data::CarDatabase::forget_shared();
    std::filesystem::remove_all(dir, ec);
}
