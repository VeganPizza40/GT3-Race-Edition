// A Gran Turismo 4 car's body and rims as a mod car's models (car_body.h).

#include "gt4/car_body.h"

#include "base/log.h"
#include "formats/model/gltf_export.h"
#include "gt4r/formats/model/car_model.h"
#include "gt4r/formats/model/mdls.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

namespace gt3r::gt4 {

scene::Model car_body(ByteSpan car_file, ByteSpan pat_file, const std::string& model, u32 paint, float lift, bool lights) {
    const ByteSpan file = car_file;
    Bytes pat(pat_file.begin(), pat_file.end());
    // The body's lamps (docs/formats/model.md in GT4 Revisited, "Callbacks"): GT4 draws a lamp's lens in a switch,
    // callback 7 the lamp level (0 lights off, 1 on: the lit head and tail lenses) and callback 0 the brake (1: the
    // lit brake lenses). GT3 has no switches: the body is drawn with the brake off and the lights `lights` (on: the
    // night model), and its lenses are marked by their materials, as a glTF car's are (docs/MODDING.md "Car
    // models"): the lit lenses of lights on self-lit ("lamp"); the brake's two cases both kept, its lit lenses drawn
    // only in GT3's brake body (while braking, and as tail lamps after sunset: "brakeon") and the unlit ones only
    // outside it ("brakeoff").
    const gt4r::car::CarFile c = gt4r::car::CarFile::parse(file);
    if (c.body_paint && c.body_paint < file.size()) pat = Bytes(file.begin() + ptrdiff_t(c.body_paint), file.end());
    const bool painted = gt4r::car::paint_count(pat) > 0;
    const Bytes set = painted ? gt4r::car::apply_paint(ByteSpan(file).subspan(c.body), pat, paint)
                              : Bytes(file.begin() + ptrdiff_t(c.body), file.end());
    auto build = [&](int level, int brake) {
        gt4r::mdls::Options mo;
        mo.model = 0;
        mo.scene.resolve_callbacks = true;
        mo.scene.resolve_listed_only = true;
        mo.scene.callback_values = {{0, brake}, {7, level}};
        return gt4r::mdls::build_model(set, mo, model);
    };
    // The builds compared shape by shape: a primitive's mark is its texture and its triangles' corners.
    auto mark = [](const scene::Mesh& mesh, const scene::Primitive& p) {
        double sx = 0, sy = 0, sz = 0;
        for (u32 i = p.first_index; i < p.first_index + p.index_count; ++i) {
            const scene::Vertex& v = mesh.vertices[mesh.indices[i]];
            sx += v.pos[0], sy += v.pos[1], sz += v.pos[2];
        }
        char b[160];
        std::snprintf(b, sizeof b, "%d %u %u %.4f %.4f %.4f", p.texture, p.flags, p.index_count, sx, sy, sz);
        return std::string(b);
    };
    auto marks_of = [&](const scene::Model& x) {
        std::multiset<std::string> out;
        for (const scene::Mesh& mesh : x.meshes)
            for (const scene::Primitive& p : mesh.primitives) out.insert(mark(mesh, p));
        return out;
    };
    const int level = lights ? 1 : 0;
    scene::Model m = build(level, 0);
    const scene::Model pressed = build(level, 1);
    const std::multiset<std::string> off_marks = lights ? marks_of(build(0, 0)) : marks_of(m), pressed_marks = marks_of(pressed),
                                     base_marks = marks_of(m);
    size_t lit_n = 0, on_n = 0, off_n = 0;
    for (scene::Mesh& mesh : m.meshes)
        for (scene::Primitive& p : mesh.primitives) {
            const std::string k = mark(mesh, p);
            if (!pressed_marks.count(k)) { // drawn only with the brake off (with the lights on: never, below)
                p.flags |= scene::kBrakeUnlit;
                ++off_n;
            } else if (!off_marks.count(k)) { // drawn only with the lights on
                p.material.valid = true;
                std::fill(p.material.emission, p.material.emission + 3, 0.6f);
                ++lit_n;
            }
        }
    // The lit brake lenses: the pressed build's shapes the body has not, added to it.
    if (m.meshes.size() == pressed.meshes.size())
        for (size_t i = 0; i < m.meshes.size(); ++i) {
            scene::Mesh& to = m.meshes[i];
            const scene::Mesh& from = pressed.meshes[i];
            for (const scene::Primitive& p : from.primitives) {
                if (base_marks.count(mark(from, p))) continue;
                scene::Primitive q = p;
                q.first_index = u32(to.indices.size());
                for (u32 k = p.first_index; k < p.first_index + p.index_count; ++k) {
                    to.indices.push_back(u32(to.vertices.size()));
                    to.vertices.push_back(from.vertices[from.indices[k]]);
                }
                q.material.valid = true;
                q.material.lamp_emission[0] = 1.2f, q.material.lamp_emission[1] = 0.25f;
                // With the lights on the lit lens is the tail lamp, always drawn and self-lit (GT4 lights a tail lamp by
                // its glow alone; GT3's evening and night models have lit lenses), brighter while braking.
                if (lights) std::fill(q.material.emission, q.material.emission + 3, 0.6f);
                else q.flags |= scene::kBrakeLit;
                to.primitives.push_back(q);
                ++on_n;
            }
        }
    if (lights)
        for (scene::Mesh& mesh : m.meshes)
            std::erase_if(mesh.primitives, [](const scene::Primitive& p) { return (p.flags & scene::kBrakeUnlit) != 0; });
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
    // A shape GT4 draws without a blend state can have see-through texels over a lamp: a trim's empty middle, or a gloss
    // laid over the lens whose texture is see-through everywhere. GT3 draws it solid, black over the lamp, so such a
    // shape lying over a lamp's lens is given a state: blended when no texel of its texture is whole (the gloss), else
    // cut out where its texels are empty. Elsewhere a solid shape's alpha is its reflection's (a body panel, a grille)
    // and is left as it is.
    std::map<int, std::pair<u32, u32>> alpha_of; // texture -> its texels' least and greatest alpha
    auto alpha = [&](int t) {
        if (auto it = alpha_of.find(t); it != alpha_of.end()) return it->second;
        u32 lo = 255, hi = 0;
        if (t >= 0 && size_t(t) < m.textures.size())
            for (u32 px : m.textures[size_t(t)].rgba) lo = std::min(lo, px >> 24), hi = std::max(hi, px >> 24);
        return alpha_of[t] = {lo, hi};
    };
    struct Box {
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    };
    auto box_of = [](const scene::Mesh& mesh, const scene::Primitive& p) {
        Box bx;
        for (u32 i = p.first_index; i < p.first_index + p.index_count; ++i)
            for (int k = 0; k < 3; ++k) {
                const float v = mesh.vertices[mesh.indices[i]].pos[k];
                bx.lo[k] = std::min(bx.lo[k], v), bx.hi[k] = std::max(bx.hi[k], v);
            }
        return bx;
    };
    auto is_lens = [](const scene::Primitive& p) {
        const scene::Material& mt = p.material;
        return (p.flags & (scene::kBrakeLit | scene::kBrakeUnlit)) || mt.lamp_emission[0] > 0 || mt.emission[0] > 0.5f;
    };
    std::vector<Box> lenses; // each lens triangle's (a shape can hold lenses all round the car: side markers)
    for (const scene::Mesh& mesh : m.meshes)
        for (const scene::Primitive& p : mesh.primitives)
            if (is_lens(p))
                for (u32 t = 0; t + 3 <= p.index_count; t += 3) {
                    scene::Primitive tri = p;
                    tri.first_index = p.first_index + t, tri.index_count = 3;
                    lenses.push_back(box_of(mesh, tri));
                }
    // A cover is small: a trim or a gloss over a lamp, not a panel of the body or a grille.
    auto small = [](const Box& bx) { return bx.hi[1] - bx.lo[1] < 0.3f && bx.hi[2] - bx.lo[2] < 0.25f; };
    auto over_lens = [&](const Box& bx) {
        for (const Box& l : lenses) {
            bool hit = true;
            for (int k = 0; k < 3 && hit; ++k) {
                const float pad = k == 2 ? 0.08f : 0.02f; // (along the car: a cover stands a little out from its lens)
                hit = bx.lo[k] <= l.hi[k] + pad && bx.hi[k] >= l.lo[k] - pad;
            }
            if (hit) return true;
        }
        return false;
    };
    size_t cut = 0, blended = 0, windows = 0;
    for (scene::Mesh& mesh : m.meshes)
        for (scene::Primitive& p : mesh.primitives) {
            const auto [lo, hi] = alpha(p.texture);
            const bool solid = !(p.flags & (scene::kAlphaBlend | scene::kAdditive | scene::kAlphaTest | scene::kMultiplyDest));
            if (solid && hi < 248 && !is_lens(p) && small(box_of(mesh, p)) && over_lens(box_of(mesh, p))) {
                p.flags |= scene::kAlphaTest | scene::kAlphaBlend;
                p.alpha_ref = 0.03f;
                ++blended;
            } else if (solid && lo < 8) {
                p.flags |= scene::kAlphaTest;
                p.alpha_ref = 0.03f;
                ++cut;
            }
            // A blended shape is a window when its texture is evenly see-through: none of it whole, none empty (cut to a
            // shape it is a decal, which GT3's window reflection would cover whole; partly whole, a body part blended
            // by its reflection's alpha). Only windows are exported as glass (GlbExportOptions::glass_by_flag).
            if ((p.flags & scene::kAlphaBlend) && !(p.flags & scene::kAdditive)) {
                if (lo >= 8 && hi < 248) p.flags |= scene::kGlass, ++windows;
                else if (!(p.flags & scene::kAlphaTest)) p.flags |= scene::kAlphaTest, p.alpha_ref = 0.03f;
            }
        }
    // GT4's reflections: a solid shape's texel alpha is how much it reflects (body paint, chrome, a grille), the
    // environment drawn over it weighted by that alpha (GT4 Revisited: docs/formats/model.md). GT3's car reflection
    // passes do the same when textured with the shape under them (gtm1 weighted_reflection: the texel is the weight), so
    // each solid textured shape that reflects anywhere gets one: additive, environment-mapped, over the same triangles,
    // with GT3's Fresnel-like rows (stronger at a glancing view); a shape cut out where its texels are empty too (there
    // its alpha is near nothing: no reflection). Not windows (the loader adds glass its own), lenses, or blended shapes.
    // (GT4's own reflection passes, untextured blends weighted in GT4 by the frame alpha the shape under them left, are
    // left out: drawn by their own alpha they would cover the body whole)
    for (scene::Mesh& mesh : m.meshes)
        std::erase_if(mesh.primitives, [](const scene::Primitive& p) { return (p.flags & scene::kEnvironmentMap) != 0; });
    // How strongly: 0.8 of the texel's alpha (GT4CAR_ENV, 0 .. 0.97, to try others)
    const float env_w = std::getenv("GT4CAR_ENV") ? float(std::atof(std::getenv("GT4CAR_ENV"))) : 0.8f;
    size_t reflecting = 0;
    for (scene::Mesh& mesh : m.meshes) {
        const size_t n = mesh.primitives.size();
        for (size_t k = 0; k < n; ++k) {
            const scene::Primitive p = mesh.primitives[k];
            const u32 drawn = scene::kAlphaBlend | scene::kAdditive | scene::kMultiplyDest | scene::kGlass |
                              scene::kEnvironmentMap;
            if ((p.flags & drawn) || p.texture < 0 || is_lens(p) || !p.index_count) continue;
            if (alpha(p.texture).second < 8) continue; // (reflects nowhere)
            scene::Primitive e;
            e.first_index = u32(mesh.indices.size());
            e.index_count = p.index_count;
            e.texture = p.texture;
            e.flags = scene::kAdditive | scene::kEnvironmentMap | scene::kUnlit | scene::kNoDepthWrite | (p.flags & scene::kDoubleSided);
            e.under_ref = -1; // (every texel's alpha is the weight)
            e.env_rows = true;
            for (int c = 0; c < 3; ++c) e.env_c0[c] = 1.0f, e.env_c1[c] = 0.8f; // 1 - 0.8 cos
            for (u32 i = p.first_index; i < p.first_index + p.index_count; ++i) {
                scene::Vertex v = mesh.vertices[mesh.indices[i]];
                // (the weight in the vertex alpha: the pass adds the environment x Ad, Ad = vertex x texel alpha; at a
                // full Ad GT3 skips the texel, as an earlier pass's, so it stays under 1)
                const u8 w8 = u8(std::clamp(env_w, 0.0f, 0.97f) * 255.0f + 0.5f);
                v.color = (u32(w8) << 24) | 0x00FFFFFFu;
                mesh.indices.push_back(u32(mesh.vertices.size()));
                mesh.vertices.push_back(v);
            }
            mesh.primitives.push_back(e);
            ++reflecting;
        }
    }
    m.compute_bounds();
    LOG_DEBUG("GT4 car %s: lights %s, %zu lit lens parts, brake lenses %zu lit %zu unlit, %zu windows, %zu reflecting, "
              "%zu cut out, %zu blended over lamps, %zu wheel parts left out",
              model.c_str(), lights ? "on" : "off", lit_n, on_n, off_n, windows, reflecting, cut, blended, dropped);
    return m;
}

Bytes car_body_glb(const scene::Model& body) {
    GlbExportOptions go;
    go.glass_by_flag = true;
    go.reflections = true; // (the reflection passes above)
    return export_glb(body, go);
}

// The car's own rim (its CAR4 file's wheel set, model 0: the front left) as a mod wheel's rim (docs/MODDING.md "The rim
// model": 1 unit about the rim's radius, the axle along x, the outer face at x = 0 facing +x, the rest towards -x, as GT4's
// wheel set has it). GT4's
// wheel and tire sets are in units of their own: across them the tire model's outer radius is the tire's, along x one
// unit is the tire's width (car_model.cpp build_car); GT3 sizes a rim to the tyre's radius less three quarters of its
// sidewall.
Bytes car_rim_glb(ByteSpan file, const std::string& model, const std::string& tyre) {
    unsigned w_mm = 0, aspect = 0, rim_in = 0;
    if (std::sscanf(tyre.c_str(), "%u/%uR%u", &w_mm, &aspect, &rim_in) != 3) {
        return {};
    }
    const float width = w_mm * 0.001f, side = width * aspect * 0.01f, radius = rim_in * 0.0127f + side;
    const float gt3_unit = radius - 0.75f * side; // the game's rim unit, metres
    const gt4r::car::CarFile c = gt4r::car::CarFile::parse(file);
    if (!c.wheel || !c.tire[0]) {
        return {};
    }
    gt4r::mdls::Options to;
    to.model = 0;
    const scene::Model tire = gt4r::mdls::build_model(ByteSpan(file).subspan(c.tire[0]), to, "tire");
    float tx0 = 1e9f, tx1 = -1e9f, tr = 0;
    for (const scene::Mesh& m : tire.meshes)
        for (const scene::Vertex& v : m.vertices)
            tx0 = std::min(tx0, v.pos[0]), tx1 = std::max(tx1, v.pos[0]), tr = std::max(tr, std::hypot(v.pos[1], v.pos[2]));
    if (tr <= 0 || tx1 <= tx0) {
        return {};
    }
    gt4r::mdls::Options wo;
    wo.model = 0;
    wo.scene.outside_sets[gt4r::mdls::kWheelFaceSlot] = gt4r::mdls::kWheelFaceSet;
    wo.scene.wheel_face = 0;
    scene::Model rim = gt4r::mdls::build_model(ByteSpan(file).subspan(c.wheel), wo, model + "_rim");
    const float sr = radius / tr / gt3_unit, sx = width / (tx1 - tx0) / gt3_unit;
    for (scene::Mesh& m : rim.meshes)
        for (scene::Vertex& v : m.vertices) { // (the set's outer face is at x = 0 facing +x already, as GT3's)
            v.pos[0] *= sx, v.pos[1] *= sr, v.pos[2] *= sr;
        }
    rim.compute_bounds();
    GlbExportOptions go;
    go.rim = true;
    return export_glb(rim, go);
}

} // namespace gt3r::gt4
