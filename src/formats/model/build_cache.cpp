#include "formats/model/build_cache.h"
#include "base/texel_hash.h"
#include "formats/model/level_store.h"
#include "formats/model/simplify.h"

namespace gt3r::gtm1 {

const Gtm1& BuildCache::model(ByteSpan data) {
    std::unique_ptr<Gtm1>& m = models_[{data.data(), data.size()}];
    if (!m) m = std::make_unique<Gtm1>(Gtm1::parse(data));
    return *m;
}

const DecodedPacket& BuildCache::packet(const Gtm1& g, const Packet& pk, bool prelit) {
    const auto [it, fresh] = packets_.try_emplace({g.data.data() + pk.offset, pk.qwc, prelit});
    if (fresh) it->second = g.decode_packet(pk, prelit);
    return it->second;
}

const scene::Model& BuildCache::wheel(ByteSpan data, int lod, bool reflection, const std::function<scene::Model()>& build) {
    const auto [at, fresh] = wheel_hashes_.try_emplace({data.data(), data.size()});
    if (fresh) at->second = bytes_hash(data);
    return shared_->wheels.get({at->second[0], at->second[1], lod, reflection}, build);
}

int BuildCache::texture_set(ByteSpan tex1, std::vector<scene::Texture>& out, const std::string& prefix, int paint,
                            ClutTextures* clut, bool use_pack, const ComputedPaint* computed, const texture_pack::Pack* livery,
                            bool gs_mip_levels) {
    if (computed || livery)
        return decode_texture_set(tex1, out, prefix, paint, clut, use_pack, computed, livery, gs_mip_levels);
    const auto decoded = [&] {
        SharedBuilds::Set s;
        decode_texture_set(tex1, s.textures, "", paint, &s.clut, use_pack, nullptr, nullptr, gs_mip_levels);
        return s;
    };
    constexpr size_t kSmall = 64 * 1024; // (quick to hash: a tyre's, which every car's file may hold)
    const SharedBuilds::Set* set;
    if (tex1.size() <= kSmall) {
        const std::array<u64, 2> h = bytes_hash(tex1);
        set = &shared_->small_sets.get({h[0], h[1], paint, use_pack, gs_mip_levels}, decoded);
    } else {
        const std::tuple<u64, u64, int, bool, bool> key{u64(reinterpret_cast<uintptr_t>(tex1.data())), u64(tex1.size()),
                                                        paint, use_pack, gs_mip_levels};
        auto it = sets_.find(key);
        if (it == sets_.end()) it = sets_.emplace(key, decoded()).first;
        set = &it->second;
    }
    const int first = int(out.size());
    for (size_t i = 0; i < set->textures.size(); ++i) {
        out.push_back(set->textures[i]);
        out.back().name = prefix + std::to_string(i);
    }
    if (clut && !set->clut.empty()) *clut = set->clut;
    return first;
}

void BuildCache::colour_cut(scene::Texture& t, bool wrap_u, bool wrap_v) {
    const std::array<u64, 2> hash = t.rgba.hash();
    bool made = false;
    const scene::Texels& texels =
        shared_->cuts.get({hash[0], hash[1], t.width, t.height, wrap_u, wrap_v}, [&] {
            colour_cut_texels(t, wrap_u, wrap_v);
            made = true;
            return t.rgba;
        });
    if (!made) t.rgba = texels;
}

std::vector<std::vector<scene::Mesh>> BuildCache::lighter(const std::vector<scene::Mesh>& meshes) {
    std::vector<u64> sums;
    for (const scene::Mesh& m : meshes) {
        for (const std::array<u64, 2>& h : {content_hash(m.vertices.data(), m.vertices.size() * sizeof(scene::Vertex)),
                                            content_hash(m.indices.data(), m.indices.size() * sizeof(u32))})
            sums.insert(sums.end(), {h[0], h[1]});
        for (const scene::Primitive& p : m.primitives) sums.push_back(u64(p.first_index) << 32 | p.index_count);
        sums.push_back(m.primitives.size());
    }
    const std::array<u64, 2> hash = content_hash(sums.data(), sums.size() * sizeof(u64));
    std::vector<std::vector<scene::Mesh>> out =
        shared_->lighter.get(hash, [&] { return level_store::get(hash, [&] { return simplify::levels(meshes); }); });
    for (std::vector<scene::Mesh>& level : out)
        for (size_t i = 0; i < level.size(); ++i) {
            scene::Mesh& to = level[i];
            to.name = meshes[i].name, to.node = meshes[i].node, to.transform = meshes[i].transform;
            for (size_t k = 0; k < to.primitives.size(); ++k) {
                const u32 first = to.primitives[k].first_index, count = to.primitives[k].index_count;
                to.primitives[k] = meshes[i].primitives[k];
                to.primitives[k].first_index = first, to.primitives[k].index_count = count;
            }
            std::erase_if(to.primitives, [](const scene::Primitive& p) { return p.index_count == 0; });
        }
    return out;
}

const std::optional<Bytes>& BuildCache::stand_in(const std::function<std::optional<Bytes>()>& read) {
    if (!stand_in_) stand_in_ = read();
    return *stand_in_;
}

} // namespace gt3r::gtm1
