// The Pace AI (sim/exact/pace_ai.h): a field of CPU cars it drives on a GT3 course practises, starts and laps, faster than
// GT3's driver, without walls or pile-ups; and its replay record keeps each car's pace.

#include <cstdlib>
#include "test_framework.h"

#include "disc/core_image.h"
#include "disc/volume.h"
#include "game/data/car_database.h"
#include "race/backend.h"
#include "race/exact_field.h"
#include "sim/exact/pace_ai.h"
#include "sim/exact/race.h"
#include "sim/exact/race_record.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

using namespace gt3r;
namespace ex = gt3r::sim::exact;

namespace {

struct Run {
    double best = 0; // the fastest lap of any car (s)
    int walls = 0, laps = 0;
    bool pace = false;
    double plan = 0; // (the first Pace AI car's plan for a lap, s)
    int tried = 0;   // (the path points it takes faster since pace_rev 6)
};

Run race_laguna(bool pace) {
    Run out;
    Disc* disc = test::test_disc();
    static data::CarDatabase db;
    static bool loaded = disc && db.load(disc->volume());
    if (!loaded) return out;
    std::optional<Bytes> core = disc->volume().read_program();
    auto data = std::make_shared<const ex::ProgramData>(ex::ProgramData::load(CoreImage::decode(*core)));
    const Bytes file = disc->volume().read(*disc->volume().find("courses/US/laguna"));
    Vfs vfs(&disc->volume());
    auto track = race::make_track(vfs, file, "laguna");
    race::FieldConfig cfg;
    cfg.event = "ANST0001";
    cfg.opponents = {"castrol_nsx_00", "castrol_nsx_00", "castrol_nsx_00"};
    cfg.max_opponents = 3;
    cfg.made_grid = true;
    cfg.no_rubber_band = true;
    cfg.pace_ai = pace;
    cfg.opponent_levels = {3, 3, 3};
    race::ExactFieldOptions o;
    o.data = data;
    o.course_file = std::make_shared<const Bytes>(file);
    o.course = "laguna";
    o.config = 3;
    o.laps = 2;
    o.player.car = {"castrol_nsx_00"};
    cfg.exact = o;
    std::string err;
    auto field = race::RaceField::create(*track, db, cfg, &err);
    CHECK(field != nullptr);
    if (!field) return out;
    const ex::ExactRace* r = race::exact_race_of(*field);
    out.pace = r->pace() != nullptr;
    if (out.pace && r->pace()->cars[1]) {
        const ex::PaceProfile& p = *r->pace()->cars[1];
        for (size_t i = 0; i < p.v.size(); ++i) out.plan += double(r->pace()->path.p[i].len.host()) / double(p.v[i].host());
        for (const ex::F& x : p.ease) out.tried += x.host() > 0;
    }
    std::vector<s16> lap(4, -1);
    std::vector<u32> start(4, 0);
    u32 last_hit[4] = {};
    for (u32 step = 0; step < 60 * 60 * 6; ++step) {
        field->player().step(sim::ControlInputs{}, 1.0 / 60.0);
        bool all = true;
        for (int i = 0; i < 4; ++i) {
            const ex::Car& c = r->cars()[size_t(i)];
            if (c.feedback != 0 && c.hit_kind == 0 && step - last_hit[i] > 30) out.walls++, last_hit[i] = step;
            if (c.feedback != 0) last_hit[i] = step;
            if (lap[size_t(i)] < 0) lap[size_t(i)] = c.laps;
            if (c.laps != lap[size_t(i)]) {
                if (lap[size_t(i)] >= 1) {
                    const double t = (step - start[size_t(i)]) / 60.0;
                    out.best = out.best == 0 ? t : std::min(out.best, t), out.laps++;
                }
                lap[size_t(i)] = c.laps, start[size_t(i)] = step;
            }
            all = all && c.finished;
        }
        if (all) break;
    }
    return out;
}

// The rules new races drive by (null: the current ones).
void set_rules(const char* rev) {
#ifdef _WIN32
    _putenv_s("GT3R_PACE_REV", rev ? rev : "");
#else
    if (rev) ::setenv("GT3R_PACE_REV", rev, 1);
    else ::unsetenv("GT3R_PACE_REV");
#endif
}

} // namespace

TEST(pace_ai_laguna_field) {
    if (!test::test_disc()) SKIP("needs GT3R_DISC");
    const Run gt3 = race_laguna(false), pace = race_laguna(true);
    std::printf("  Laguna, 4 GT500 cars: GT3's driver best %.2f s, the Pace AI's %.2f s (%d walls, %d laps)\n", gt3.best,
                pace.best, pace.walls, pace.laps);
    CHECK(!gt3.pace && pace.pace);
    CHECK(pace.laps >= 4);
    CHECK(pace.best > 0 && pace.best < gt3.best);
    CHECK(pace.walls <= 1);
}

// Since pace_rev 6 practice tries a course's corners faster (pace_corners.inc) and keeps those that pay; a race recorded before
// is driven on the plan it was.
TEST(pace_ai_tries_corners) {
    if (!test::test_disc()) SKIP("needs GT3R_DISC");
    set_rules("5");
    const Run before = race_laguna(true);
    set_rules(nullptr);
    const Run now = race_laguna(true);
    std::printf("  Laguna, a GT500 car's plan: %.2f s, with its corners tried %.2f s (%d points)\n", before.plan, now.plan, now.tried);
    CHECK(before.pace && now.pace);
    CHECK(before.tried == 0 && now.tried > 10);
    CHECK(now.plan > 0 && now.plan < before.plan - 0.1);
}

// A nudge moves the line sideways by its curve at its place, and nothing elsewhere.
TEST(pace_ai_nudge_moves_line) {
    using F = decltype(ex::AiPoint::x);
    ex::AiCourse k; // a circle of radius 200 m, driven to the left
    const int n = 180;
    const double len = 2 * 3.14159265358979 * 200;
    k.lap_length = F(float(len));
    k.table = true;
    k.fallback[6] = {6, -1, -1, -1, -1, -1};
    for (std::vector<ex::AiPoint>& line : k.lines)
        for (int i = 0; i < n; ++i) {
            const double a = i * 2 * 3.14159265358979 / n;
            ex::AiPoint q{};
            q.x = F(float(200 * std::cos(a))), q.y = F(float(200 * std::sin(a)));
            q.dist = F(float(len * i / n));
            line.push_back(q);
        }
    const ex::PacePath a = ex::pace_path(k, {}, F(2.3f));
    const ex::PacePath b = ex::pace_path(k, {}, F(2.3f), nullptr, F(1.1f), 1, {{400.0f, 28.0f, {1.5f}}});
    CHECK(a.ok());
    CHECK(a.p.size() == b.p.size());
    double most = 0, far = 0;
    for (size_t i = 0; i < a.p.size(); ++i) {
        const double in = std::hypot(a.p[i].x.host(), a.p[i].y.host()) - std::hypot(b.p[i].x.host(), b.p[i].y.host());
        most = std::max(most, in);
        if (i < 165 || i > 235) far = std::max(far, std::abs(in));
    }
    CHECK(most > 0.9 && most < 1.05); // (two thirds of the knot's weight, to the left: inside)
    CHECK(far < 1e-3);
}

// A course file that says so (slot 47, pace_line=given; the converted GT4 Revisited mods) is driven on its own line, with no
// more room beside it than a track is wide; the same file without it on the line solved over its road.
TEST(pace_ai_given_line) {
    using F = decltype(ex::AiPoint::x);
    Disc* disc = test::test_disc();
    if (!disc) SKIP("needs GT3R_DISC");
    std::optional<Bytes> core = disc->volume().read_program();
    const ex::ProgramData data = ex::ProgramData::load(CoreImage::decode(*core));
    Bytes file = disc->volume().read(*disc->volume().find("courses/US/laguna"));
    CHECK(!ex::RaceCourse::load(file, data)->pace_given);
    while (file.size() % 64) file.push_back(0);
    const u32 at = u32(file.size());
    const std::string own = "GT3Rpace_line=given\n";
    file.insert(file.end(), own.begin(), own.end());
    file.resize(file.size() + 64 - file.size() % 64);
    for (int b = 0; b < 4; ++b) file[47 * 4 + size_t(b)] = u8(at >> (8 * b));
    const std::shared_ptr<const ex::RaceCourse> c = ex::RaceCourse::load(file, data);
    CHECK(c->pace_given);
    const ex::PacePath line = ex::pace_path(c->ai, c->road.walls, F(2.3f)); // (the main line, off the walls)
    const ex::PacePath given = ex::pace_path(c->ai, c->road.walls, F(2.3f), c->query.get(), F(1.1f), 0);
    const ex::PacePath solved = ex::pace_path(c->ai, c->road.walls, F(2.3f), c->query.get(), F(1.1f), 1);
    CHECK(line.ok() && given.ok() && solved.ok());
    const auto far = [&](const ex::PacePath& p) {
        double most = 0;
        for (const ex::PacePoint& q : p.p) {
            double best = 1e9;
            for (const ex::PacePoint& l : line.p) best = std::min(best, std::hypot(double(q.x.host()) - l.x.host(), double(q.y.host()) - l.y.host()));
            most = std::max(most, best);
        }
        return most;
    };
    CHECK(far(given) < 1.5 && far(given) < far(solved));
    float room = 0;
    for (const ex::PacePoint& q : given.p) room = std::max({room, q.room_l.host(), q.room_r.host()});
    CHECK(room > 0 && room <= 5.0f);
}

TEST(pace_ai_record_keeps_pace) {
    ex::RaceRecord r;
    r.entries.resize(2);
    r.entries[1].pace_pm = 950;
    r.pads.assign(2, {});
    const ex::RaceRecord back = ex::RaceRecord::parse(r.serialize());
    CHECK(back.entries.size() == 2);
    CHECK(back.entries[0].pace_pm == 0 && back.entries[1].pace_pm == 950);
}

// A car's level goes in the record (13) when one is below Professional; a record without one reads as Professional.
TEST(pace_ai_record_keeps_level) {
    ex::RaceRecord r;
    r.entries.resize(3);
    r.entries[1].pace_pm = 882, r.entries[1].pace_level = 1;
    r.entries[2].pace_pm = 1000;
    r.pads.assign(3, {});
    const ex::RaceRecord back = ex::RaceRecord::parse(r.serialize());
    CHECK(back.entries[1].pace_level == 1 && back.entries[2].pace_level == 3);
    r.entries[1].pace_level = 3;
    const Bytes pro = r.serialize();
    CHECK(pro[4] == 12); // (no level below Professional: still 12, for an older game)
    CHECK(ex::RaceRecord::parse(pro).entries[1].pace_level == 3);
}

// A race's replay straight after it plays with the plans the race learned (no practice again), and to the same race; a replay
// read back from its file (no plans with it) practises again, to the same race too.
TEST(pace_ai_replay_reuses_plans) {
    Disc* disc = test::test_disc();
    if (!disc) SKIP("needs GT3R_DISC");
    static data::CarDatabase db;
    static bool loaded = db.load(disc->volume());
    CHECK(loaded);
    std::optional<Bytes> core = disc->volume().read_program();
    auto data = std::make_shared<const ex::ProgramData>(ex::ProgramData::load(CoreImage::decode(*core)));
    const Bytes file = disc->volume().read(*disc->volume().find("courses/US/laguna"));
    Vfs vfs(&disc->volume());
    auto track = race::make_track(vfs, file, "laguna");
    race::FieldConfig cfg;
    cfg.event = "ANST0001";
    cfg.opponents = {"castrol_nsx_00", "rx7_lm_race_00"};
    cfg.max_opponents = 2;
    cfg.made_grid = true;
    cfg.no_rubber_band = true;
    cfg.pace_ai = true;
    cfg.opponent_levels = {3, 1};
    race::ExactFieldOptions o;
    o.data = data;
    o.course_file = std::make_shared<const Bytes>(file);
    o.course = "laguna";
    o.config = 3;
    o.laps = 1;
    o.player.car = {"castrol_nsx_00"};
    cfg.exact = o;
    std::string err;
    auto field = race::RaceField::create(*track, db, cfg, &err);
    CHECK(field != nullptr);
    if (!field) return;
    const ex::ExactRace* r = race::exact_race_of(*field);
    CHECK(r->pace() != nullptr);
    for (u32 step = 0; step < 60 * 40; ++step) field->player().step(sim::ControlInputs{}, 1.0 / 60.0);
    CHECK(race::exact_close_recording(*field));
    std::shared_ptr<const ex::RaceRecord> rec = race::exact_recording(*field);
    CHECK(rec != nullptr && rec->pace != nullptr && rec->pace.get() == r->pace());
    if (!rec) return;
    const auto replay = [&](std::shared_ptr<const ex::RaceRecord> rr, const ex::PaceShared** pace) -> std::optional<bool> {
        race::FieldConfig pc = cfg;
        pc.exact.playback = rr;
        std::unique_ptr<race::RaceField> play = race::RaceField::create(*track, db, pc, &err);
        CHECK(play != nullptr);
        if (!play) return std::nullopt;
        *pace = race::exact_race_of(*play)->pace();
        for (u32 k = 0; k < rr->frames; ++k) play->player().step({}, 1.0 / 60.0);
        return race::exact_playback_matches(*play);
    };
    const ex::PaceShared* reused = nullptr;
    const std::optional<bool> same = replay(rec, &reused);
    CHECK(reused == r->pace());
    CHECK(same && *same);
    // a rebuild of the race (another session of its weekend, its settings changed): the plans practised before, no practice
    {
        race::FieldConfig again = cfg;
        again.exact.laps = 3;
        int practised = 0;
        ex::set_pace_progress([&](const ex::PaceProgress& p) { practised = std::max(practised, p.total); });
        auto f2 = race::RaceField::create(*track, db, again, &err);
        ex::set_pace_progress(nullptr);
        CHECK(f2 != nullptr);
        if (!f2) return;
        const ex::PaceShared* p2 = race::exact_race_of(*f2)->pace();
        CHECK(p2 != nullptr && p2 != r->pace());
        CHECK(practised == 0);
        for (size_t k = 1; k < 3; ++k) {
            const ex::PaceProfile* a = p2->cars[k].get();
            const ex::PaceProfile* b = r->pace()->cars[k].get();
            CHECK(a && b && a->v.size() == b->v.size());
            if (!a || !b) continue;
            bool same = a->v.size() == b->v.size();
            for (size_t q = 0; same && q < a->v.size(); ++q) same = a->v[q].host() == b->v[q].host();
            CHECK(same);
        }
    }
    // practice one car at a time (GT3R_PACE_THREADS=1) gives the plans practice on several threads did
    {
        ex::clear_practice_cache();
#ifdef _WIN32
        _putenv_s("GT3R_PACE_THREADS", "1");
#else
        setenv("GT3R_PACE_THREADS", "1", 1);
#endif
        auto f1 = race::RaceField::create(*track, db, cfg, &err);
#ifdef _WIN32
        _putenv_s("GT3R_PACE_THREADS", "");
#else
        unsetenv("GT3R_PACE_THREADS");
#endif
        CHECK(f1 != nullptr);
        if (!f1) return;
        const ex::PaceShared* p1 = race::exact_race_of(*f1)->pace();
        for (size_t k = 1; k < 3; ++k) {
            const ex::PaceProfile* a = p1->cars[k].get();
            const ex::PaceProfile* b = r->pace()->cars[k].get();
            CHECK(a && b && a != b);
            bool same = a && b && a->v.size() == b->v.size();
            for (size_t q = 0; same && q < a->v.size(); ++q) same = a->v[q].host() == b->v[q].host();
            CHECK(same);
        }
    }
    // a replay read from its file, practice forgotten: it practises again, alike
    ex::clear_practice_cache();
    auto parsed = std::make_shared<const ex::RaceRecord>(ex::RaceRecord::parse(rec->serialize()));
    CHECK(parsed->pace == nullptr);
    const ex::PaceShared* fresh = nullptr;
    const std::optional<bool> same2 = replay(parsed, &fresh);
    CHECK(fresh != nullptr && fresh != r->pace());
    CHECK(same2 && *same2);
}

// The rules a car drives by go in the record (16); one recorded before them reads as 0 and is written as before.
TEST(pace_ai_record_keeps_rules) {
    ex::RaceRecord r;
    r.entries.resize(3);
    r.entries[1].pace_pm = 1000;
    r.entries[2].pace_pm = 1000;
    r.pads.assign(3, {});
    const Bytes before = r.serialize();
    CHECK(before[4] == 12);
    CHECK(ex::RaceRecord::parse(before).entries[1].pace_rev == 0);
    r.entries[1].pace_rev = 1;
    const Bytes now = r.serialize();
    CHECK(now[4] == 16);
    const ex::RaceRecord back = ex::RaceRecord::parse(now);
    CHECK(back.entries[1].pace_rev == 1 && back.entries[2].pace_rev == 0);
}

// Rules 5: where a car alone passed a wall closer than a race leaves room for, its aim moves out, before the wall and past it;
// nowhere else, and never nearer the other wall.
TEST(pace_ai_wall_room) {
    ex::PacePath path;
    path.p.resize(400);
    ex::PaceProfile prof;
    prof.v.assign(400, ex::F(35.0f));
    prof.ran.assign(400, ex::F(0.0f));
    path.p[200].wall_l = ex::F(1.4f); // one near wall, on the left
    path.p[300].wall_l = path.p[300].wall_r = ex::F(1.4f); // a gap with none to spare
    ex::pace_wall_room(path, prof);
    CHECK(prof.room.size() == 400 && prof.aim.empty());
    auto aim = [&](size_t i) { return ee::to_int(prof.room[i] * ex::F(1000.0f)); };
    CHECK(aim(200) < -900 || aim(200) > 900);
    CHECK((aim(200) < 0) == (aim(195) < 0) && aim(195) != 0);
    CHECK(aim(100) == 0 && aim(260) == 0);
    CHECK(aim(300) == 0);
}
