// Course commands: inspect course files, export OBJ, render offline previews.
//
//   course-info   <vol-path>                       sections, road and AI line stats
//   course-obj    <vol-path> <outdir> [opts]       OBJ + MTL + PNG textures (+ road / lines; glb: binary glTF too)
//   course-shot   <vol-path> <out.png> [opts]      software-rendered preview
//   course-survey [prefix]                         decode every course file, report coverage
//   course-import <course.glb> <out> [textures=D]  a course .glb (course-obj glb) back to a course file, warning of
//                                                  what passes the PS2's limits; pictures bigger than their textures
//                                                  to D (default: textures/ beside <out>)
//
// Options: top | persp (shot view), road, lines, sky, scenery2, reflections, noscenery, courseline, size=N, glb.

#include "tool.h"

#include "formats/course/course_limits.h"
#include "formats/course/course_glb.h"
#include "formats/course/course_native.h"
#include "formats/model/gltf.h"
#include "formats/model/gtm1_writer.h"
#include "formats/texture_pack.h"
#include "formats/course/course_model.h"
#include "formats/model/gltf_export.h"
#include "formats/png_writer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>

namespace gt3r::tool {

namespace {

using namespace gt3r::course;

bool has_opt(const Args& a, size_t from, const std::string& o) {
    for (size_t i = from; i < a.size(); ++i)
        if (a[i] == o) return true;
    return false;
}

int int_opt(const Args& a, size_t from, const std::string& key, int def) {
    for (size_t i = from; i < a.size(); ++i)
        if (a[i].rfind(key + "=", 0) == 0) return std::atoi(a[i].c_str() + key.size() + 1);
    return def;
}

CourseModelOptions model_opts(const Args& a, size_t from) {
    CourseModelOptions o;
    o.road_mesh = has_opt(a, from, "road");
    o.ai_lines = has_opt(a, from, "lines");
    o.sky = has_opt(a, from, "sky");
    o.scenery2 = has_opt(a, from, "scenery2");
    o.reflections = has_opt(a, from, "reflections");
    if (has_opt(a, from, "noscenery")) o.scenery = o.backdrop = o.course_line = false;
    if (has_opt(a, from, "courseline")) o.course_line = true; // with noscenery: the licence line alone
    return o;
}

int cmd_course_info(Disc& disc, const Args& a) {
    Bytes data = disc.volume().read(need(disc.volume(), a[0]));
    Course c = load_course(data);
    std::printf("%zu bytes, %zu sections\n", data.size(), c.file.sections().size());
    for (const CourseSection& s : c.file.sections())
        std::printf("  slot %2d @%08x %9u  %s\n", s.slot, s.offset, s.size, s.tag.c_str());
    const Road& r = c.road;
    std::printf("road: id %08x length %.1f m, %zu segments, %zu triangles, %zu walls (%zu points), %zu checkpoints, "
                "%zu grid slots, %zu markers\n",
                r.course_id, r.length, r.segments.size(), r.triangle_count(), r.walls.size(), r.wall_points.size(),
                r.checkpoints.size(), r.grid.size(), r.markers.size());
    std::map<u32, size_t> surf;
    for (const RoadSegment& s : r.segments)
        for (const RoadTriangle& t : s.triangles) surf[t.surface]++;
    std::printf("surfaces:");
    for (auto& [k, n] : surf) std::printf(" %u:%zu", k, n);
    std::printf("\nai lines (build \"%s\"):", c.ai.build.c_str());
    for (const AiLine& l : c.ai.lines) std::printf(" %zu%s", l.points.size(), l.closed ? "c" : "");
    std::printf("\n");
    for (size_t i = 0; i < r.grid.size(); ++i)
        std::printf("  grid %zu: %.2f %.2f %.2f yaw %.3f\n", i, r.grid[i].pos.x, r.grid[i].pos.y, r.grid[i].pos.z,
                    r.grid[i].yaw);
    return 0;
}

// --- OBJ export ------------------------------------------------------------

int cmd_course_obj(Disc& disc, const Args& a) {
    Bytes data = disc.volume().read(need(disc.volume(), a[0]));
    std::string name = a[0].substr(a[0].find_last_of('/') + 1);
    scene::Model m = build_course_model(data, model_opts(a, 2), name);
    std::string dir = a[1];
    std::string obj, mtl;
    obj += "mtllib " + name + ".mtl\n";
    for (size_t t = 0; t < m.textures.size(); ++t) {
        const scene::Texture& tex = m.textures[t];
        char fn[64];
        std::snprintf(fn, sizeof(fn), "tex%04zu.png", t);
        if (!save(dir + "/" + fn, encode_png(tex.width, tex.height, tex.rgba))) return 1;
        mtl += "newmtl t" + std::to_string(t) + "\nKd 1 1 1\nmap_Kd " + fn + "\n";
    }
    mtl += "newmtl untextured\nKd 1 1 1\n";
    size_t vbase = 1;
    for (const scene::Mesh& mesh : m.meshes) {
        obj += "o " + mesh.name + "\n";
        char line[256];
        for (const scene::Vertex& v : mesh.vertices) {
            std::snprintf(line, sizeof(line), "v %.4f %.4f %.4f %.3f %.3f %.3f\nvt %.5f %.5f\n", v.pos[0], v.pos[1],
                          v.pos[2], (v.color & 0xFF) / 255.0, ((v.color >> 8) & 0xFF) / 255.0,
                          ((v.color >> 16) & 0xFF) / 255.0, v.uv[0], 1.0 - v.uv[1]);
            obj += line;
        }
        for (const scene::Primitive& p : mesh.primitives) {
            obj += p.texture >= 0 ? "usemtl t" + std::to_string(p.texture) + "\n" : "usemtl untextured\n";
            for (u32 i = p.first_index; i + 3 <= p.first_index + p.index_count; i += 3) {
                size_t i0 = vbase + mesh.indices[i], i1 = vbase + mesh.indices[i + 1], i2 = vbase + mesh.indices[i + 2];
                std::snprintf(line, sizeof(line), "f %zu/%zu %zu/%zu %zu/%zu\n", i0, i0, i1, i1, i2, i2);
                obj += line;
            }
        }
        vbase += mesh.vertices.size();
    }
    bool ok = save(dir + "/" + name + ".obj", ByteSpan(reinterpret_cast<const u8*>(obj.data()), obj.size())) &&
              save(dir + "/" + name + ".mtl", ByteSpan(reinterpret_cast<const u8*>(mtl.data()), mtl.size()));
    if (ok && has_opt(a, 2, "glb")) {
        // The whole course, a layer per model, every pass kept; the road reflection's settings beside it.
        std::string ini;
        ok = save(dir + "/" + name + ".glb", export_course_glb(data, name, &ini));
        if (ok && !ini.empty()) ok = save(dir + "/" + name + ".ini", ByteSpan(reinterpret_cast<const u8*>(ini.data()), ini.size()));
    }
    std::printf("%zu meshes, %zu textures -> %s\n", m.meshes.size(), m.textures.size(), dir.c_str());
    return ok ? 0 : 1;
}

// --- Software preview renderer ---------------------------------------------

struct Raster {
    int w, h;
    std::vector<u32> color;
    std::vector<float> depth;
    Raster(int w_, int h_) : w(w_), h(h_), color(size_t(w_) * h_, 0xFF302820u), depth(size_t(w_) * h_, 1e30f) {}
};

struct SV {
    float x, y, z; // screen x, y, depth (smaller = nearer)
    float w;       // 1 / view depth for perspective-correct interpolation (1 for ortho)
    float u, v, r, g, b;
};

u32 shade(const scene::Model& m, int tex, float u, float v, float r, float g, float b, bool& discard) {
    float tr = 1, tg = 1, tb = 1;
    discard = false;
    if (tex >= 0 && tex < int(m.textures.size())) {
        const scene::Texture& t = m.textures[size_t(tex)];
        if (t.width && t.height) {
            float fu = u - std::floor(u), fv = v - std::floor(v);
            u32 x = std::min(t.width - 1, u32(fu * float(t.width)));
            u32 y = std::min(t.height - 1, u32(fv * float(t.height)));
            u32 c = t.rgba[size_t(y) * t.width + x];
            if ((c >> 24) < 40) {
                discard = true;
                return 0;
            }
            tr = (c & 0xFF) / 255.f, tg = ((c >> 8) & 0xFF) / 255.f, tb = ((c >> 16) & 0xFF) / 255.f;
        }
    }
    auto cl = [](float f) { return u32(std::clamp(f, 0.f, 1.f) * 255.f + 0.5f); };
    return 0xFF000000u | cl(tr * r) | cl(tg * g) << 8 | cl(tb * b) << 16;
}

void draw_tri(Raster& R, const scene::Model& m, int tex, SV a, SV b, SV c) {
    float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::fabs(area) < 1e-9f) return;
    int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
    int x1 = std::min(R.w - 1, int(std::ceil(std::max({a.x, b.x, c.x}))));
    int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
    int y1 = std::min(R.h - 1, int(std::ceil(std::max({a.y, b.y, c.y}))));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area;
            float w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area;
            float w2 = 1 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            float z = w0 * a.z + w1 * b.z + w2 * c.z;
            size_t i = size_t(y) * R.w + x;
            if (z >= R.depth[i]) continue;
            float iw = w0 * a.w + w1 * b.w + w2 * c.w;
            auto I = [&](float SV::*f) { return (w0 * a.*f * a.w + w1 * b.*f * b.w + w2 * c.*f * c.w) / iw; };
            bool discard;
            u32 col = shade(m, tex, I(&SV::u), I(&SV::v), I(&SV::r), I(&SV::g), I(&SV::b), discard);
            if (discard) continue;
            R.depth[i] = z;
            R.color[i] = col;
        }
}

int cmd_course_shot(Disc& disc, const Args& a) {
    Bytes data = disc.volume().read(need(disc.volume(), a[0]));
    CourseModelOptions opt = model_opts(a, 2);
    bool persp = has_opt(a, 2, "persp");
    if (persp) opt.sky = true;
    scene::Model m = build_course_model(data, opt);
    Course c = load_course(data);
    int size = int_opt(a, 2, "size", 1600);

    // Bounds for the top-down view: the road (scenery extends far beyond it).
    float bx0 = 1e30f, bx1 = -1e30f, bz0 = 1e30f, bz1 = -1e30f;
    for (const RoadSegment& s : c.road.segments) {
        bx0 = std::min(bx0, s.bounds_min.x), bx1 = std::max(bx1, s.bounds_max.x);
        bz0 = std::min(bz0, s.bounds_min.z), bz1 = std::max(bz1, s.bounds_max.z);
    }
    float margin = 0.06f * std::max(bx1 - bx0, bz1 - bz0);
    bx0 -= margin, bx1 += margin, bz0 -= margin, bz1 += margin;
    int W = size, H = size;
    if (!persp) H = std::max(16, int(float(size) * (bz1 - bz0) / (bx1 - bx0)));
    Raster R(W, H);

    // Perspective camera: behind grid slot 0, looking along the road.
    float cx = 0, cy = 0, cz = 0, fx = 0, fz = 1;
    if (persp && !c.road.grid.empty()) {
        const GridSlot& g = c.road.grid[0];
        // Direction: towards the nearest checkpoint's travel direction.
        const Checkpoint* best = nullptr;
        float bd = 1e30f;
        for (const Checkpoint& k : c.road.checkpoints) {
            float d = std::hypot((k.x0 + k.x1) / 2 - g.pos.x, (k.z0 + k.z1) / 2 - g.pos.z);
            if (d < bd) bd = d, best = &k;
        }
        if (best) fx = best->dir_x, fz = best->dir_z;
        if (has_opt(a, 2, "back")) fx = -fx, fz = -fz;
        float y = c.road.height_at(g.pos.x, g.pos.z).value_or(g.pos.y);
        cx = g.pos.x - fx * 14, cz = g.pos.z - fz * 14, cy = y + 5;
    }
    float rx = -fz, rz = fx; // right vector (right-handed, Y up)
    float focal = float(W) * 0.6f;

    auto project = [&](const scene::Vertex& v, SV& o) -> bool {
        o.u = v.uv[0], o.v = v.uv[1];
        o.r = (v.color & 0xFF) / 128.f, o.g = ((v.color >> 8) & 0xFF) / 128.f, o.b = ((v.color >> 16) & 0xFF) / 128.f;
        o.r = std::min(o.r, 2.f), o.g = std::min(o.g, 2.f), o.b = std::min(o.b, 2.f);
        if (!persp) {
            o.x = (v.pos[0] - bx0) / (bx1 - bx0) * float(W);
            o.y = (bz1 - v.pos[2]) / (bz1 - bz0) * float(H);
            o.z = -v.pos[1];
            o.w = 1;
            return true;
        }
        float dx = v.pos[0] - cx, dy = v.pos[1] - cy, dz = v.pos[2] - cz;
        float depth = dx * fx + dz * fz - dy * 0.12f;
        if (depth < 0.5f) return false;
        float sx = dx * rx + dz * rz;
        float sy = dy + (dx * fx + dz * fz) * 0.12f;
        o.x = float(W) / 2 + sx / depth * focal;
        o.y = float(H) / 2 - sy / depth * focal;
        o.z = depth;
        o.w = 1 / depth;
        return true;
    };
    // Prelit colours use 0x80 = 1.0 like the GS; overlays use 0xFF, so treat unlit untextured as-is.
    for (const scene::Mesh& mesh : m.meshes) {
        bool overlay = mesh.name == "road" || mesh.name == "centre_line" || mesh.name.rfind("ai_line", 0) == 0;
        for (const scene::Primitive& p : mesh.primitives) {
            for (u32 i = p.first_index; i + 3 <= p.first_index + p.index_count; i += 3) {
                SV s[3];
                bool ok = true;
                for (int k = 0; k < 3; ++k) ok &= project(mesh.vertices[mesh.indices[i + k]], s[k]);
                if (!ok) continue;
                if (overlay)
                    for (SV& q : s) q.r *= 0.5f, q.g *= 0.5f, q.b *= 0.5f, q.z -= persp ? 0.05f : 1000.f;
                draw_tri(R, m, p.texture, s[0], s[1], s[2]);
            }
        }
    }
    std::printf("%zu meshes, %zu textures, %dx%d\n", m.meshes.size(), m.textures.size(), W, H);
    return save(a[1], encode_png(u32(W), u32(H), R.color)) ? 0 : 1;
}

// --- Survey ------------------------------------------------------------------

int cmd_course_survey(Disc& disc, const Args& a) {
    std::string prefix = a.empty() ? "courses/" : a[0];
    size_t files = 0, ok = 0, model_ok = 0, not_courses = 0;
    std::map<std::string, size_t> errors;
    for (const auto& e : disc.volume().entries()) {
        if (e.path.compare(0, prefix.size(), prefix) != 0 || e.path.find("/.") != std::string::npos) continue;
        if (e.path.find('/', prefix.size()) == std::string::npos && prefix == "courses/") continue;
        Bytes data = disc.volume().read(e);
        if (!CourseFile::looks_like_course(data)) {
            // A course's slot table without a scenery model: leftover data sections, not a course.
            std::string slots;
            try {
                const CourseFile file = CourseFile::parse(data);
                for (const CourseSection& sec : file.sections())
                    slots += " " + std::to_string(sec.slot) + (sec.tag.empty() ? "" : ":" + sec.tag);
                if (ByteSpan ai = file.section(data, kSlotAiLines); !ai.empty()) {
                    size_t lines = 0;
                    for (const AiLine& l : AiLines::parse(ai).lines) lines += !l.points.empty();
                    slots += "; " + std::to_string(lines) + " AI lines";
                }
            } catch (const std::exception& ex) {
                slots += std::string(" (") + ex.what() + ")";
            }
            std::printf("%-32s not a course: slots%s\n", e.path.c_str(), slots.c_str());
            ++not_courses;
            continue;
        }
        ++files;
        try {
            Course c = load_course(data);
            size_t lines = 0;
            for (const AiLine& l : c.ai.lines) lines += !l.points.empty();
            ++ok;
            CourseModelOptions o;
            o.textures = has_opt(a, 1, "textures");
            o.sky = true, o.scenery2 = true, o.reflections = true;
            scene::Model m = build_course_model(data, o);
            size_t tris = 0, verts = 0;
            for (const scene::Mesh& mesh : m.meshes) tris += mesh.indices.size() / 3, verts += mesh.vertices.size();
            ++model_ok;
            // The road triangles per flag bit (bit 5: Gran Turismo Concept's leaves under the wheels).
            std::array<size_t, 8> bits{};
            for (const RoadSegment& s : c.road.segments)
                for (const RoadTriangle& t : s.triangles)
                    for (size_t b = 0; b < 8; ++b) bits[b] += (t.flags >> b) & 1;
            std::string flags;
            for (size_t b = 0; b < 8; ++b)
                if (bits[b] != 0) {
                    char buf[32];
                    std::snprintf(buf, sizeof buf, " 0x%02X:%zu", 1u << b, bits[b]);
                    flags += buf;
                }
            std::printf("%-32s len %7.1f seg %4zu rtri %6zu walls %zu cps %4zu grid %zu ai %zu | meshes %4zu verts %7zu "
                        "tris %7zu | flags%s\n",
                        e.path.c_str(), c.road.length, c.road.segments.size(), c.road.triangle_count(),
                        c.road.walls.size(), c.road.checkpoints.size(), c.road.grid.size(), lines, m.meshes.size(),
                        verts, tris, flags.empty() ? " none" : flags.c_str());
        } catch (const std::exception& ex) {
            errors[ex.what()]++;
            std::printf("%-32s ERROR %s\n", e.path.c_str(), ex.what());
        }
    }
    std::printf("\n%zu files: %zu course data ok, %zu models ok\n", files, ok, model_ok);
    for (auto& [k, n] : errors) std::printf("  %zu x %s\n", n, k.c_str());
    if (not_courses) std::printf("%zu not courses\n", not_courses);
    return 0;
}

int cmd_course_import(Disc& disc, const Args& a) {
    std::ifstream in(a[0], std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", a[0].c_str());
        return 1;
    }
    const Bytes glb((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string textures = (std::filesystem::path(a[1]).parent_path() / "textures").string();
    for (size_t i = 2; i < a.size(); ++i)
        if (a[i].rfind("textures=", 0) == 0) textures = a[i].substr(9);
    try {
        // The sections carried as they are, then each layer made again from its meshes and native data.
        std::array<Bytes, kSlotCount> sections;
        for (auto& [name, data] : glb_blobs(glb)) {
            if (name.rfind("slot ", 0) != 0) continue;
            const int slot = std::atoi(name.c_str() + 5);
            if (slot >= 0 && slot < int(kSlotCount)) sections[size_t(slot)] = std::move(data);
        }
        const std::vector<std::string> present = glb_layers(glb);
        std::vector<scene::Model> models(std::size(kCourseLayers));
        std::array<const scene::Model*, kSlotCount> sources{};
        for (size_t i = 0; i < std::size(kCourseLayers); ++i) {
            const CourseLayer& l = kCourseLayers[i];
            if (std::find(present.begin(), present.end(), l.name) == present.end()) continue;
            GlbNative native;
            gtm1::MovingParts moving;
            models[i] = load_glb_model(glb, l.name, texture_pack::Pack::kMaxSide, nullptr, &moving, nullptr, &native);
            sections[size_t(l.slot)] = gtm1::write_gtm1(native_source(models[i], native.recipes, native.layer, &moving));
            sources[size_t(l.slot)] = &models[i];
        }
        // Measured against the disc's own courses.
        Ps2Limits limits;
        for (const Volume::Entry& e : disc.volume().entries()) {
            if (e.path.rfind("courses/", 0) != 0) continue;
            const Bytes data = disc.volume().read(e);
            if (CourseFile::looks_like_course(data)) limits.add(data);
        }
        const Ps2Report report = check_ps2_limits(sections, limits, sources);
        for (const std::string& w : report.warnings)
            std::fprintf(stderr, "warning: %s (more than a PS2 may load; written as it is)\n", w.c_str());
        const Bytes course = write_course_file(sections);
        if (!save(a[1], course)) return 1;
        if (!report.pictures.empty()) std::filesystem::create_directories(textures);
        for (const Picture& p : report.pictures)
            if (!save(textures + "/" + texture_pack::key_name(p.key) + ".png", encode_png(p.width, p.height, p.rgba))) return 1;
        std::printf("%s: %zu bytes, %zu pictures in %s\n", a[1].c_str(), course.size(), report.pictures.size(), textures.c_str());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", a[0].c_str(), e.what());
        return 1;
    }
    return 0;
}

} // namespace

// --- The start grid's survey ----------------------------------------------

// The road about the start seen from above, unrolled along the main line, to lay a full field's grid out on
// (tools/full_grid/): <out>.png the ground's picture, <out>.bin per 0.1 m cell the road's material and walls, <out>.txt
// the line's points and the course's own grid. A row of cells is a distance (`ahead` m past the start line back to
// `behind` m before it), a column a place across (25 m either side, the left of the line first).
int cmd_grid_survey(Disc& disc, const Args& a) {
    constexpr float kCellM = 0.1f, kHalfW = 25;
    const float kAhead = float(int_opt(a, 2, "ahead", 60));
    const float behind = float(int_opt(a, 2, "behind", 480));
    Bytes data;
    if (FILE* f = std::fopen(a[0].c_str(), "rb")) {
        u8 buf[65536];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) data.insert(data.end(), buf, buf + n);
        std::fclose(f);
    } else {
        data = disc.volume().read(need(disc.volume(), a[0]));
    }
    Course c = load_course(data);
    const Road& road = c.road;
    if (road.grid.empty() || road.checkpoints.empty()) return 1;
    const AiLine* line = c.ai.lines.size() > 5 && c.ai.lines[5].points.size() > 3 ? &c.ai.lines[5] : nullptr;
    for (const AiLine& l : c.ai.lines)
        if (!line || (line != &c.ai.lines[5] && l.points.size() > line->points.size())) line = &l;
    if (!line || line->points.size() < 4) return 1;
    std::vector<Vec3> raw = line->sample(road, kCellM);
    // Even 0.1 m steps from the start line: checkpoint 0's middle.
    const Checkpoint* k0 = &road.checkpoints[0];
    for (const Checkpoint& k : road.checkpoints)
        if (k.distance < k0->distance) k0 = &k;
    const float sx = (k0->x0 + k0->x1) / 2, sz = (k0->z0 + k0->z1) / 2;
    std::vector<double> at(raw.size() + 1, 0);
    for (size_t i = 0; i < raw.size(); ++i) {
        const Vec3 &p = raw[i], &q = raw[(i + 1) % raw.size()];
        at[i + 1] = at[i] + std::hypot(q.x - p.x, q.z - p.z);
    }
    size_t i0 = 0;
    float best = 1e30f;
    for (size_t i = 0; i < raw.size(); ++i) {
        const float d = std::fabs((raw[i].x - sx) * k0->dir_x + (raw[i].z - sz) * k0->dir_z) + (std::hypot(raw[i].x - sx, raw[i].z - sz) > 40 ? 1e6f : 0);
        if (d < best) best = d, i0 = i;
    }
    const double lap = at.back();
    auto point = [&](double s) {
        double w = std::fmod(at[i0] + s, lap);
        if (w < 0) w += lap;
        size_t i = size_t(std::upper_bound(at.begin(), at.end(), w) - at.begin());
        i = i ? i - 1 : 0;
        if (i >= raw.size()) i = raw.size() - 1;
        const Vec3 &p = raw[i], &q = raw[(i + 1) % raw.size()];
        const float t = at[i + 1] > at[i] ? float((w - at[i]) / (at[i + 1] - at[i])) : 0;
        return Vec3{p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t};
    };
    const int rows = int((kAhead + behind) / kCellM), cols = int(2 * kHalfW / kCellM);
    struct Station { Vec3 p; float fx, fz; };
    std::vector<Station> st;
    for (int r = 0; r < rows; ++r) {
        const double s = kAhead - (r + 0.5) * kCellM;
        const Vec3 u = point(s - 3), v = point(s + 3);
        const float len = std::max(1e-3f, std::hypot(v.x - u.x, v.z - u.z));
        st.push_back({point(s), (v.x - u.x) / len, (v.z - u.z) / len});
    }
    // The world about them.
    float bx0 = 1e30f, bx1 = -1e30f, bz0 = 1e30f, bz1 = -1e30f;
    for (const Station& s : st) bx0 = std::min(bx0, s.p.x), bx1 = std::max(bx1, s.p.x), bz0 = std::min(bz0, s.p.z), bz1 = std::max(bz1, s.p.z);
    bx0 -= kHalfW + 2, bz0 -= kHalfW + 2, bx1 += kHalfW + 2, bz1 += kHalfW + 2;
    const int W = int((bx1 - bx0) / kCellM) + 1, H = int((bz1 - bz0) / kCellM) + 1;
    // The line's height near each 4 m of it: which of two roads over each other is the grid's.
    const int cw = W / 40 + 1, ch = H / 40 + 1;
    std::vector<float> near_y(size_t(cw) * ch, 1e9f), near_d(size_t(cw) * ch, 1e30f);
    for (int j = 0; j < ch; ++j)
        for (int i = 0; i < cw; ++i)
            for (size_t r = 0; r < st.size(); r += 20) {
                const float d = std::hypot(bx0 + (i * 4 + 2) - st[r].p.x, bz0 + (j * 4 + 2) - st[r].p.z);
                if (d < near_d[size_t(j) * cw + i]) near_d[size_t(j) * cw + i] = d, near_y[size_t(j) * cw + i] = st[r].p.y;
            }
    std::vector<float> ground(size_t(W) * H, 1e9f), off(size_t(W) * H, 1e30f), top(size_t(W) * H, -1e30f);
    std::vector<u8> mat(size_t(W) * H, 255), flag(size_t(W) * H, 0);
    std::vector<u32> color(size_t(W) * H, 0xFF000000u);
    auto fill = [&](const float* A, const float* B, const float* C, auto&& put) {
        const float ax = (A[0] - bx0) / kCellM, ay = (A[2] - bz0) / kCellM, bx = (B[0] - bx0) / kCellM, by = (B[2] - bz0) / kCellM,
                    cx = (C[0] - bx0) / kCellM, cy = (C[2] - bz0) / kCellM;
        const float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
        if (std::fabs(area) < 1e-6f) return;
        const int x0 = std::max(0, int(std::floor(std::min({ax, bx, cx})))), x1 = std::min(W - 1, int(std::ceil(std::max({ax, bx, cx}))));
        const int y0 = std::max(0, int(std::floor(std::min({ay, by, cy})))), y1 = std::min(H - 1, int(std::ceil(std::max({ay, by, cy}))));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float px = x + 0.5f, py = y + 0.5f;
                const float w0 = ((bx - px) * (cy - py) - (by - py) * (cx - px)) / area, w1 = ((cx - px) * (ay - py) - (cy - py) * (ax - px)) / area,
                            w2 = 1 - w0 - w1;
                if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
                put(size_t(y) * W + x, x, y, w0, w1, w2);
            }
    };
    for (const RoadSegment& s : road.segments) {
        if (s.bounds_max.x < bx0 || s.bounds_min.x > bx1 || s.bounds_max.z < bz0 || s.bounds_min.z > bz1) continue;
        for (const RoadTriangle& t : s.triangles) {
            const Vec3 &p = s.vertices[t.a], &q = s.vertices[t.b], &r = s.vertices[t.c];
            const float A[3] = {p.x, p.y, p.z}, B[3] = {q.x, q.y, q.z}, C[3] = {r.x, r.y, r.z};
            fill(A, B, C, [&](size_t i, int x, int y, float w0, float w1, float w2) {
                const float h = w0 * p.y + w1 * q.y + w2 * r.y, d = std::fabs(h - near_y[size_t(y / 40) * cw + x / 40]);
                if (d < off[i]) off[i] = d, ground[i] = h, mat[i] = u8(t.material), flag[i] = u8(t.flags);
            });
        }
    }
    CourseModelOptions opt;
    const scene::Model m = build_course_model(data, opt);
    for (const scene::Mesh& mesh : m.meshes)
        for (const scene::Primitive& p : mesh.primitives) {
            if (p.flags & (scene::kAlphaOnly | scene::kDepthOnly | scene::kAdditive | scene::kMultiplyDest)) continue;
            for (u32 i = p.first_index; i + 3 <= p.first_index + p.index_count; i += 3) {
                const scene::Vertex &A = mesh.vertices[mesh.indices[i]], &B = mesh.vertices[mesh.indices[i + 1]], &C = mesh.vertices[mesh.indices[i + 2]];
                if (std::max({A.pos[0], B.pos[0], C.pos[0]}) < bx0 || std::min({A.pos[0], B.pos[0], C.pos[0]}) > bx1 ||
                    std::max({A.pos[2], B.pos[2], C.pos[2]}) < bz0 || std::min({A.pos[2], B.pos[2], C.pos[2]}) > bz1) continue;
                fill(A.pos, B.pos, C.pos, [&](size_t k, int, int, float w0, float w1, float w2) {
                    if (mat[k] == 255) return;
                    const float h = w0 * A.pos[1] + w1 * B.pos[1] + w2 * C.pos[1];
                    if (std::fabs(h - ground[k]) > 0.4f || h < top[k] - 0.02f) return;
                    auto I = [&](auto&& g) { return w0 * g(A) + w1 * g(B) + w2 * g(C); };
                    auto ch8 = [&](int s) { return I([&](const scene::Vertex& v) { return float((v.color >> s) & 0xFF); }) / 128.f; };
                    bool discard;
                    const u32 col = shade(m, p.texture, I([](const scene::Vertex& v) { return v.uv[0]; }), I([](const scene::Vertex& v) { return v.uv[1]; }),
                                          std::min(ch8(0), 2.f), std::min(ch8(8), 2.f), std::min(ch8(16), 2.f), discard);
                    if (discard) return;
                    if (p.flags & scene::kAlphaBlend && color[k] != 0xFF000000u) { // (skid marks, paint: over what is there)
                        float al = std::clamp(ch8(24) * 0.5f, 0.f, 1.f);
                        if (p.texture >= 0) {
                            const scene::Texture& tx = m.textures[size_t(p.texture)];
                            const float u = I([](const scene::Vertex& v) { return v.uv[0]; }), v = I([](const scene::Vertex& q) { return q.uv[1]; });
                            if (tx.width && tx.height)
                                al *= float(tx.rgba[size_t(std::min(tx.height - 1, u32((v - std::floor(v)) * float(tx.height)))) * tx.width +
                                                    std::min(tx.width - 1, u32((u - std::floor(u)) * float(tx.width)))] >> 24) / 255.f;
                        }
                        u32 mix = 0xFF000000u;
                        for (int s = 0; s < 24; s += 8)
                            mix |= u32(float(col >> s & 0xFF) * al + float(color[k] >> s & 0xFF) * (1 - al)) << s;
                        color[k] = mix, top[k] = std::max(top[k], h);
                        return;
                    }
                    top[k] = h, color[k] = col;
                });
            }
        }
    // The walls (but the sensor edges), 0.2 m thick.
    std::vector<u8> wall(size_t(W) * H, 0);
    const std::vector<WallPoint>& wp = road.wall_points;
    size_t first = 0;
    for (size_t i = 0; i < wp.size(); ++i) {
        const s16 n = s16(wp[i].tag & 0xFFFF);
        if (n > 0) first = i;
        const size_t j = n < 0 ? first : i + 1;
        if (j >= wp.size() || (wp[i].tag >> 16 & 2)) continue;
        const Vec3 &p = wp[i].pos, &q = wp[j].pos;
        const float len = std::hypot(q.x - p.x, q.z - p.z);
        for (float d = 0; d <= len; d += kCellM / 2) {
            const float t = len > 0 ? d / len : 0;
            const int x = int((p.x + (q.x - p.x) * t - bx0) / kCellM), y = int((p.z + (q.z - p.z) * t - bz0) / kCellM);
            if (x < 1 || y < 1 || x >= W - 1 || y >= H - 1) continue;
            if (const float ny = near_y[size_t(y / 40) * cw + x / 40]; std::fabs(p.y + (q.y - p.y) * t - ny) > 12) continue;
            wall[size_t(y) * W + x] = wall[size_t(y) * W + x + 1] = wall[size_t(y + 1) * W + x] = 1;
        }
    }
    std::vector<u32> pic(size_t(rows) * cols);
    Bytes bin(size_t(rows) * cols * 2);
    for (int r = 0; r < rows; ++r)
        for (int k = 0; k < cols; ++k) {
            const float lat = kHalfW - (k + 0.5f) * kCellM; // (left of the line positive)
            const float x = st[size_t(r)].p.x + st[size_t(r)].fz * lat, z = st[size_t(r)].p.z - st[size_t(r)].fx * lat;
            const int i = int((x - bx0) / kCellM), j = int((z - bz0) / kCellM);
            const size_t o = size_t(r) * cols + k;
            pic[o] = 0xFF000000u, bin[o * 2] = 255, bin[o * 2 + 1] = 0;
            if (i < 0 || j < 0 || i >= W || j >= H) continue;
            const size_t w = size_t(j) * W + i;
            pic[o] = color[w], bin[o * 2] = mat[w], bin[o * 2 + 1] = u8((flag[w] & 0x7F) | wall[w] << 7);
        }
    if (!save(a[1] + ".png", encode_png(u32(cols), u32(rows), pic)) || !save(a[1] + ".bin", bin)) return 1;
    std::string txt = "rows " + std::to_string(rows) + " cols " + std::to_string(cols) + " lap " + std::to_string(road.length) + " ahead " + std::to_string(kAhead) + "\n";
    char b[160];
    for (const GridSlot& g : road.grid) std::snprintf(b, sizeof b, "slot %.4f %.4f %.4f %.6f\n", g.pos.x, g.pos.y, g.pos.z, g.yaw), txt += b;
    for (const Station& s : st) std::snprintf(b, sizeof b, "p %.4f %.4f %.4f %.6f %.6f\n", s.p.x, s.p.y, s.p.z, s.fx, s.fz), txt += b;
    return save(a[1] + ".txt", ByteSpan(reinterpret_cast<const u8*>(txt.data()), txt.size())) ? 0 : 1;
}

GT3TOOL_COMMAND(course_info, "course-info", "<vol-path>", "course sections, road and AI line stats", 1,
                cmd_course_info);
GT3TOOL_COMMAND(course_obj, "course-obj", "<vol-path> <outdir> [road] [lines] [sky] [scenery2] [glb]",
                "export a course as OBJ+MTL+PNG (glb: and the whole course as binary glTF, its road reflection's settings as INI)", 2, cmd_course_obj);
GT3TOOL_COMMAND(course_shot, "course-shot", "<vol-path> <out.png> [top|persp] [road] [lines] [size=N]",
                "software-render a course preview", 2, cmd_course_shot);
GT3TOOL_COMMAND(course_import, "course-import", "<course.glb> <out> [textures=<dir>]",
                "a course .glb (course-obj glb) back to a course file, its larger pictures to textures/", 2,
                cmd_course_import);
GT3TOOL_COMMAND(grid_survey, "grid-survey", "<vol-path | file> <out> [ahead=M] [behind=M]",
                "the road about the start from above, to lay out a full grid", 2, cmd_grid_survey);
GT3TOOL_COMMAND(course_survey, "course-survey", "[prefix] [textures]", "decode every course file", 0,
                cmd_course_survey);

} // namespace gt3r::tool
