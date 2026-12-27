// day-check: a Track Day with a driver on the player's controls, without the renderer: the car is the player's after the
// box and after a start on the track, the pit lane takes it in and serves it, and it goes out again.
//
//   day-check <course> <car> [file=<course file>] [others=N] [kmh=K] [look=M] [gain=G] [mods=<dir>]

#include "tool.h"

#include "disc/core_image.h"
#include "game/data/car_database.h"
#include "formats/course/ai_lines.h"
#include "formats/course/course_file.h"
#include "race/backend.h"
#include "race/exact_field.h"
#include "sim/exact/program_data.h"
#include "sim/exact/race.h"
#include "sim/exact/tick.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>

namespace gt3r::tool {

namespace {

namespace ex = gt3r::sim::exact;

// A line of the course, about a metre a point: 6 the racing line, 3 the pit lane's (rough away from the pits).
std::vector<std::array<double, 2>> line_path(const ex::AiCourse& k, int line) {
    std::vector<std::array<double, 2>> out;
    const auto& p = k.lines[size_t(line)];
    const int n = int(p.size());
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        const double d = std::hypot((p[size_t(j)].x - p[size_t(i)].x).host(), (p[size_t(j)].y - p[size_t(i)].y).host());
        const int m = std::max(1, int(d));
        for (int q = 0; q < m; ++q) {
            ex::F x, y;
            k.piece_point(line, i, j, ex::F(float(q) / float(m)), x, y);
            out.push_back({x.host(), y.host()});
        }
    }
    return out;
}

// The other cars within 8 m of the player's: index/driver kind/speed.
std::string near_cars(const ex::ExactRace& r) {
    std::string out;
    const auto& cs = r.cars();
    for (size_t i = 1; i < cs.size(); ++i)
        if (std::hypot((cs[i].pos.x - cs[0].pos.x).host(), (cs[i].pos.y - cs[0].pos.y).host()) < 8)
            out += std::to_string(i) + "/" + std::to_string(int(cs[i].driver_kind)) + "/" + std::to_string(int(cs[i].speed.host() * 3.6f)) + " ";
    return out;
}

int day_check(Disc& disc, const Args& a) {
    std::map<std::string, std::string> opt;
    for (size_t i = 2; i < a.size(); ++i)
        if (const size_t eq = a[i].find('='); eq != std::string::npos) opt[a[i].substr(0, eq)] = a[i].substr(eq + 1);
    const int others = opt.count("others") ? std::stoi(opt["others"]) : 5;
    const double top = opt.count("kmh") ? std::stod(opt["kmh"]) : 110;
    const double near_m = opt.count("look") ? std::stod(opt["look"]) : 8; // (how far ahead the driver aims at a standstill)
    const double gain = opt.count("gain") ? std::stod(opt["gain"]) : 2.5;
    Vfs vfs(&disc.volume());
    if (opt.count("mods")) vfs.scan_mods(opt["mods"], nullptr);
    data::CarDatabase db;
    std::optional<Bytes> core = disc.volume().read_program();
    if (!db.load(vfs) || !core) return 1;
    auto data = std::make_shared<const ex::ProgramData>(ex::ProgramData::load(CoreImage::decode(*core)));
    std::optional<Bytes> file;
    if (opt.count("file")) {
        std::ifstream f(opt["file"], std::ios::binary);
        if (f) file = Bytes(std::istreambuf_iterator<char>(f), {});
    } else file = vfs.read(course_file_path(vfs, a[0]));
    if (!file) {
        std::fprintf(stderr, "no course %s\n", a[0].c_str());
        return 1;
    }
    auto track = race::make_track(vfs, *file, a[0]);
    bool good = true;
    const ByteSpan lines = course::CourseFile::parse(*file).section(*file, course::kSlotAiLines);
    const bool pits = !lines.empty() && course::AiLines::parse(lines).has_pit_box(); // (the setup page's look)
    for (int on_track = pits ? 0 : 1; on_track < 2; ++on_track) {
        race::FieldConfig cfg;
        cfg.event = "ANST0001";
        for (int k = 0; k < others; ++k) cfg.opponents.push_back(a[1]);
        cfg.max_opponents = others;
        cfg.made_grid = cfg.no_rubber_band = true;
        race::ExactFieldOptions o;
        o.data = data, o.course_file = std::make_shared<const Bytes>(*file), o.course = a[0];
        o.kind = ex::Conductor::FreePractice;
        o.player.car = {a[1]};
        o.track_day = true, o.day_on_track = on_track != 0, o.day_traffic = true;
        cfg.exact = o;
        std::string err;
        auto field = race::RaceField::create(*track, db, cfg, &err);
        const ex::ExactRace* r = field ? race::exact_race_of(*field) : nullptr;
        if (!r) {
            std::printf("%-26s no race: %s\n", a[0].c_str(), err.c_str());
            return 1;
        }
        const bool box = r->has_pit_box();
        if (!on_track && !box) continue;
        const ex::AiCourse& k = r->course().ai;
        const auto lane = box ? line_path(k, 3) : std::vector<std::array<double, 2>>(), lap_line = box ? line_path(k, 6) : lane;
        const double lap = k.lap_length.host();
        bool in_lane = true;
        double box_x = 0, box_y = 0;
        int back = 0;
        int at = -1, was = r->cars()[0].driver_kind, stage = 0, stuck = 0;
        std::string story;
        bool ok = false, held = false;
        const int limit = box ? 60 * 60 * 15 : 60 * 20;
        for (int step = 0; step < limit; ++step) {
            const ex::Car& c = r->cars()[0];
            sim::ControlInputs in;
            in.controller_kind = 2;
            if (box) {
                const double px = c.pos.x.host(), py = c.pos.y.host(), v = c.speed.host();
                // the pit lane's line from 60 m before the stop line to its end, the racing line round the rest
                const double from_in = std::fmod(c.f3e4.host() - (k.lines[4].front().dist.host() - 60) + 3 * lap, lap);
                const double length = k.lines[4].back().dist.host() - k.lines[4].front().dist.host() + 60;
                if (const bool now = c.driver_kind != 0 || from_in < length; now != in_lane) in_lane = now, at = -1;
                const auto& path = in_lane ? lane : lap_line;
                const int n = int(path.size());
                double best = 1e18;
                const int from = at < 0 ? 0 : at - 20, to = at < 0 ? n : at + 60;
                int near = at;
                for (int q = from; q < to; ++q) {
                    const auto& p = path[size_t(((q % n) + n) % n)];
                    if (const double d = std::hypot(p[0] - px, p[1] - py); d < best) best = d, near = ((q % n) + n) % n;
                }
                at = best > 60 ? -1 : near;
                auto angle_to = [&](double ahead) {
                    const auto& p = path[size_t((near + int(ahead)) % n)];
                    const double dx = p[0] - px, dy = p[1] - py, fx = c.fwd.x.host(), fy = c.fwd.y.host();
                    return std::atan2(fx * dy - fy * dx, fx * dx + fy * dy);
                };
                double steer = angle_to(near_m + 0.45 * v);
                if (!in_lane) { // (the game's own aim on the racing line)
                    ex::F gx, gy;
                    ex::ai_target(c, k, c.ai.line ? c.ai.line : 6, c.ai.next, ex::F(float(near_m + 0.45 * v)), gx, gy);
                    const double dx = gx.host(), dy = gy.host(), fx = c.fwd.x.host(), fy = c.fwd.y.host();
                    steer = std::atan2(fx * dy - fy * dx, fx * dx + fy * dy);
                }
                const double far = std::fabs(angle_to(12 + 1.8 * v));
                const double want = std::clamp(top - 170 * std::max(std::fabs(steer), far), 28.0, top);
                in.steer = -float(std::clamp(steer * gain, -1.0, 1.0));
                if (v * 3.6 < want) in.throttle = 0.7f;
                else if (v * 3.6 > want + 6) in.brake = 0.6f;
            }
            field->player().step(in, 1.0 / 60.0);
            const ex::Car& d = r->cars()[0];
            if (opt.count("trace") && !on_track && (opt["trace"] == "all" || was == 2 || was == 3 || d.driver_kind == 3) && step % 6 == 0)
                std::printf("  t %.1f kind %d s %.2f kmh %.1f hold %d box %.2f bits %02x at %.1f,%.1f hit %d near %s\n", step / 60.0, int(d.driver_kind), d.f3e4.host(),
                            d.speed.host() * 3.6, int(d.hold), r->course().ai.lines[4][size_t(std::max(0, int(d.pit_box)))].dist.host(), unsigned(d.x535), d.pos.x.host(), d.pos.y.host(), int(d.feedback), near_cars(*r).c_str());
            if (d.driver_kind != was) {
                char b[64];
                std::snprintf(b, sizeof b, " %d>%d@%.0fs", was, int(d.driver_kind), step / 60.0);
                story += b;
                was = d.driver_kind;
            }
            stuck = d.speed.host() < 1 && was == 0 ? stuck + 1 : 0;
            if (stuck == 60 * 15) {
                char b[96];
                std::snprintf(b, sizeof b, " STUCK at %.0f,%.0f s %.0f", d.pos.x.host(), d.pos.y.host(), d.f3e4.host());
                story += b;
                break;
            }
            if (stage == 0 && was == 0) stage = 1; // the player's
            if (on_track && stage == 1 && (!box || step > 60 * 10)) { ok = true; break; }
            if (stage == 1 && was == 3) stage = 2;
            if (stage == 2 && d.hold != 0 && d.hold < 240) held = true;
            if (stage == 2 && was == 0 && held) { // out again by the lane; then the pause menu's way back in
                stage = 3;
                race::exact_to_pit_box(*field);
                was = r->cars()[0].driver_kind, story += " | back in the box", at = -1, box_x = r->cars()[0].pos.x.host(), box_y = r->cars()[0].pos.y.host(), back = step;
                continue;
            }
            if (stage == 3 && step == back + 60) // a second on: still in its box
                if (const double off = std::hypot(d.pos.x.host() - box_x, d.pos.y.host() - box_y); off > 0.5) {
                    story += " MOVED " + std::to_string(off) + " m";
                    break;
                }
            if (stage == 3 && was == 0) { ok = true; break; }
        }
        good = good && ok;
        std::printf("%-26s %-8s %s%s\n", a[0].c_str(), !box ? "no pits" : on_track ? "on track" : "box", ok ? "ok  " : "FAIL", story.c_str());
    }
    return good ? 0 : 1;
}

} // namespace

GT3TOOL_COMMAND(day_check, "day-check", "<course> <car> [file=course] [others=N] [kmh=K] [look=M] [gain=G] [mods=dir]",
                "a Track Day on the player's controls: out of the pits, in, served and out again", 2, day_check);

} // namespace gt3r::tool
