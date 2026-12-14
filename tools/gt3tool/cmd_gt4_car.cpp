// gt3tool gt4-car: a Gran Turismo 4 car's body read from the player's own GT4 disc (src/gt4r, from GT4 Revisited), written
// as a mod car's .glb (docs/MODDING.md "Car models": metres, +Y up, facing +Z, the origin under the wheelbase's middle).
// Nothing of it is kept with the game: tools/gt4_cars/make_gt4_cars.py makes the player's mod from their disc.

#include "tool.h"

#include "base/file.h"
#include "formats/model/gltf_export.h"
#include "gt4r/disc/disc.h"
#include "gt4r/formats/model/car_model.h"
#include "gt4r/formats/model/mdls.h"

#include <cstdio>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace gt3r::tool {
namespace {

int gt4_car(Disc&, const Args& a) {
    const std::string& iso = a[0];
    const std::string& model = a[1];
    const std::string& out = a[2];
    const std::string folder = a.size() > 3 ? a[3] : "lod"; // lod: the races' model (the driver in); menu: the showroom's
    const u32 paint = a.size() > 4 ? u32(std::atoi(a[4].c_str())) : 0;
    const float lift = a.size() > 5 ? float(std::atof(a[5].c_str())) * 0.001f : 0; // the stock ride height, mm
    std::unique_ptr<gt4r::Disc> disc = gt4r::Disc::open(iso);
    Volume& vol = disc->volume();
    const Volume::Entry* e = vol.find("car/" + folder + "/" + model);
    if (!e) {
        std::printf("no car/%s/%s on the disc\n", folder.c_str(), model.c_str());
        return 1;
    }
    const Bytes file = vol.read(*e);
    Bytes pat;
    if (const Volume::Entry* p = vol.find("car/" + folder + "/" + model + ".pat")) pat = vol.read(*p);
    gt4r::car::Options o;
    o.paint = paint;
    o.wheels = false; // GT3 builds the wheels from the car file's tyre sizes and track
    scene::Model m = gt4r::car::build_car(file, pat, nullptr, o, model);
    // GT4's y = 0 is the body's underside at its ride height (docs/formats/model.md in GT4 Revisited: "Frame"); GT3's is
    // the ground. And the parts GT4 draws in each wheel's frame (brake discs and calipers: CarFile suspension links) are
    // modelled about the origin: in a still body they sit together under its middle, so they are left out (GT3 draws
    // the wheels).
    size_t dropped = 0;
    for (scene::Mesh& mesh : m.meshes) {
        std::vector<scene::Primitive> keep;
        for (const scene::Primitive& p : mesh.primitives) {
            bool near = p.index_count > 0;
            for (u32 i = p.first_index; near && i < p.first_index + p.index_count; ++i) {
                const scene::Vertex& v = mesh.vertices[mesh.indices[i]];
                near = std::abs(v.pos[0]) < 0.35f && std::abs(v.pos[2]) < 0.35f && std::abs(v.pos[1]) < 0.35f;
            }
            if (near) ++dropped;
            else keep.push_back(p);
        }
        mesh.primitives = std::move(keep);
        for (scene::Vertex& v : mesh.vertices) v.pos[1] += lift;
    }
    m.compute_bounds();
    std::printf("%zu wheel parts left out, lifted %.3f m\n", dropped, double(lift));
    std::printf("%s: %zu meshes, %zu textures, %u paints\n", model.c_str(), m.meshes.size(), m.textures.size(),
                gt4r::car::paint_count(pat));
    const Bytes glb = export_glb(m);
    if (!write_host_file(out, glb)) {
        std::printf("cannot write %s\n", out.c_str());
        return 1;
    }
    std::printf("wrote %s (%zu bytes)\n", out.c_str(), glb.size());
    return 0;
}

// The car's own rim (its CAR4 file's wheel set, model 0: the front left) as a mod wheel's rim (docs/MODDING.md "The rim
// model": 1 unit about the rim's radius, the axle along x, the outer face at x = 0 facing +x, the rest towards -x, as GT4's
// wheel set has it). GT4's
// wheel and tire sets are in units of their own: across them the tire model's outer radius is the tire's, along x one
// unit is the tire's width (car_model.cpp build_car); GT3 sizes a rim to the tyre's radius less three quarters of its
// sidewall.
int gt4_wheel(Disc&, const Args& a) {
    const std::string& iso = a[0];
    const std::string& model = a[1];
    const std::string& out = a[2];
    const std::string& tyre = a[3]; // "210/80R14"
    const std::string folder = a.size() > 4 ? a[4] : "lod";
    unsigned w_mm = 0, aspect = 0, rim_in = 0;
    if (std::sscanf(tyre.c_str(), "%u/%uR%u", &w_mm, &aspect, &rim_in) != 3) {
        std::printf("tyre size %s: not W/AR D\n", tyre.c_str());
        return 1;
    }
    const float width = w_mm * 0.001f, side = width * aspect * 0.01f, radius = rim_in * 0.0127f + side;
    const float gt3_unit = radius - 0.75f * side; // the game's rim unit, metres
    std::unique_ptr<gt4r::Disc> disc = gt4r::Disc::open(iso);
    Volume& vol = disc->volume();
    const Volume::Entry* e = vol.find("car/" + folder + "/" + model);
    if (!e) {
        std::printf("no car/%s/%s on the disc\n", folder.c_str(), model.c_str());
        return 1;
    }
    const Bytes file = vol.read(*e);
    const gt4r::car::CarFile c = gt4r::car::CarFile::parse(file);
    if (!c.wheel || !c.tire[0]) {
        std::printf("%s has no wheel or tire set\n", model.c_str());
        return 1;
    }
    gt4r::mdls::Options to;
    to.model = 0;
    const scene::Model tire = gt4r::mdls::build_model(ByteSpan(file).subspan(c.tire[0]), to, "tire");
    float tx0 = 1e9f, tx1 = -1e9f, tr = 0;
    for (const scene::Mesh& m : tire.meshes)
        for (const scene::Vertex& v : m.vertices)
            tx0 = std::min(tx0, v.pos[0]), tx1 = std::max(tx1, v.pos[0]), tr = std::max(tr, std::hypot(v.pos[1], v.pos[2]));
    if (tr <= 0 || tx1 <= tx0) {
        std::printf("%s: an empty tire model\n", model.c_str());
        return 1;
    }
    gt4r::mdls::Options wo;
    wo.model = 0;
    wo.scene.outside_sets[gt4r::mdls::kWheelFaceSlot] = gt4r::mdls::kWheelFaceSet;
    wo.scene.wheel_face = 0;
    scene::Model rim = gt4r::mdls::build_model(ByteSpan(file).subspan(c.wheel), wo, model + "_rim");
    const float sr = radius / tr / gt3_unit, sx = width / (tx1 - tx0) / gt3_unit;
    float reach = 0, deep = 0;
    for (scene::Mesh& m : rim.meshes)
        for (scene::Vertex& v : m.vertices) { // (the set's outer face is at x = 0 facing +x already, as GT3's)
            v.pos[0] *= sx, v.pos[1] *= sr, v.pos[2] *= sr;
            reach = std::max(reach, std::hypot(v.pos[1], v.pos[2])), deep = std::min(deep, v.pos[0]);
        }
    rim.compute_bounds();
    GlbExportOptions go;
    go.rim = true;
    if (!write_host_file(out, export_glb(rim, go))) {
        std::printf("cannot write %s\n", out.c_str());
        return 1;
    }
    std::printf("tire model: x %.3f..%.3f, radius %.3f\n", double(tx0), double(tx1), double(tr));
    std::printf("%s: rim reaches %.2f units, %.2f deep (tyre %s: unit %.3f m)\n", out.c_str(), double(reach), double(-deep),
                tyre.c_str(), double(gt3_unit));
    return 0;
}

} // namespace

GT3TOOL_COMMAND(gt4_wheel, "gt4-wheel", "<gt4 disc> <model> <out.glb> <tyre size> [lod | menu]",
                "a Gran Turismo 4 car's own rim from its disc as a mod wheel's .glb", 4, gt4_wheel);

GT3TOOL_COMMAND(gt4_car, "gt4-car", "<gt4 disc> <model> <out.glb> [lod | menu] [paint] [ride height mm]",
                "a Gran Turismo 4 car's body from its disc as a mod car's .glb", 3, gt4_car);

} // namespace gt3r::tool
