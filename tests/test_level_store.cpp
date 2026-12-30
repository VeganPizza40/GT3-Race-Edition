#include "test_framework.h"

#include "base/file.h"
#include "formats/model/level_store.h"

#include <filesystem>

using namespace gt3r;

static level_store::Levels sample() {
    level_store::Levels l(2);
    for (int k = 0; k < 2; ++k) {
        scene::Mesh m;
        for (int i = 0; i < 6 - k; ++i) {
            scene::Vertex v;
            v.pos[0] = float(i), v.uv[1] = 0.5f, v.color = u32(i);
            m.vertices.push_back(v);
        }
        m.indices = {0, 1, 2, 2, 3, 4};
        m.primitives.resize(2);
        m.primitives[0].index_count = 3;
        m.primitives[1].first_index = 3, m.primitives[1].index_count = 3;
        l[size_t(k)] = {m, scene::Mesh{}};
    }
    return l;
}

TEST(level_store_keeps_and_refuses) {
    const Bytes file = level_store::pack(sample());
    const auto back = level_store::unpack(file);
    CHECK(back.has_value());
    CHECK(back->size() == 2 && (*back)[1][0].vertices.size() == 5 && (*back)[0][0].vertices[3].pos[0] == 3.0f);
    CHECK((*back)[0][0].primitives[1].first_index == 3 && (*back)[0][1].vertices.empty());
    CHECK(level_store::pack(*back) == file);
    // any damage: refused
    for (size_t at : {size_t(0), size_t(5), file.size() / 2, file.size() - 1}) {
        Bytes bad = file;
        bad[at] ^= 0x41;
        CHECK(!level_store::unpack(bad));
    }
    for (size_t n : {size_t(0), size_t(10), file.size() - 4}) CHECK(!level_store::unpack(ByteSpan(file).first(n)));
}

TEST(level_store_folder) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "gt3r_level_store_test";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    const std::string folder = dir.string() + "/";
    int made = 0;
    auto make = [&] { return ++made, sample(); };
    level_store::set_folder(folder);
    level_store::get({1, 2}, make);
    CHECK(made == 1);
    CHECK(level_store::get({1, 2}, make).size() == 2 && made == 1); // kept
    level_store::get({1, 3}, make);
    CHECK(made == 2); // another model
    for (const auto& e : host_dir_entries(folder)) CHECK(write_host_file(folder + e.name, Bytes{1, 2, 3}));
    level_store::get({1, 2}, make);
    CHECK(made == 3); // damaged: made again
    CHECK(write_host_file(folder + "other.txt", Bytes(5000)));
    level_store::trim(folder, 0);
    CHECK(host_dir_entries(folder).size() == 1); // only its own files go
    level_store::set_folder("");
    level_store::get({1, 2}, make);
    CHECK(made == 4);
    std::filesystem::remove_all(dir, ec);
}
