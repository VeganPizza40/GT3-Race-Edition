// gt3tool gt4-dump: a Gran Turismo 4 course read from the player's own GT4 disc (src/gt4r, from GT4 Revisited), written
// out for the course converter: the scenery as a course .glb (scenery, backdrop and sky layers) and the road, walls,
// checkpoints, start grid and computer drivers' lines as JSON. Nothing of it is kept with the game: it is made from the
// disc on the player's machine.

#include "tool.h"

#include "base/file.h"
#include "formats/model/gltf_export.h"
#include "formats/model/gtm1.h"
#include "gt4/course_import.h"
#include "gt4/gt4_courses.h"
#include "gt4r/disc/disc.h"
#include "gt4r/formats/course/ai_line.h"
#include "gt4r/formats/course/course_file.h"
#include "gt4r/formats/course/runway.h"

#include <cstdio>
#include <string>

namespace gt3r::tool {
namespace {

std::string num(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.5f", v);
    return b;
}
std::string vec(const gt4r::course::Vec3& p) { return "[" + num(p.x) + "," + num(p.y) + "," + num(p.z) + "]"; }

int gt4_dump(Disc&, const Args& a) {
    const std::string& iso = a[0];
    const std::string& out = a[2];
    // (a disc of "-": `course` is a mod's course file, <file>.ad beside it)
    std::string course = a[1];
    std::optional<Bytes> crs, drivers;
    if (iso == "-") {
        crs = read_host_file(course), drivers = read_host_file(course + ".ad");
        course = course.substr(course.find_last_of('/') + 1);
    } else {
        std::unique_ptr<gt4r::Disc> disc = gt4r::Disc::open(iso);
        std::printf("GT4 disc: %s %s (%s)\n", disc->info().serial.c_str(), disc->info().version.c_str(), disc->info().description.c_str());
        Volume& vol = disc->volume();
        if (const Volume::Entry* e = vol.find("crs/" + course)) crs = vol.read(*e);
        if (const Volume::Entry* e = vol.find("crs/" + course + ".ad")) drivers = vol.read(*e);
    }
    if (!crs) {
        std::printf("no course %s\n", course.c_str());
        return 1;
    }
    const Bytes& data = *crs;
    namespace gc = gt4r::course;
    const gc::CourseFile file = gc::CourseFile::parse(data);

    // The scenery: the race view's (and what is drawn after the cars), the backdrop, the sky.
    auto layer = [&](bool world, bool far, bool sky, const char* name) {
        gc::ModelOptions o;
        o.world = o.after = world;
        o.far = far;
        o.sky = sky;
        return gc::build_course_model(data, o, name);
    };
    const scene::Model scenery = layer(true, false, false, "scenery");
    const scene::Model backdrop = layer(false, true, false, "backdrop");
    const scene::Model sky = layer(false, false, true, "sky");
    std::vector<GlbLayer> layers;
    layers.push_back({&scenery, "scenery"});
    if (!backdrop.meshes.empty()) layers.push_back({&backdrop, "backdrop"});
    if (!sky.meshes.empty()) layers.push_back({&sky, "sky"});
    GlbExportOptions eo;
    eo.passes = true;
    const Bytes glb = export_glb_layers(layers, eo);
    if (!save(out + "/" + course + ".glb", glb)) return 1;
    std::printf("scenery: %zu meshes, backdrop %zu, sky %zu; %zu bytes of glb\n", scenery.meshes.size(), backdrop.meshes.size(),
                sky.meshes.size(), glb.size());

    // The road.
    const gc::Runway r = gc::Runway::parse(file.section(data, gc::kSlotRunway));
    std::string j = "{\n\"course\":\"" + course + "\",\n\"lap\":" + num(r.length) + ",\n\"start_v\":" + num(r.start_v) + ",\n";
    j += "\"V\":[";
    for (size_t i = 0; i < r.vertices.size(); ++i) j += (i ? "," : "") + vec(r.vertices[i].pos);
    j += "],\n\"T\":[";
    for (size_t i = 0; i < r.triangles.size(); ++i) {
        const auto& t = r.triangles[i];
        j += std::string(i ? "," : "") + "[" + std::to_string(t.v[0]) + "," + std::to_string(t.v[1]) + "," + std::to_string(t.v[2]) + "," +
             std::to_string(t.bits) + "," + std::to_string(t.kind) + "]";
    }
    j += "],\n\"walls\":[";
    for (size_t i = 0; i < r.wall_vertices.size(); ++i) {
        const auto& w = r.wall_vertices[i];
        j += std::string(i ? "," : "") + "[" + num(w.pos.x) + "," + num(w.pos.y) + "," + num(w.pos.z) + "," + std::to_string(w.tag) + "]";
    }
    j += "],\n\"checkpoints\":[";
    for (size_t i = 0; i < r.checkpoints.size(); ++i) {
        const auto& c = r.checkpoints[i];
        j += std::string(i ? "," : "") + "[" + vec(c.left) + "," + vec(c.middle) + "," + vec(c.right) + "," + num(c.v) + "]";
    }
    j += "],\n\"grid\":[";
    for (size_t i = 0; i < r.grid.size(); ++i) j += std::string(i ? "," : "") + "[" + vec(r.grid[i].pos) + "," + num(r.grid[i].heading) + "]";
    j += "],\n\"pits\":[";
    for (size_t i = 0; i < r.pit_stops.size(); ++i)
        j += std::string(i ? "," : "") + "[" + vec(r.pit_stops[i].pos) + "," + num(r.pit_stops[i].heading) + "]";
    j += "],\n";

    // The computer drivers: crs/<course>.ad.
    j += "\"lines\":{";
    if (drivers) {
        const gc::AiData ai = gc::AiData::parse(*drivers);
        bool first = true;
        for (int n = 0; n < gc::AiData::kLines; ++n) {
            if (ai.lines[size_t(n)].empty()) continue;
            j += std::string(first ? "" : ",") + "\n\"" + std::to_string(n) + "\":[";
            first = false;
            for (size_t k = 0; k < ai.lines[size_t(n)].size(); ++k) {
                const gc::AiLinePoint& p = ai.lines[size_t(n)][k];
                j += std::string(k ? "," : "") + "[" + std::to_string(p.kind) + "," + num(p.x) + "," + num(p.y) + "," + num(p.radius) + "," +
                     num(p.heading) + "," + std::to_string(p.speed_adjust) + "," + std::to_string(p.brake_adjust) + "," +
                     std::to_string(p.segment) + "]";
            }
            j += "]";
        }
        j += "},\n\"sets\":[";
        for (int s = 0; s < gc::AiData::kClasses; ++s) {
            j += std::string(s ? "," : "") + "[";
            if (ai.sets[size_t(s)])
                for (size_t k = 0; k < ai.sets[size_t(s)]->size(); ++k) j += std::string(k ? "," : "") + std::to_string((*ai.sets[size_t(s)])[k]);
            j += "]";
        }
        j += "]\n}\n";
        std::printf("drivers: crs/%s.ad\n", course.c_str());
    } else {
        j += "},\n\"sets\":[]\n}\n";
        std::printf("no crs/%s.ad\n", course.c_str());
    }
    if (!save(out + "/" + course + ".json", ByteSpan(reinterpret_cast<const u8*>(j.data()), j.size()))) return 1;
    std::printf("road: %zu vertices, %zu triangles, %zu wall points, %zu checkpoints, %zu grid places, lap %.1f m\n", r.vertices.size(),
                r.triangles.size(), r.wall_vertices.size(), r.checkpoints.size(), r.grid.size(), double(r.length));
    return 0;
}

// gt4-course: the GT3 course file made from a GT4 course (gt4/course_import.h), its donor a course of the GT3 disc.
int gt4_course(Disc& gt3, const Args& a) {
    // (a GT4 disc of "-": the course is a file, with its drivers' file <file>.ad beside it, as a GT4 Revisited mod has it)
    const bool loose = a[0] == "-";
    std::unique_ptr<gt4r::Disc> disc = loose ? nullptr : gt4r::Disc::open(a[0]);
    const std::string donor_path = a.size() > 3 ? a[3] : "courses/US/trialmt";
    const Bytes donor = gt3.volume().read(need(gt3.volume(), donor_path));
    gt3r::gt4::ImportOptions opt;
    for (size_t i = 4; i < a.size(); ++i) {
        if (a[i] == "noscenery") opt.scenery = false;
        else if (a[i].rfind("stamp=", 0) == 0) opt.stamp = a[i].substr(6) + "\n";
        else if (a[i].rfind("id=", 0) == 0) opt.course_id = u32(std::stoul(a[i].substr(3), nullptr, 0));
    }
    gt3r::gt4::ImportStats st;
    Bytes f;
    if (loose) {
        const std::optional<Bytes> crs = read_host_file(a[1]), ad = read_host_file(a[1] + ".ad");
        if (!crs || !ad) return std::printf("no %s and %s.ad\n", a[1].c_str(), a[1].c_str()), 1;
        f = gt3r::gt4::import_course_files(*crs, *ad, "", donor, opt, &st);
    } else {
        f = gt3r::gt4::import_course(disc->volume(), a[1], donor, opt, &st);
    }
    if (!save(a[2], f)) return 1;
    std::printf("%s: %zu bytes; lap %.1f m, %zu triangles (%zu holes filled), %zu segments, %zu wall points (%zu loops dropped), "
                "%zu checkpoints (%zu crossed by the main line), %zu line points (%zu off the road), %zu stop-line points, scenery %zu meshes in %zu bytes, %zu color animation sets, %zu animated models\n",
                a[2].c_str(), f.size(), double(st.lap), st.triangles, st.holes_filled, st.segments, st.walls, st.wall_loops_dropped,
                st.checkpoints, st.gates_crossed, st.line_points, st.line_points_off_road, st.pit_points, st.scenery_meshes, st.glb_bytes, st.color_sets, st.animated_models);
    return 0;
}

// gt4-anim: what the course converter makes of a GT4 course's animated models (race/animated_bake.h).
int gt4_anim(Disc&, const Args& a) {
    std::unique_ptr<gt4r::Disc> disc = gt4r::Disc::open(a[0]);
    const Volume::Entry* crs = disc->volume().find("crs/" + a[1]);
    if (!crs) return std::printf("no crs/%s on the disc\n", a[1].c_str()), 1;
    const Bytes data = disc->volume().read(*crs);
    namespace gc = gt4r::course;
    for (int part = 0; part < 3; ++part) {
        gc::ModelOptions o;
        o.world = o.after = part == 0;
        o.far = part == 1;
        o.sky = part == 2;
        o.textures = false;
        gtm1::MovingParts parts;
        std::string report;
        std::vector<scene::Texture> textures;
        o.animated = &parts, o.animated_report = &report, o.animated_textures = &textures;
        const scene::Model m = gc::build_course_model(data, o, "x");
        std::printf("== %s: %zu moving models, %zu animators\n%s", part == 0 ? "scenery" : part == 1 ? "backdrop" : "sky",
                    parts.nodes.size(), parts.animators.size(), report.c_str());
    }
    return 0;
}

// gt4-ls: the GT4 disc's files whose path contains `text`.
int gt4_ls(Disc&, const Args& a) {
    std::unique_ptr<gt4r::Disc> disc = gt4r::Disc::open(a[0]);
    for (const auto& e : disc->volume().entries())
        if (a.size() < 2 || e.path.find(a[1]) != std::string::npos) std::printf("%10llu  %s\n", (unsigned long long)e.size, e.path.c_str());
    return 0;
}

// gt4-pic: a GT4 disc picture (Tex1 .img) as PNG.
int gt4_pic(Disc&, const Args& a) {
    std::unique_ptr<gt4r::Disc> disc = gt4r::Disc::open(a[0]);
    const Bytes png = gt3r::gt4::picture_png(disc->volume(), a[1]);
    if (png.empty()) return std::printf("no picture %s\n", a[1].c_str()), 1;
    return save(a[2], png) ? 0 : 1;
}

// gt4-file: a file of the GT4 disc's volume as it is.
int gt4_file(Disc&, const Args& a) {
    std::unique_ptr<gt4r::Disc> disc = gt4r::Disc::open(a[0]);
    const Volume::Entry* e = disc->volume().find(a[1]);
    if (!e) return std::printf("no file %s\n", a[1].c_str()), 1;
    return save(a[2], disc->volume().read(*e)) ? 0 : 1;
}

// gt4-lines: the drivers' lines as the converter makes them (with a line editor's changes), as JSON: each point
// [kind, x, y, radius, heading, speed, brake] in GT4's line frame.
int gt4_lines(Disc&, const Args& a) {
    std::unique_ptr<gt4r::Disc> disc = gt4r::Disc::open(a[0]);
    std::string edits;
    if (a.size() > 2)
        if (const std::optional<Bytes> f = read_host_file(a[2])) edits.assign(f->begin(), f->end());
    const gt3r::gt4::CourseLines cl = gt3r::gt4::course_lines(disc->volume(), a[1], edits);
    auto out = [](const char* name, const std::vector<gt3r::gt4::LinePoint>& L, bool last) {
        std::printf("\"%s\":[", name);
        for (size_t i = 0; i < L.size(); ++i)
            std::printf("%s[%d,%.4f,%.4f,%.4f,%.6f,%d,%d]", i ? "," : "", L[i].kind, L[i].x, L[i].y, L[i].r, L[i].h, L[i].speed, L[i].brake);
        std::printf("]%s", last ? "" : ",");
    };
    std::printf("{");
    out("main", cl.main, false), out("pass1", cl.pass1, false), out("pass2", cl.pass2, true);
    std::printf("}\n");
    return 0;
}

} // namespace

GT3TOOL_COMMAND(gt4_lines, "gt4-lines", "<gt4 disc> <course> [edits.json]",
                "a Gran Turismo 4 course's drivers' lines as the converter makes them, as JSON", 2, gt4_lines);

GT3TOOL_COMMAND(gt4_file, "gt4-file", "<gt4 disc> <vol path> <out>", "a file of the Gran Turismo 4 disc's volume", 3, gt4_file);

GT3TOOL_COMMAND(gt4_pic, "gt4-pic", "<gt4 disc> <vol path> <out.png>", "a Gran Turismo 4 disc picture as PNG", 3, gt4_pic);

GT3TOOL_COMMAND(gt4_anim, "gt4-anim", "<gt4 disc> <course>", "a Gran Turismo 4 course's animated models as the converter plays them", 2, gt4_anim);

GT3TOOL_COMMAND(gt4_ls, "gt4-ls", "<gt4 disc> [text]", "list the Gran Turismo 4 disc's files (whose path contains text)", 1, gt4_ls);

GT3TOOL_COMMAND(gt4_course, "gt4-course", "<gt4 disc> <course> <out> [donor vol-path] [noscenery] [stamp=..] [id=..]",
                "a GT3 course file made from a Gran Turismo 4 course on its disc", 3, gt4_course);

GT3TOOL_COMMAND(gt4_dump, "gt4-dump", "<gt4 disc> <course> <outdir>",
                "a Gran Turismo 4 course from its disc: scenery .glb and road / drivers JSON for the converter", 3, gt4_dump);

} // namespace gt3r::tool
