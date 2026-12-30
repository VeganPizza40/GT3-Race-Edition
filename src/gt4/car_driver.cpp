// A Gran Turismo 4 car's driver, posed once (car_driver.h). The sets, their parts and the skeleton's sizes are read as GT4
// Revisited's race/driver_figure.cpp does; the posture is its solver's (gt4r/race/driver_posture.h).

#include "gt4/car_driver.h"

#include "gt4r/formats/model/car_model.h"
#include "gt4r/formats/model/mdls.h"
#include "gt4r/formats/model/mdls_skin.h"
#include "gt4r/race/driver_posture.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace gt3r::gt4 {
namespace {

namespace posture = gt4r::race::posture;
namespace mdls = gt4r::mdls;

// A set's extension record (header +0x68: u8 its size in dwords, u24 its id, the data); empty: none.
ByteSpan extension(ByteSpan set, u32 id) {
    if (set.size() < 0x6C) return {};
    for (size_t at = rd32(set, 0x68); at && at + 4 <= set.size();) {
        const u32 head = rd32(set, at), words = head & 0xFF;
        if (!words || !(head >> 8)) break;
        const size_t bytes = size_t(words) * 4;
        if (head >> 8 == id && at + bytes <= set.size()) return set.subspan(at + 4, bytes - 4);
        at += bytes;
    }
    return {};
}

posture::Skeleton skeleton_of(ByteSpan set) {
    const ByteSpan d = extension(set, 0x800000);
    std::array<posture::F, 15> sizes;
    if (d.size() < 4 * sizes.size()) throw FormatError("driver set without its skeleton's sizes");
    for (size_t i = 0; i < sizes.size(); ++i) sizes[i] = posture::F::raw(rd32(d, 4 * i));
    return posture::build_skeleton(sizes);
}

render::Mat4 node_matrix(const posture::Bone& b) {
    const posture::V3 x = posture::x_axis(b.q), y = posture::y_axis(b.q), z = posture::z_axis(b.q);
    render::Mat4 m;
    m.m = {x.x.host(), x.y.host(), x.z.host(), 0, y.x.host(), y.y.host(), y.z.host(), 0, z.x.host(), z.y.host(), z.z.host(), 0,
           b.pos.x.host(), b.pos.y.host(), b.pos.z.host(), 1};
    return m;
}

int node_named(const std::string& name) {
    for (int n = 0; n < posture::kNodes; ++n)
        if (name == posture::kNodeNames[n]) return n;
    return -1;
}

void place(scene::Mesh& mesh, const render::Mat4& at) {
    render::Mat4 own;
    own.m = mesh.transform;
    const render::Mat4 m = at * own;
    for (scene::Vertex& v : mesh.vertices) {
        float p[3], n[3];
        for (int r = 0; r < 3; ++r) {
            p[r] = m.at(r, 0) * v.pos[0] + m.at(r, 1) * v.pos[1] + m.at(r, 2) * v.pos[2] + m.at(r, 3);
            n[r] = m.at(r, 0) * v.normal[0] + m.at(r, 1) * v.normal[1] + m.at(r, 2) * v.normal[2];
        }
        const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (int r = 0; r < 3; ++r) v.pos[r] = p[r], v.normal[r] = len > 1e-6f ? n[r] / len : v.normal[r];
    }
    mesh.transform = scene::Mesh{}.transform;
}

int cockpit_kind(ByteSpan file, const gt4r::car::CarFile& c) { return c.info && c.info + 4 <= file.size() ? file[c.info + 2] : 0; }

} // namespace

std::string car_driver_file(ByteSpan file) {
    const gt4r::car::CarFile c = gt4r::car::CarFile::parse(file);
    if (c.driver) return {};
    switch (cockpit_kind(file, c)) { // (the program's 0x3B5438; kind 1's figure is the one its race cars start with)
    case 1: return "character/driver3.mdl";
    case 2: return "character/driver4.mdl";
    case 5:
    case 7: return "character/classic1.mdl";
    case 6: return "character/classic2.mdl";
    case 0xE: return "character/driver.mdl";
    default: return {};
    }
}

scene::Model car_driver(ByteSpan file, ByteSpan figure, const std::string& name) {
    scene::Model out;
    const gt4r::car::CarFile c = gt4r::car::CarFile::parse(file);
    if (posture::figure_class(cockpit_kind(file, c)) == posture::FigureClass::None) return out;
    const ByteSpan set = c.driver ? file.subspan(c.driver) : figure;
    if (set.empty()) return out;
    posture::Skeleton skeleton = skeleton_of(set);
    posture::PostureInput in = posture::still_posture(posture::read_posture_cockpit(file, false));
    posture::solve(in.controls, skeleton, in.places, in.has_gaze ? &in.gaze : nullptr);

    const std::vector<mdls::Bone> bones = mdls::read_bones(set);
    u32 slots = 0;
    for (const mdls::Bone& b : bones) slots = std::max(slots, b.index + 1);
    mdls::Palette palette(slots, render::Mat4::identity());
    for (const mdls::Bone& b : bones)
        if (const int n = node_named(b.name); n >= 0) palette[b.index] = node_matrix(skeleton[n]) * b.inverse_bind;
    const mdls::SkinTable skin = bones.empty() ? mdls::SkinTable{} : mdls::SkinTable::of(set);

    const u32 models = mdls::read_header(set).models;
    for (const mdls::Symbol& s : mdls::read_symbols(set)) {
        if (s.value >= models) continue;
        const bool skinned = s.name == "SKINNING", by_bone = s.name == "CRANIUM2";
        const int node = by_bone ? int(posture::kCranium) : node_named(s.name);
        if (!skinned && node < 0) continue;
        mdls::Options o;
        o.model = int(s.value);
        scene::Model part = mdls::build_model(set, o, name + "_driver");
        if (skinned && !skin.empty()) {
            std::vector<scene::Mesh> posed;
            mdls::pose(part.meshes, skin, palette, posed);
            part.meshes = std::move(posed);
        } else {
            render::Mat4 at = skinned ? render::Mat4::identity() : node_matrix(skeleton[node]);
            if (by_bone) // (its vertices are the stored pose's)
                for (const mdls::Bone& b : bones)
                    if (b.name == posture::kNodeNames[node]) at = at * b.inverse_bind;
            for (scene::Mesh& mesh : part.meshes) place(mesh, at);
        }
        const int first = int(out.textures.size());
        for (scene::Mesh& mesh : part.meshes) {
            if (mesh.lod || mesh.indices.empty()) continue;
            for (scene::Primitive& p : mesh.primitives)
                if (p.texture >= 0) p.texture += first;
            out.meshes.push_back(std::move(mesh));
        }
        for (scene::Texture& t : part.textures) out.textures.push_back(std::move(t));
    }
    out.compute_bounds();
    return out;
}

} // namespace gt3r::gt4
