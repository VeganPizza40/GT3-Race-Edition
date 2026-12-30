// A whole race in GT3's arithmetic; see race.h.

#include "sim/exact/race.h"

#include "formats/course/course_file.h"
#include "sim/course_collision.h"
#include "game/data/car_database.h"
#include "sim/exact/ai_setup.h"
#include "sim/exact/build_math.h"
#include "sim/exact/race_record.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <tuple>
#include <atomic>
#include <condition_variable>
#include <exception>
#include <thread>
#include <stdexcept>
#include <type_traits>

namespace gt3r::sim::exact {

namespace {

namespace cx = collide::exact;

const F kZero = F::raw(0), kHalf = F::raw(0x3F000000), kOne = F::raw(0x3F800000);

// A post to the race's event queue {type, word, priority}.
RaceEvent post(s32 type, s32 word, s32 prio) {
    RaceEvent e;
    e.type = type, e.car = word, e.arg = prio;
    return e;
}

// The conductors whose virtual 12 is the all-bodies step (0x1F3918: walls and car contact); the base conductor's
// (0x1F3950) steps each body against the walls only.
bool all_bodies(Conductor k) {
    return k == Conductor::SinglePlayer || k == Conductor::Battle2P || k == Conductor::BattleMP || k == Conductor::FreePractice ||
           k == Conductor::Training;
}

// 0x1DFD98: the car's strongest hit of the step (car +0x16C8 / +0x16CC / +0x16CD, the pad feedback): a wall's |j| / 50000, a
// car's twice the given strength, kind 2 |x| / 50, at most 1 and nothing below 0.2; kind -1 does nothing.
void hit_record(Car& c, s32 kind, s32 part, F x) {
    if (kind == -1) return;
    F v = kZero;
    if (kind == 1) v = x + x;
    else if (kind == 0) v = x / F::raw(0x47435000); // 0x3502D8: 50000
    else if (kind == 2) {
        v = x / F::raw(0x42480000);
        if (v < kZero) v = -v;
    }
    if (kOne < v) v = kOne;
    if (v < folded(c.behaviour, 0x3E4CCCCD, 0x3E4CCCCC)) v = kZero; // 0x3502DC: 0.2 (2002 Tokyo-Geneva's: Europe 0x1D8EC0)
    if (F::raw(c.feedback) < v) {
        c.hit_part = u8(part);
        c.feedback = v.bits;
        c.hit_kind = u8(kind);
    }
}

// 0x25A090: a colour from four channels times k (alpha times 128), each rounded into 0..255.
u32 pack_colour(F r, F g, F b, F a, F k) {
    const F kMax = F::raw(0x437F0000);
    F ch[4] = {r * k, g * k, b * k, a * F::raw(0x43000000)};
    u32 out = 0;
    for (int i = 0; i < 4; ++i) {
        F v = ee::max(ch[i], kZero) + kHalf;
        v = ee::min(v, kMax);
        out |= (u32(ee::to_int(v)) & 0xFFu) << (8 * i);
    }
    return out;
}

F env_f(const std::vector<u8>& env, u32 o) { return F::raw(rd32(ByteSpan(env.data(), env.size()), o)); }

void env_w(std::vector<u8>& env, u32 o, u32 v) {
    for (u32 k = 0; k < 4; ++k) env[o + k] = u8(v >> (8 * k));
}

// 0x1DE070 (the conductor's virtual 21, every race's initialisation): the tyre effect kinds' parameters in the course's Env0
// block (+0x4D0 + 0x44 kind) from the program's table, 8 bytes per kind: an off kind (+0x4DC below 0.01) turned on (1), the
// size +0x4E0 (x 0.01), +0x4E4 (x 0.1), the growth +0x4E8, +0x4EC, +0x4F0, +0x4FC, +0x500 (x 0.01), the life count +0x510.
void effect_params(std::vector<u8>& env, const ProgramData& d) {
    const F k1 = F::raw(0x3C23D70A), k2 = folded(d.behaviour(), 0x3DCCCCCD, 0x3DCCCCCC); // 0x350244 / 0x350248 (2002 Tokyo-Geneva's 0.1: Europe 0x1EC7D0)
    if (env.size() < 0x4DC + 0x44 * 11) throw std::runtime_error("course: the Env0 block is too short for the tyre effects");
    for (u32 k = 0; k < 11; ++k) {
        const u32 p = 0x4DC + 0x44 * k, t = 8 * k;
        if (env_f(env, p) < k1) env_w(env, p, kOne.bits);
        auto b = [&](u32 i) { return ee::int_to_f(s32(d.b(ProgramData::Table::EffectParams, t + i))); };
        env_w(env, p + 0x04, (b(0) * k1).bits);
        env_w(env, p + 0x08, (b(1) * k2).bits);
        env_w(env, p + 0x0C, (b(2) * k1).bits);
        env_w(env, p + 0x10, b(3).bits);
        env_w(env, p + 0x14, (b(4) * k1).bits);
        env_w(env, p + 0x20, (b(5) * k1).bits);
        env_w(env, p + 0x24, (b(6) * k1).bits);
        env_w(env, p + 0x34, d.b(ProgramData::Table::EffectParams, t + 7));
    }
}

} // namespace

RaceCourse::~RaceCourse() = default;

std::shared_ptr<const RaceCourse> RaceCourse::load(ByteSpan file, const ProgramData& d) {
    auto c = std::make_shared<RaceCourse>();
    c->file_hash = record_hash(file);
    const course::CourseFile cf = course::CourseFile::parse(file);
    const ByteSpan road = cf.section(file, 28);
    if (road.empty()) throw std::runtime_error("course: no road block (slot 28)");
    c->road_hash = record_hash(road);
    c->road = course::Road::parse(road);
    // Every per-surface table the race reads has 16 entries (a wheel's surface index is its triangle's material byte, or 12 ..
    // 14 for the alternate materials): a course with a material past them would have the program read past its tables.
    for (const course::RoadSegment& seg : c->road.segments)
        for (const course::RoadTriangle& t : seg.triangles)
            if (u8(t.material) >= 16) throw std::runtime_error("course: a road material past the program's surface tables");
    const ByteSpan lines = cf.section(file, 31);
    c->has_lines = !lines.empty();
    if (c->has_lines) c->lines = course::AiLines::parse(lines);
    c->sets = course::DriverSets::parse(file, cf);
    const ByteSpan env = cf.section(file, 32);
    c->env.assign(env.begin(), env.end());
    if (!c->env.empty()) effect_params(c->env, d);
    c->ground = std::make_unique<CourseGround>(c->road);
    c->query = std::make_unique<CourseQuery>(c->road);
    c->collision = std::make_unique<sim::CourseCollision>(c->road);
    c->ai = ai_course_setup(*c->query, c->has_lines ? &c->lines : nullptr, d);
    // Ours: a mod course's settings (slot 47: "GT3R", then key=value lines). pace_edge: the racing line's edge margin.
    const ByteSpan tuning = cf.section(file, course::kSlotTuning);
    if (tuning.size() > 4 && std::memcmp(tuning.data(), "GT3R", 4) == 0) {
        const std::string text(reinterpret_cast<const char*>(tuning.data()) + 4, tuning.size() - 4);
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            const std::string line = text.substr(at, end - at);
            at = end + 1;
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            if (line.substr(0, eq) == "pace_line") c->pace_given = line.substr(eq + 1) == "given";
            if (line.substr(0, eq) == "pace_edge") {
                const double v = std::atof(line.c_str() + eq + 1);
                if (0.5 <= v && v <= 4.0) c->pace_edge = v;
            }
        }
    }
    return c;
}

ExactRace::ExactRace(const RaceSetup& s) {
    if (!s.data || !s.db || !s.course) throw std::runtime_error("ExactRace: the setup needs the program's tables, the cars and the course");
    const size_t n = s.entries.size();
    if (n == 0 || n > kMaxCars) throw std::runtime_error("ExactRace: a race has 1 to 32 cars");
    course_ = s.course;
    data_ = std::make_shared<const ProgramData>(*s.data);
    const ProgramData& d = *data_;
    kind_ = s.kind, category_ = s.course_category, effects_ = s.effects, flow_byte_ = s.config, ghost_switch_ = s.ghost_switch;
    // The race configuration (0x1DA708 from the event record, the race's laps), the conductor's virtuals 11 and 10 as
    // virtual 21 asks them, then the tick's inputs from the program's tables.
    cfg_ = s.rules ? *s.rules : race_config(s.event);
    if (s.laps >= 0) cfg_[1] = u8(s.laps);
    // 0x1F35B8: with records off or locked (race info + 0x6C / + 0x7C; the quick menus' races) the race has no laps and no
    // time limit (+0x38), so no lap or clock ends it.
    if (s.replay || s.locked) cfg_[1] = 0, cfg_[0x38] = cfg_[0x39] = 0;
    const Behaviour how = d.behaviour();
    const bool band_on = rubber_band_answer(kind_, cfg_, s.battle_catchup, how.rule(Rule::CatchupAnswer));
    const bool wear_on = wear_answer(kind_, cfg_, category_, s.battle_wear, how.rule(Rule::WearAnswer));
    race_ = race_inputs(d, kind_, cfg_, wear_on, category_);
    race_.course = course_->ground.get();
    race_.course_out = course_out_rule(kind_, category_, course_->ai, how.rule(Rule::LicenceJudge));
    band_ = rubber_band_params(cfg_, band_on);
    band_mode_ = rubber_band_mode(kind_, cfg_);
    band_cap_ = rubber_band_cap(kind_);
    // The race flow's and the pit lane's inputs.
    info_.start_type = s.start_type, info_.seconds = s.countdown;
    RaceFlowInputs& f = flow_in_;
    f.behaviour = how;
    f.kind = kind_;
    f.course = course_->query.get();
    f.split = F(course_->road.start_distance);
    f.start_type = s.start_type;
    f.laps = race_laps(kind_, cfg_, s.battle_laps);
    for (size_t k = 0; k < 3; ++k) f.config[k] = cfg_[k];
    f.time_limit = u16(cfg_[0x38] | cfg_[0x39] << 8);
    f.flow = flow_byte_;
    f.messages = hud_messages(d);
    f.machine_sectors = machine_sectors(d);
    f.replay = s.replay, f.unjudged = s.unjudged, f.locked = s.locked;
    f.logger = s.logger != 0, f.logger_record = s.logger_record != 0;
    f.licence_times = s.licence_times;
    f.speed_unit = s.speed_unit;
    x70_ = s.logger;
    flow_.session = s.session;
    flow_.entries = s.records;
    flow_.entries.resize(n);
    pit_in_.lap = course_->query->lap_length();
    f.moods = race_.later.moods;
    // The later builds' stop zone (their initialisation, later 0x1EE280: the pod race's, test kind 5).
    flow_.zone = stop_zone_setup(d, how, cfg_[2], pit_in_.lap, int(n));
    pit_in_.pit_lines = course_->ai.pit_lines;
    pit_in_.service_always = kind_ == Conductor::FreePractice; // virtual 42
    pit_in_.wear = race_.prep.wear;
    pit_in_.config = flow_byte_;
    for (u32 k = 0; k < 16; ++k) effect_kinds_[k] = d.w(ProgramData::Table::EffectKinds, 4 * k);
    for (u32 k = 0; k < 8; ++k) effect_scales_[k] = F::raw(d.w(ProgramData::Table::EffectScales, 4 * k));
    // The emitter reads the course's Env0 at +0x910 and each surface's effect kind's parameters (+0x4D0 + 0x44 kind ..
    // + 0x514): a course whose block is shorter is refused here, so no step reads past it.
    if (effects_) {
        const size_t env = course_->env.size();
        bool ok = env >= 0x914;
        for (u32 kind : effect_kinds_) ok = ok && u64(0x44) * kind + 0x514 <= env;
        if (!ok) throw std::runtime_error("course: the Env0 block is too short for the tyre effects");
    }
    // Every car's record (virtual 23) and the ranking it ends with (virtual 22's virtuals 2 and 3).
    StartRace r;
    r.db = s.db, r.course = course_->query.get(), r.ai = &course_->ai, r.sets = &course_->sets, r.data = &d;
    r.rules = cfg_, r.wear = race_.prep.wear, r.category = category_, r.config = s.config;
    r.start_type = s.start_type, r.kind = kind_, r.handicap = s.handicap, r.mark_pit = has_pits(kind_);
    r.info = s.info, r.conductor = s.conductor, r.course_addr = s.course_addr, r.road = s.road_addr;
    full_grid_ = std::any_of(s.entries.begin(), s.entries.end(), [](const StartEntry& e) { return e.place.has_value(); });
    relaunch_ = category_ == 2 && std::any_of(s.entries.begin(), s.entries.end(), [](const StartEntry& e) { return e.relaunch; });
    r.made_grid = s.made_grid, r.walls = course_->collision.get();
    r.on_track = s.track_day && s.day_on_track;
    const StartResult sr = start_cars(r, s.entries);
    cars_.resize(n);
    for (size_t i = 0; i < n; ++i) {
        cars_[i].behaviour = how, cars_[i].ev = electric_drive(s.db, s.entries[i].eq);
        load_image(cars_[i], sr.records[i].data()), cars_[i].later = sr.later[i];
    }
    order_ = sr.order;
    // Ours: the pit-stop tyre plans: each planned stop's tyres built as the start builds the car (its parameter block).
    tire_plans_.assign(n, {});
    for (size_t i = 0; i < n; ++i) {
        const StartEntry& e = s.entries[i];
        if (!e.has_stop_tires() && !e.has_tire_tune()) continue;
        TirePlan& plan = tire_plans_[i];
        tune_tires(cars_[i].p, e.tire_tune[0]);
        plan.stay_out_lap = e.stay_out_lap;
        plan.sets.push_back(cars_[i].p);
        for (size_t k = 0; k < e.stop_tires.size(); ++k) {
            const std::array<u64, 2>& t = e.stop_tires[k];
            if (!t[0] || !t[1]) continue;
            StartEntry alt = e;
            alt.eq.part[size_t(data::TableId::FrontTire)] = t[0], alt.eq.part[size_t(data::TableId::RearTire)] = t[1];
            const Record rec = start_car(r, alt, int(i));
            Car tmp;
            load_image(tmp, rec.data());
            tune_tires(tmp.p, e.tire_tune[k + 1]);
            plan.stop_set[k] = int(plan.sets.size());
            plan.sets.push_back(tmp.p);
        }
    }
    if (s.track_day) { // (ours: Track Day)
        if (course_->ai.pit_lines && course_->ai.lines[4].size() >= 4) {
            StartRace b = r;
            b.on_track = false, b.cars = s32(n);
            Car::Later later{};
            const Record rec = start_car(b, s.entries[0], 0, &later);
            Car h;
            h.behaviour = how, h.ev = cars_[0].ev;
            load_image(h, rec.data()), h.later = later;
            home_ = h;
        }
        tire_plans_[0].keep = true;
        for (int k = 0; k < 4; ++k) { // (its aids each way: set_aids)
            StartEntry e = s.entries[0];
            e.asm_on = (k & 1) != 0, e.tcs_on = (k & 2) != 0;
            Car h;
            load_image(h, start_car(r, e, 0).data());
            day_aids_[size_t(k)] = h.p.aids;
        }
        day_traffic_ = s.day_traffic && home_;
        day_.assign(n, {});
        for (size_t i = 1; i < n; ++i) day_[i].next = u32(60 * (40 + 25 * i)); // (the first after a minute or so, one by one)
    }
    // The rest of virtual 22: the proximity matrices cleared (0x1EBED8 / 0x1EBBA0), the gap matrices (0x1ED410, 0x1ED458),
    // the bodies built (0x1FA6A0: 0x1FA740 per car, the pair tables 0x1FA870) after the copy-in 0x1E8730 (the build leaves
    // the committed state alone; ours clears it, so the copy-in runs after it).
    prox_ = {};
    gaps_ = {};
    gap_matrix(cars_, pit_in_.lap, gaps_);
    bodies_.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const Params& p = cars_[i].p;
        bodies_[i].behaviour = how; // build() keeps it
        cx::build(bodies_[i], p.body_front, p.body_rear, p.body_width, p.mass, p.yaw_inertia, int(i));
        bodies_[i].course = course_->collision.get();
    }
    cx::pair_tables(bodies_);
    copy_in();
    // 0x17B030 on race info + 0x40: no result yet (-2), no time.
    flow_.result = -2, flow_.result_time = 0x157529FF, flow_.record = 0;
    // RacePS2Base::vf9: the particle system's reset seeds the VU0 random register with 0.1 (0x1A4630).
    rng_.init(Vu0Random::kRunSeed);
    hit_.assign(n, 0), hit_43c_.assign(n, 0);
    posed_.assign(n, 0);
    if (s.recorders) {
        rec_ = *s.recorders, ghost_car_ = s.ghost_car, external_ghost_ = s.external_ghost;
        rec_->set_layout(later_store(how)); // (the program's store layout: Rule::RecordStore)
    }
    // RacePS2Base::vf9: the sparks' reset (0x19EFF8).
    spark_points_ = s.sparks;
    spark_points_.resize(n);
    for (const std::vector<SparkPoint>& p : spark_points_) sparks_on_ = sparks_on_ || !p.empty();
    sparks_.reset();
    sparks_.set_rules(how); // (the build's spark constants and emission: Rule::SparkEmit)
    // The later builds' leaves in the same pool (the particle manager is the race's with its particle systems: `effects`).
    if (effects_) sparks_.set_leaves(how);
    pace_setup(s);
}

namespace {

thread_local PaceProgressFn g_pace_progress;

} // namespace

void set_pace_progress(PaceProgressFn f) { g_pace_progress = std::move(f); }

namespace {

// Two entries with the same car as raced (its parts, settings and ballast): one plan serves both.
bool same_car(const StartEntry& a, const StartEntry& b) {
    return a.eq.car == b.eq.car && a.eq.part == b.eq.part && a.eq.setting == b.eq.setting && a.ballast_kg == b.ballast_kg && a.pace_rev == b.pace_rev &&
           a.stop_tires == b.stop_tires;
}

// Practice: entry i alone on the course, the Pace AI driving on its first guess at the car, its plan corrected after every lap
// until two laps in a row go clean (at most 16 laps).
// Practice's own race: entry i alone, on the race's course and rules. What the race is for (a race, its qualifying, free
// practice, a replay) does not enter it, so every session of one race weekend practises alike (the practice cache).
// Ours: the racing line's margin from a road edge for the car's centre (m), by course (its file's fingerprint): 1.1, or more
// where the car's steady drift inside the line through long fast turns put its wheels on the infield grass (Super
// Speedway: 1.4 keeps it on the tarmac, and no slower; everywhere 1.4 was 0.15 % slower a lap). GT3R_PACE_EDGE (dev) for all.
double course_edge(u64 file_hash) {
    switch (file_hash) {
    case 0x22bcdbf959ff180eull: return 1.4; // super (Super Speedway, the US disc)
    default: return 1.1;
    }
}

// The passes over the tight corners of a course's racing line (pace_path), by its road's fingerprint: 3, or 1 where the line
// of one pass was quicker (measured with six cars alone and fields of 16, 2026-12-27; docs/race-edition/PACE_AI.md). GT3R_PACE_PASSES (dev) for all.
int course_passes(u64 road_hash) {
    switch (road_hash) {
    case 0x9365ca7000a658f0ull: // akasaka
    case 0x619e0238d0117f7eull: // assisi_gt4
    case 0xecfebe2234cf96e7ull: // autumn_gt4
    case 0x1708018c058f283eull: // capri_gt4
    case 0x2e71c9631d3ca643ull: // grandvalley_east_gt4
    case 0xeb06451125c81c62ull: // highspeedring_gt4
    case 0xb5bc330156fc8e31ull: // hongkong_gt4
    case 0xafab6cb1b0baf227ull: // infineon_gt4
    case 0x91ff6fa43e950396ull: // interlagos
    case 0x355561a30439bdbeull: // mini_gt4
    case 0x44e101cc5c0fd210ull: // motegi_gt4
    case 0x6688c31b836f6545ull: // r_akasaka
    case 0x80fe0240a5bcb722ull: // r_capri_gt4
    case 0x5f1d2693be1d7495ull: // r_deepforest
    case 0xae1eb888dc208014ull: // r_highspeedring_gt4
    case 0x2d8a07d015f57b0bull: // r_newyork_gt4
    case 0x15ea1c2656e25cb3ull: // r_paris_tarmac_gt4
    case 0x40c38fbc70739f40ull: // r_rome
    case 0xd38b3bdb9b1bc042ull: // r_route11
    case 0x3f5324fc43db016bull: // r_route5_dry
    case 0xee28813c8691e44eull: // r_seoul_gt4
    case 0x5691babe62d384bcull: // rome
    case 0xe8a80db8f27eb7bcull: // route11
    case 0x9b7abd9a4813719eull: // seoul_gt4
    case 0x44750945a6a5a0f8ull: // tsukuba_gt4
    case 0x02b8b415e6c67c61ull: // yosemite_gt4
    case 0x767af3d4ca586c74ull: // apricot
    case 0xf9fb27f1826fd6c7ull: // montecarlo
    case 0x9a3dab43fde1b6b2ull: // r_hongkong_gt4
    case 0x1bd2b175407a6b77ull: // r_kashiwa_gt4
    case 0x3ca927832104979eull: // seattle
    case 0x8c4f45f51da3a430ull: // nurburgring_gt4 (three: every fast car all but stops at 11.9 km)
    case 0x0d4a5f8181d0c6c5ull: // laguna
        return 1;
    default: return 3;
    }
}

// Whether practice may move a car off the kerbs and edges that cost it (pace_keep_off), by the same fingerprint: not where that
// took the Formula Gran Turismo so slowly into a chicane that its floor stuck on the next kerb, and a field behind it.
// GT3R_PACE_OFF=0/1 (dev) for all.
bool course_keeps_off(u64 road_hash) {
    if (const char* e = std::getenv("GT3R_PACE_OFF")) return e[0] != '0';
    return road_hash != 0x3f5324fc43db016bull; // r_route5_dry
}

// Whether a car on formula tyres may practise with the sharper steering (PaceProfile::sharp): not at Laguna Seca, where a field
// of them bunched up at 2.4 km more often and lapped slower for it.
bool course_sharp(u64 road_hash) {
    return road_hash != 0x0d4a5f8181d0c6c5ull; // laguna
}

// A course's own corrections to its racing line (PaceNudge), by the same fingerprint, since pace_rev 3; found by driving it
// (docs/race-edition/PACE_AI.md, Rules 3). GT3R_PACE_NUDGE (dev): "at,step,off,off,...;at,..." in their place.
std::vector<PaceNudge> course_nudges(u64 road_hash) {
    if (const char* e = std::getenv("GT3R_PACE_NUDGE")) {
        std::vector<PaceNudge> out;
        for (const char* p = e; *p;) {
            std::vector<float> v;
            for (char* end = nullptr; *p && *p != ';'; p = *end == ',' ? end + 1 : end) {
                v.push_back(std::strtof(p, &end));
                if (end == p) return out;
            }
            if (*p == ';') ++p;
            if (v.size() > 2) out.push_back({v[0], v[1], {v.begin() + 2, v.end()}});
        }
        return out;
    }
    switch (road_hash) {
    case 0x3ca927832104979eull: // seattle
        return {
            {590, 28, {0.1716f, -0.1253f, -0.5374f, 0.7258f, -0.4007f, 0.1038f, -0.06697f, 0.2932f, -0.9616f}}, // turn 2, the left up the hill: off the inside kerb, which struck low cars
            {1735, 28, {-0.4593f, -1.952f, 0.3728f, -0.3129f, -1.093f, -0.35f, 0.1596f, -0.7595f, -1.721f, -0.5206f, -0.2498f, 0.5251f, 0.3589f}}, // the two lefts down to the back straight: the first one wider and later
            {2740, 28, {-0.5341f, -0.5174f, 0.93f, 1.219f, 0.4722f, 0.6157f, -0.3389f, -1.518f, -1.498f, -0.2769f, -0.6165f}}, // the chicane after that straight: past the kerbs that all but stopped the cars
        };
    default: return {};
    }
}

// Corners where practice settles for less than the car can do: from .. to (m along the path), and how much more speed to try,
// since pace_rev 5 (docs/race-edition/PACE_AI.md, Rules 5). Each is tried by two laps, and kept by a car it makes quicker.
struct PacePush {
    int from, to;
    float by;
    float ease; // (PaceProfile::ease there)
};
std::vector<PacePush> course_pushes(u64 road_hash) {
    switch (road_hash) {
    case 0x3ca927832104979eull: // seattle: turn 2, the left up the hill (flat out in most cars); the right at the top of it
        return {{622, 732, 1.2f, 0.07f}, {622, 732, 1.08f, 0.07f}, {1170, 1224, 1.05f, 0}, {1170, 1224, 1.05f, 0}};
    default: return {};
    }
}

#include "sim/exact/pace_corners.inc"

// The corners of other courses to try faster, since pace_rev 6 (pace_corners.inc, found by GT3R_PACE_SURVEY). GT3R_PACE_CORNERS
// (dev): "from,to,by,ease;..." in their place ("0": none).
std::vector<PacePush> course_corners(u64 road_hash) {
    std::vector<PacePush> out;
    if (const char* e = std::getenv("GT3R_PACE_CORNERS")) {
        PacePush g{};
        for (const char* p = e; *p; p = *p ? p + 1 : p) {
            if (std::sscanf(p, "%d,%d,%f,%f", &g.from, &g.to, &g.by, &g.ease) == 4) out.push_back(g);
            while (*p && *p != ';') ++p;
        }
        return out;
    }
    for (const PaceCorners& c : kPaceCorners)
        if (c.road == road_hash) out.push_back({c.from, c.to, float(c.by) / 100.0f, float(c.by - 100) / float(c.by) * float(c.pack) / 100.0f});
    return out;
}

// Trying corners faster, several at once: each judged by its own stretch, from 100 m before it to 400 m after (over the start
// line: the second lap's part of it), so those tried together lie apart.
struct CornerTrial {
    PacePush g;
    size_t from = 0, to = 0; // (path points; to may lie past the lap)
    int steps = 0, base = 0; // (this trial's two laps, and the best plan's)
    int first = 0;           // (the plan's before any corner was tried)
    int off = 0, base_off = 0; // (points with a side's wheels off the road, there and 100 m on)
    bool taken = false;
    CornerTrial(const PacePush& p, size_t n) : g(p), from(size_t(std::max(0, p.from - 100) / 2)), to(std::min(size_t(p.to + 400) / 2, from + n - 1)) {}
    bool overlaps(const CornerTrial& o, size_t n) const {
        const auto hit = [](size_t a, size_t b, size_t c, size_t d) { return a <= d && c <= b; };
        return hit(from, to, o.from, o.to) || hit(from + n, to + n, o.from, o.to) || hit(from, to, o.from + n, o.to + n);
    }
    void step(size_t at, int lap, size_t n) { steps += (from <= at && at < to) || (lap == 1 && at + n < to); }
};
// The corners of a plan (dev, GT3R_PACE_SURVEY): the stretch round each low point of the cornering speeds.
std::vector<PacePush> plan_corners(const PacePath& path, const PaceProfile& prof) {
    const int n = int(path.p.size());
    std::vector<float> v(size_t(n), 0.0f);
    for (int i = 0; i < n; ++i) v[size_t(i)] = prof.v[size_t(i)].host();
    std::vector<PacePush> out;
    for (int i = 0; i < n; ++i) {
        bool low = true;
        for (int d = 1; d <= 15 && low; ++d) low = v[size_t(i)] <= v[path.wrap(i + d)] && v[size_t(i)] < v[path.wrap(i - d)] + (d > 1 ? 0.0f : 1e-6f);
        if (!low) continue;
        // (a dip of 1 m/s or more on both sides before a lower one)
        const auto rises = [&](int dir) {
            for (int d = 1; d < 200; ++d) {
                const float x = v[path.wrap(i + dir * d)];
                if (x > v[size_t(i)] + 1.0f) return true;
                if (x < v[size_t(i)]) return false;
            }
            return false;
        };
        if (!rises(1) || !rises(-1)) continue;
        const auto reach = [&](int dir) {
            int d = 0;
            while (d < 40 && v[path.wrap(i + dir * (d + 1))] < v[size_t(i)] * 1.10f) ++d;
            return d;
        };
        const int a = std::max(0, i - std::max(4, reach(-1))), b = std::min(n - 1, i + std::max(4, reach(1)));
        if (!out.empty() && a * 2 <= out.back().to) out.back().to = std::max(out.back().to, a * 2 - 2);
        out.push_back({!out.empty() ? std::max(a * 2, out.back().to + 2) : a * 2, b * 2, 1.0f, 0.0f});
    }
    return out;
}

RaceSetup practice_setup(const RaceSetup& s, size_t i) {
    RaceSetup ps = s;
    StartEntry e = s.entries[i];
    e.grid_slot = 0;
    e.place.reset();
    e.stop_tires = {};
    e.best_lap = 0;
    e.pace_pm = 1000, e.pace_level = 3; // (practice finds the limit, whatever the level it races at)
    e.stay_out_lap = 1; // (practice never pits: it stays out on worn tyres, whatever the race's length makes the lap)
    for (size_t k = 1; k < e.tire_tune.size(); ++k) e.tire_tune[k] = {}; // (nor the stops' sets: only the set it starts on)
    ps.entries = {e};
    ps.kind = Conductor::SinglePlayer;
    ps.track_day = ps.day_on_track = ps.day_traffic = false;
    ps.session = {};
    ps.replay = ps.unjudged = ps.locked = false;
    ps.logger = ps.logger_record = 0;
    ps.ghost_switch = 0;
    ps.licence_times = {};
    ps.pace = nullptr;
    ps.config = 3;
    ps.laps = 60;
    ps.effects = false;
    ps.recorders = nullptr;
    ps.ghost_car = -1;
    ps.sparks.clear();
    ps.records.clear();
    ps.start_type = 1;
    ps.made_grid = MadeGrid::Off;
    return ps;
}

// The plans practice found this run of the game, by what it practised (practice_setup's record, the path): a rebuild of the
// same race (qualifying, free practice, its settings, a restart, its replay) takes them instead of practising again. Practice
// gives the same plan for the same setup, so the race is the same either way. Kept for one course at a time.
struct PracticeCache {
    std::mutex m;
    std::string course; // (the path's bytes)
    std::map<std::string, std::shared_ptr<const PaceProfile>> plans;
};
PracticeCache& practice_cache() {
    static PracticeCache c;
    return c;
}
} // namespace

void clear_practice_cache() {
    std::lock_guard<std::mutex> lock(practice_cache().m);
    practice_cache().course.clear(), practice_cache().plans.clear();
}

namespace {

std::string path_key(const PacePath& path) {
    std::string k;
    for (const PacePoint& q : path.p) {
        const float f[6] = {q.x.host(), q.y.host(), q.len.host(), q.kappa.host(), q.room_l.host(), q.room_r.host()};
        k.append(reinterpret_cast<const char*>(f), sizeof f);
    }
    return k;
}
std::string practice_key(const RaceSetup& ps) {
    const Bytes b = RaceRecord::of(ps, std::string()).serialize();
    return std::string(reinterpret_cast<const char*>(b.data()), b.size());
}

// `sharp`: with the sharper steering (PaceProfile::sharp); `result` (when set) the time of the plan's pair of trial laps.
std::shared_ptr<const PaceProfile> pace_practice_one(const RaceSetup& s, size_t i, const PacePath& path, const Car& car,
                                                std::atomic<int>* lap_now, u8 sharp, double* result) {
    RaceSetup ps = practice_setup(s, i);
    auto sh = std::make_shared<PaceShared>();
    sh->path = path;
    auto prof = std::make_shared<PaceProfile>();
    prof->m = pace_model_guess(car);
    const F top = car.p.top_speed;
    prof->sharp = sharp;
    pace_speeds(path, *prof, top);
    sh->cars = {prof};
    ps.pace = sh;
    if (std::getenv("GT3R_PACE_SURVEY")) ps.laps = 99;
    ExactRace pr(ps);
    PaceCar* st = pr.pace_car(0);
    if (!st) return prof;
    const size_t n = path.p.size();
    st->seen.assign(n, 0), st->used.assign(n, F()), st->ran.assign(n, F());
    if (s.entries[i].pace_rev != 0) st->hit.assign(n, 0), prof->wide_exit = 0;
    pr.start_countdown();
    const std::vector<PadFrame> pads(1);
    s16 lap = pr.cars()[0].laps;
    u32 lap_start = 0;
    int clean = 0, done = 0;
    // The best lap's plan is kept (a lap's time, plus a tenth for each point it went over at): practice can make a lap worse.
    PaceProfile best = *prof;
    double best_score = 1e30;
    // Since pace_rev 1, a second part where the best lap met a harmful kerb or left the road: on from that lap's plan, the car
    // now kept off those (pace_keep_off), up to 8 laps more; the best lap of both parts is kept, so it is used where it pays.
    // A point with a side's wheels off the road costs a lap 0.02 s, so a cut has to be worth it.
    const bool keeps_off = !st->hit.empty();
    std::vector<s8> best_hit;
    int part2 = -1; // (the laps done when it began)
    // Then the trials: the best lap may be a lucky one, its plan too close to the limit to drive again. The quickest three plans
    // and the best one eased 1.5 % are each driven two laps as they are; the best pair of laps decides.
    std::vector<std::pair<double, PaceProfile>> tops; // (by score, the quickest first)
    size_t trial = 0;
    int trial_laps = -1; // (-1: not begun)
    double trial_score = 0, trial_best = 1e30;
    // Then the course's pushes (course_pushes), each on the best plan so far. Judged by the time from 100 m before the corner to
    // 400 m after it (a lap's own spread is more than a corner gives), not by the points over the limit: that is what is tried.
    const std::vector<PacePush> pushes = s.entries[i].pace_rev >= 5 && !pace_sharp(car) ? course_pushes(pr.course().road_hash) : std::vector<PacePush>();
    size_t pushed = 0;
    struct Section {
        size_t from, to;
        int laps[2] = {}, best = 0; // (steps: the trial's two laps, and the best plan's)
        bool in = false;
    };
    std::vector<Section> sections;
    for (const PacePush& g : pushes) sections.push_back({size_t(g.from - 100) / 2, size_t(g.to + 400) / 2});
    // Since pace_rev 6, a course's corners tried faster together (course_corners): first each at its full share, then those turned down
    // at half of it; last the plan with all that were kept, which has to be the quicker over the whole laps too.
    static const bool survey = std::getenv("GT3R_PACE_SURVEY") != nullptr;
    std::vector<CornerTrial> corners;
    if (s.entries[i].pace_rev >= 6 && !survey && pushes.empty() && (!pace_sharp(car) || sharp == 0))
        for (const PacePush& g : course_corners(pr.course().road_hash)) corners.emplace_back(g, n);
    std::vector<size_t> batch;      // (the corners in this trial)
    std::vector<u8> tried(corners.size(), 0); // (rounds tried)
    bool again = false;             // (the check to be driven once more, with fewer)
    int checks = 0;
    int phase = 0;                  // (0 not begun, 1 trying, 2 the last check, 3 done)
    PaceProfile before;             // (the plan before any)
    int trial_steps = 0, best_steps = 0, trial_off = 0, best_off = 0;
    std::vector<u8> off_at(n, 0), best_off_at(n, 0);
    static const bool log = std::getenv("GT3R_PACE_LOG") != nullptr;
    const int most = std::getenv("GT3R_PACE_LAPS") ? std::atoi(std::getenv("GT3R_PACE_LAPS")) : 12;
    // (since pace_rev 6 up to three hours of driving, not one, so a four-minute lap's trials finish; not the Nordschleife's, too slow to load)
    const u32 longest = 60u * 60u * 60u * (survey ? 8 : s.entries[i].pace_rev >= 6 && path.p.size() < 8000 ? 3 : 1);
    for (u32 k = 0; k < longest; ++k) {
        pr.step(pads);
        if (lap_now) lap_now->store(done + 1, std::memory_order_relaxed);
        const Car& c = pr.cars()[0];
        for (Section& e : sections) {
            if (trial_laps < 0) break;
            if (F() < st->used[e.to]) e.in = false; // (`used`: driven this lap)
            else if (F() < st->used[e.from]) e.in = true;
            if (e.in) ++e.laps[trial_laps];
        }
        if (trial_laps >= 0 && st->idx >= 0)
            for (CornerTrial& e : corners) e.step(size_t(st->idx), trial_laps, n);
        if (c.laps == lap) continue;
        lap = c.laps;
        const double secs = (k - lap_start) / 60.0;
        int over = 0;
        for (u8 f : st->seen) over += f & 1;
        // (the first lap starts from the grid and the second from a standing start's speed: not scored)
        // (nor the lap in which the second part's plan came in)
        double score = secs + 0.1 * over;
        for (s8 h : st->hit) score += h == 2 || h == -2 ? 0.02 : 0.0;
        if (trial_laps >= 0) {
            trial_score += secs + 0.02 * over;
            for (s8 h : st->hit) trial_score += h == 2 || h == -2 ? 0.02 : 0.0;
            trial_steps += int(k - lap_start);
            for (size_t j = 0; j < st->hit.size(); ++j)
                if (st->hit[j] == 2 || st->hit[j] == -2) ++off_at[j], ++trial_off;
            std::fill(st->hit.begin(), st->hit.end(), s8(0));
            std::fill(st->seen.begin(), st->seen.end(), u8(0));
            std::fill(st->used.begin(), st->used.end(), F());
            st->why = {};
            lap_start = k, ++done;
            if (log) std::fprintf(stderr, "pace practice car %zu trial %zu: %.2f s, %d points over\n", i, trial, secs, over);
            if (++trial_laps < 2) continue;
            bool take = trial_score < trial_best;
            if (pushed != 0) {
                // (quicker by a step a lap, and its centre no nearer than 1.5 m to a wall there and over the next 100 m, or than it was)
                const Section& e = sections[pushed - 1];
                take = e.laps[0] + e.laps[1] + 2 <= e.best;
                const PacePush& g = pushes[pushed - 1];
                for (size_t j = size_t(g.from / 2); take && j < n && int(j) * 2 <= g.to + 100; ++j)
                    for (int side = 0; side < 2; ++side) {
                        const PacePoint& q = path.p[j];
                        const F now = side == 0 ? q.wall_l - st->ran[j] : q.wall_r + st->ran[j];
                        const F was = side == 0 ? q.wall_l - best.ran[j] : q.wall_r + best.ran[j];
                        if (now < ee::min(was - F(0.35f), F(1.5f))) take = false;
                    }
            }
            // The corners tried: each kept when quicker by a step a lap, no more off the road, and no nearer a wall (as above).
            const auto off_in = [&](const std::vector<u8>& o, const PacePush& g) {
                int c = 0;
                for (int at = g.from; at <= g.to + 100; at += 2) c += o[size_t(at / 2) % n];
                return c;
            };
            if (phase == 1) {
                take = false;
                PaceProfile next = best;
                std::vector<size_t> kept, turned;
                for (size_t b : batch) {
                    CornerTrial& e = corners[b];
                    bool ok = e.steps + 2 <= e.base && off_in(off_at, e.g) <= off_in(best_off_at, e.g);
                    float near = 99.0f, near_was = 99.0f, moved = 0.0f;
                    for (int at = e.g.from; at <= e.g.to + 100; at += 2) {
                        const size_t j = size_t(at / 2) % n;
                        const PacePoint& q = path.p[j];
                        for (int side = 0; side < 2; ++side) {
                            const F now = side == 0 ? q.wall_l - st->ran[j] : q.wall_r + st->ran[j];
                            const F was = side == 0 ? q.wall_l - best.ran[j] : q.wall_r + best.ran[j];
                            if (now < ee::min(was - F(0.35f), F(1.5f))) ok = false;
                            near = std::min(near, now.host()), near_was = std::min(near_was, was.host());
                        }
                        moved = std::max(moved, std::fabs((st->ran[j] - best.ran[j]).host()));
                    }
                    if (moved > 3.0f) ok = false; // (another way round, not the same corner faster)
                    if (log)
                        std::fprintf(stderr, "CORNER car %zu %d-%d v %.1f x%.3f steps %d was %d off %d was %d wall %.2f was %.2f moved %.2f %s\n", i, e.g.from, e.g.to,
                                     best.v[size_t((e.g.from + e.g.to) / 4) % n].host() * 3.6f, e.g.by, e.steps, e.base, off_in(off_at, e.g), off_in(best_off_at, e.g),
                                     near, near_was, moved, ok ? "KEPT" : "-");
                    if (survey) continue;
                    if (!ok) {
                        turned.push_back(b);
                        continue;
                    }
                    kept.push_back(b), e.taken = true;
                    const PaceProfile& t = tops[trial].second;
                    if (next.ease.empty()) next.ease.assign(n, F());
                    for (size_t j = size_t(e.g.from / 2); j < n && int(j) * 2 <= e.g.to; ++j) next.scale[j] = t.scale[j], next.ease[j] = t.ease[j];
                    for (size_t j = size_t(e.g.from / 2); j <= size_t(e.g.to / 2) + 50; ++j) next.ran[j % n] = st->ran[j % n], best_off_at[j % n] = off_at[j % n];
                }
                if (!kept.empty()) {
                    pace_speeds(path, next, top);
                    best = next;
                    // (a stretch that shares road with a corner kept is measured anew, unless one turned down lies in it too)
                    for (CornerTrial& e : corners) {
                        const auto in = [&](const std::vector<size_t>& of) { return std::any_of(of.begin(), of.end(), [&](size_t b) { return e.overlaps(corners[b], n); }); };
                        if (in(kept) && !in(turned)) e.base = e.steps;
                    }
                }
            } else if (phase == 2) {
                take = again = false;
                if (trial_steps < best_steps && trial_off <= best_off + 2) best.ran = st->ran;
                else {
                    // (not together: without those whose stretch is no quicker than at first, or the least of them; twice, then none)
                    best = before;
                    CornerTrial* least = nullptr;
                    bool any = false;
                    for (CornerTrial& e : corners)
                        if (e.taken && (!least || e.steps - e.first > least->steps - least->first)) least = &e;
                    for (CornerTrial& e : corners) {
                        if (!e.taken) continue;
                        if (&e == least || e.steps >= e.first) e.taken = false;
                        any |= e.taken;
                    }
                    again = any && ++checks < 3;
                }
                if (log) std::fprintf(stderr, "CORNERS car %zu: two laps %d steps, were %d, off %d were %d\n", i, trial_steps, best_steps, trial_off, best_off);
                phase = again ? 2 : 3;
            }
            if (take) {
                best_steps = trial_steps, best_off = trial_off, best_off_at = off_at;
                for (CornerTrial& e : corners) e.base = e.first = e.steps;
                trial_best = trial_score, best = tops[trial].second, best.ran = st->ran;
                for (Section& e : sections) e.best = e.laps[0] + e.laps[1];
            }
            for (Section& e : sections) e.laps[0] = e.laps[1] = 0, e.in = false;
            for (CornerTrial& e : corners) e.steps = 0;
            trial_steps = trial_off = 0;
            std::fill(off_at.begin(), off_at.end(), u8(0));
            if (++trial == tops.size()) {
                const bool wide = pushed == 0 && best.wide_exit == 0 && trial <= 4;
                if (!wide && pushed == pushes.size()) {
                    if (phase == 0) {
                        if (survey) {
                            // (dev: every corner at three shares, each on the plan as it is, which is driven once more to measure it)
                            for (float by : {1.05f, 1.1f, 1.2f})
                                for (PacePush g : plan_corners(path, best)) g.by = by, corners.emplace_back(g, n);
                            tried.assign(corners.size(), 0);
                            if (!corners.empty()) {
                                phase = -1;
                                tops.push_back({0.0, best});
                                trial_best = 1e30;
                                *prof = best, trial_laps = 0, trial_score = 0;
                                continue;
                            }
                        }
                        before = best;
                    }
                    if (phase == -1) phase = 0;
                    if (phase <= 1) {
                        batch.clear();
                        for (u8 round = 0; round < (survey ? 1 : 2) && batch.empty(); ++round)
                            for (size_t b = 0; b < corners.size(); ++b) {
                                CornerTrial& e = corners[b];
                                if (tried[b] != round || e.taken) continue;
                                if (std::any_of(batch.begin(), batch.end(), [&](size_t o) { return corners[o].overlaps(e, n); })) continue;
                                if (round == 1) e.g.by = 1.0f + (e.g.by - 1.0f) * 0.5f, e.g.ease *= 0.5f;
                                batch.push_back(b);
                            }
                        for (size_t b : batch) ++tried[b];
                        phase = !batch.empty() ? 1 : !survey && std::any_of(corners.begin(), corners.end(), [](const CornerTrial& e) { return e.taken; }) ? 2 : 3;
                    }
                    if (phase == 3) break;
                    PaceProfile next = best;
                    if (again) {
                        next.ease.assign(n, F());
                        for (const CornerTrial& e : corners)
                            for (size_t j = size_t(e.g.from / 2); e.taken && j < n && int(j) * 2 <= e.g.to; ++j) next.scale[j] = next.scale[j] * F(e.g.by), next.ease[j] = F(e.g.ease);
                        pace_speeds(path, next, top);
                        best = next;
                    } else if (phase == 1) {
                        if (next.ease.empty()) next.ease.assign(n, F());
                        for (size_t b : batch) {
                            const PacePush& g = corners[b].g;
                            for (size_t j = size_t(g.from / 2); j < n && int(j) * 2 <= g.to; ++j) next.scale[j] = next.scale[j] * F(g.by), next.ease[j] = F(g.ease);
                        }
                        pace_speeds(path, next, top);
                    }
                    tops.push_back({0.0, next});
                    *prof = next, trial_laps = 0, trial_score = 0;
                    continue;
                }
                tops.push_back({0.0, best}); // (last, the best of them running wide onto the long straights)
                PaceProfile& next = tops.back().second;
                if (wide) next.wide_exit = 1;
                else {
                    const PacePush& g = pushes[pushed++];
                    if (next.ease.empty()) next.ease.assign(n, F());
                    for (size_t j = 0; j < n; ++j)
                        if (const int at = int(j) * 2; g.from <= at && at <= g.to) next.scale[j] = next.scale[j] * F(g.by), next.ease[j] = F(g.ease);
                    pace_speeds(path, next, top);
                }
            }
            *prof = tops[trial].second, trial_laps = 0, trial_score = 0;
            continue;
        }
        if (keeps_off && done >= 2 && (part2 < 0 || done > part2)) {
            const auto at = std::find_if(tops.begin(), tops.end(), [&](const auto& t) { return score < t.first; });
            if (at != tops.end() || tops.size() < 3) tops.insert(at, {score, *prof});
            if (tops.size() > 3) tops.pop_back();
        }
        if (done >= 2 && (part2 < 0 || done > part2) && score < best_score) best_score = score, best = *prof, best_hit = st->hit;
        if (keeps_off && part2 < 0) std::fill(st->hit.begin(), st->hit.end(), s8(0));
        pace_learn(path, *prof, *st, top);
        if (log)
            std::fprintf(stderr, "pace practice car %zu lap %d: %.2f s, %d points over (wide %d off %d rear %d front %d wall %d brake %d)\n",
                         i, done + 1, secs, over, st->why[0], st->why[1], st->why[2], st->why[3], st->why[4], st->why[5]);
        st->why = {};
        lap_start = k;
        ++done;
        clean = over == 0 ? clean + 1 : 0;
        if (part2 >= 0 ? done >= part2 + 9 || (clean >= 2 && done >= part2 + 4) : (clean >= 2 && done >= 4) || done >= most) {
            if (!keeps_off || tops.empty()) break;
            if (part2 >= 0 || !course_keeps_off(pr.course().road_hash) || std::all_of(best_hit.begin(), best_hit.end(), [](s8 h) { return h == 0; })) {
                PaceProfile eased = tops[0].second;
                for (F& v : eased.scale) v = v * F(0.985f);
                pace_speeds(path, eased, top);
                tops.push_back({0.0, std::move(eased)});
                *prof = tops[0].second, trial_laps = 0;
                std::fill(st->hit.begin(), st->hit.end(), s8(0));
                continue;
            }
            part2 = done, clean = 0;
            *prof = best;
            prof->aim.assign(n, F());
            st->hit = best_hit;
            pace_keep_off(path, *prof, *st);
        }
    }
    if (best_score < 1e29) *prof = best;
    if (std::any_of(corners.begin(), corners.end(), [](const CornerTrial& e) { return e.taken; })) pace_pack_plan(path, *prof, top);
    if (result) *result = trial_best;
    return prof;
}

// Since pace_rev 2 a car on formula tyres practises again with the sharper steering, both ways
// (PaceProfile::sharp); the quickest plan is kept, the plain one unless another is 0.2 % quicker.
std::shared_ptr<const PaceProfile> pace_practice(const RaceSetup& s, size_t i, u64 road_hash, const PacePath& path, const Car& car,
                                                std::atomic<int>* lap_now) {
    if (s.entries[i].pace_rev < 2 || !pace_sharp(car) || !course_sharp(road_hash)) return pace_practice_one(s, i, path, car, lap_now, 0, nullptr);
    double t[3] = {1e30, 1e30, 1e30};
    std::shared_ptr<const PaceProfile> plan[3];
    for (u8 k = 0; k < 3; ++k) plan[k] = pace_practice_one(s, i, path, car, lap_now, k, &t[k]);
    if (std::getenv("GT3R_PACE_LOG"))
        std::fprintf(stderr, "pace practice car %zu: two laps %.2f s, with the sharper steering %.2f and %.2f s\n", i, t[0], t[1], t[2]);
    const size_t q = t[2] < t[1] ? 2 : 1;
    return t[q] < t[0] * 0.998 ? plan[q] : plan[0];
}

} // namespace

void ExactRace::pace_setup(const RaceSetup& s) {
    if (s.pace) {
        pace_ = s.pace;
        pace_cars_.assign(cars_.size(), {});
        return;
    }
    bool any = false;
    for (const StartEntry& e : s.entries) any = any || e.pace_pm != 0;
    if (!any || category_ == 2) return; // (dirt: GT3's driver, which lets the car slide)
    auto sh = std::make_shared<PaceShared>();
    sh->full_grid = full_grid_;
    sh->wall_guard = std::any_of(s.entries.begin(), s.entries.end(), [](const StartEntry& e) { return e.pace_rev >= 5; });
    sh->same_spot = std::any_of(s.entries.begin(), s.entries.end(), [](const StartEntry& e) { return e.pace_rev >= 7; });
    {
        const char* clear = std::getenv("GT3R_PACE_CLEAR");
        const char* edge = std::getenv("GT3R_PACE_EDGE");
        // Since StartEntry::pace_rev 1: the tight corners' line solved three times over, but for the courses it did not suit.
        const bool rev1 = std::any_of(s.entries.begin(), s.entries.end(), [](const StartEntry& e) { return e.pace_rev != 0; });
        const bool rev3 = std::any_of(s.entries.begin(), s.entries.end(), [](const StartEntry& e) { return e.pace_rev >= 3; });
        // Since 4: a downloaded course that says so keeps its own line (its maker knows the track's limits; the road's data may not).
        const bool given = course_->pace_given && std::any_of(s.entries.begin(), s.entries.end(), [](const StartEntry& e) { return e.pace_rev >= 4; });
        int passes = given ? 0 : rev1 ? course_passes(course_->road_hash) : 1;
        if (const char* e = std::getenv("GT3R_PACE_PASSES")) passes = std::atoi(e); // (dev)
        if (std::getenv("GT3R_PACE_LOG")) std::fprintf(stderr, "pace: road 0x%016llx, %d passes\n", (unsigned long long)course_->road_hash, passes);
        const char* line = std::getenv("GT3R_PACE_LINE"); // (dev: 0 = the main line as it is)
        const bool own = !(line && line[0] == '0');
        const F off_walls = F(float(2.3 * (clear ? std::atof(clear) : 1.0)));
        const F margin = F(float(edge ? std::atof(edge) : course_->pace_edge > 0 ? course_->pace_edge : course_edge(course_->file_hash)));
        // The last race's line, kept while its course is (a rebuild of a race would work out the same one again).
        static std::mutex kept_m;
        static std::weak_ptr<const RaceCourse> kept_course;
        static std::tuple<u32, u32, bool, int, bool> kept_how;
        static PacePath kept_path;
        const std::tuple<u32, u32, bool, int, bool> how{off_walls.bits, margin.bits, own, passes, rev3};
        std::lock_guard<std::mutex> lock(kept_m);
        if (kept_course.lock() != course_ || kept_how != how) {
            kept_path = pace_path(course_->ai, course_->road.walls, off_walls, own ? course_->query.get() : nullptr, margin, passes,
                                  rev3 ? course_nudges(course_->road_hash) : std::vector<PaceNudge>());
            kept_course = course_, kept_how = how;
        }
        sh->path = kept_path;
    }
    if (!sh->path.ok()) return;
    if (const char* f = std::getenv("GT3R_PACE_PATH"))
        if (FILE* o = std::fopen(f, "w")) {
            std::fprintf(o, "i,x,y,len,kappa,room_l,room_r\n");
            for (size_t i = 0; i < sh->path.p.size(); ++i) {
                const PacePoint& q = sh->path.p[i];
                std::fprintf(o, "%zu,%.3f,%.3f,%.3f,%.5f,%.2f,%.2f\n", i, q.x.host(), q.y.host(), q.len.host(), q.kappa.host(), q.room_l.host(), q.room_r.host());
            }
            std::fclose(o);
        }
    const size_t n = cars_.size();
    sh->cars.resize(n);
    sh->level.assign(n, 3);
    for (size_t i = 0; i < n; ++i) sh->level[i] = std::min<u8>(s.entries[i].pace_level, 3);
    std::vector<size_t> learned;
    std::vector<std::shared_ptr<const PaceProfile>> limit(n); // the car's plan at its limit, as practice found it
    // the plans practised earlier this run (practice_cache), and the cars still to practise (each distinct car the AI drives)
    PracticeCache& cache = practice_cache();
    const std::string course_key = path_key(sh->path);
    std::vector<std::string> keys(n);
    std::vector<size_t> todo; // (the cars to practise)
    PaceProgress progress;
    {
        std::lock_guard<std::mutex> lock(cache.m);
        if (cache.course != course_key) cache.course = course_key, cache.plans.clear();
        std::vector<size_t> distinct;
        for (size_t i = 0; i < n; ++i) {
            if (cars_[i].control == 0 || s.entries[i].pace_pm == 0) continue;
            bool seen = false;
            for (size_t j : distinct) seen = seen || same_car(s.entries[i], s.entries[j]);
            if (seen) continue;
            distinct.push_back(i);
            keys[i] = practice_key(practice_setup(s, i));
            if (auto it = cache.plans.find(keys[i]); it != cache.plans.end()) limit[i] = it->second, learned.push_back(i);
            else todo.push_back(i);
        }
        progress.total = int(todo.size());
        progress.cars = int(n);
        for (size_t i = 0; i < n && progress.grid < 0; ++i)
            if (cars_[i].control == 0) progress.grid = int(s.entries[i].grid_slot);
    }
    // The practices, several at once (each car alone on its own copy of the race, so each plan is the one practising it
    // alone gives: the race is the same whatever the threads). The hook is called on this thread while they run.
    if (!todo.empty()) {
        const char* env = std::getenv("GT3R_PACE_THREADS");
        const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
        const size_t workers = std::min<size_t>(todo.size(), env ? size_t(std::max(1, std::atoi(env))) : std::clamp<size_t>(hw - 1, 1, 8));
        std::vector<std::shared_ptr<const PaceProfile>> got(todo.size());
        std::vector<std::atomic<int>> lap(todo.size());
        std::vector<std::atomic<int>> running(todo.size()); // (1 while it practises)
        for (size_t k = 0; k < todo.size(); ++k) lap[k] = 0, running[k] = 0;
        std::atomic<size_t> next{0};
        std::atomic<int> finished{0};
        std::mutex m;
        std::condition_variable cv;
        std::exception_ptr failed;
        auto work = [&] {
            for (size_t k; (k = next.fetch_add(1)) < todo.size();) {
                running[k] = 1;
                try {
                    got[k] = pace_practice(s, todo[k], course_->road_hash, sh->path, cars_[todo[k]], &lap[k]);
                } catch (...) {
                    std::lock_guard<std::mutex> lock(m);
                    if (!failed) failed = std::current_exception();
                }
                running[k] = 0;
                {
                    std::lock_guard<std::mutex> lock(m);
                    ++finished;
                }
                cv.notify_one();
            }
        };
        std::vector<std::thread> pool;
        for (size_t w = 0; w < workers && workers > 1; ++w) pool.emplace_back(work); // (this thread draws the progress)
        if (workers == 1) work();
        else {
            std::unique_lock<std::mutex> lock(m);
            while (finished.load() < int(todo.size())) {
                progress.done = finished.load(), progress.entry = -1, progress.lap = 0;
                for (size_t k = 0; k < todo.size() && progress.entry < 0; ++k)
                    if (running[k]) progress.entry = int(todo[k]), progress.lap = lap[k];
                if (g_pace_progress) {
                    lock.unlock();
                    g_pace_progress(progress);
                    lock.lock();
                }
                cv.wait_for(lock, std::chrono::milliseconds(30));
            }
        }
        for (std::thread& th : pool) th.join();
        if (failed) std::rethrow_exception(failed);
        progress.done = int(todo.size());
        std::lock_guard<std::mutex> lock(cache.m);
        for (size_t k = 0; k < todo.size(); ++k) {
            limit[todo[k]] = got[k], learned.push_back(todo[k]);
            if (cache.course == course_key) cache.plans[keys[todo[k]]] = got[k];
        }
    }
    for (size_t i = 0; i < n; ++i) {
        const u16 pm = s.entries[i].pace_pm;
        if (cars_[i].control == 0 || pm == 0) continue; // (a player's)
        for (size_t j : learned)
            if (same_car(s.entries[i], s.entries[j])) {
                limit[i] = limit[j];
                break;
            }
        // its pace: the corners' speeds and the braking at that share of the limit (a car with the same share shares it)
        for (size_t j = 0; j < i; ++j)
            if (limit[j] == limit[i] && s.entries[j].pace_pm == pm && sh->cars[j]) {
                sh->cars[i] = sh->cars[j];
                break;
            }
        if (sh->cars[i]) continue;
        if (pm == 1000 && !sh->wall_guard) {
            sh->cars[i] = limit[i];
            continue;
        }
        auto p = std::make_shared<PaceProfile>(*limit[i]);
        if (sh->wall_guard) {
            // (a car on formula tyres loses more by it than it saves: as before)
            if (pace_sharp(cars_[i])) p->ran.clear();
            else pace_wall_room(sh->path, *p);
        }
        if (pm == 1000) {
            sh->cars[i] = p;
            continue;
        }
        const F share = ee::int_to_f(pm) / F(1000.0f);
        for (F& v : p->scale) v = v * share;
        p->brake_scale = p->brake_scale * share;
        pace_speeds(sh->path, *p, cars_[i].p.top_speed);
        if (!p->pack_v.empty()) pace_pack_plan(sh->path, *p, cars_[i].p.top_speed);
        sh->cars[i] = p;
    }
    if (g_pace_progress && progress.total > 0) progress.entry = -1, progress.lap = 0, g_pace_progress(progress);
    pace_ = sh;
    pace_cars_.assign(n, {});
}

void ExactRace::start_countdown() { info_.start = 1; }

void ExactRace::set_start_count(s32 n) { info_.start_count = n; }

void ExactRace::set_start_type(s32 t) { info_.start_type = t, flow_in_.start_type = t; }

void ExactRace::set_flow_byte(u8 b) { flow_byte_ = b, flow_in_.flow = b, pit_in_.config = b; }

void ExactRace::set_logger_input(int i, u32 frame, bool relative) {
    if (u32(i) >= kMaxCars) return;
    flow_in_.logger_frame[size_t(i)] = frame, flow_in_.logger_relative[size_t(i)] = relative;
}

void race_info_frame(RaceInfoStart& info, std::vector<RaceEvent>& events, int steps) {
    if (info.start != 0) {
        info.start = 0;
        switch (info.start_type) {
        case -1: // 0x17A6BC
            events.push_back(post(0x14, 0x14, 0));
            info.seconds = 0;
            break;
        case 0: // 0x17A638
            if (info.seconds != 0) events.push_back(post(2, 0, 0));
            break;
        case 1: // 0x17A65C
            info.seconds = 4;
            events.push_back(post(2, 0, 0)), events.push_back(post(0x14, 0x1B, 0));
            break;
        case 2: // 0x17A68C
            info.seconds = 10;
            events.push_back(post(2, 0, 0)), events.push_back(post(0x14, 0x12, 0));
            break;
        case 3: info.seconds = 0; break; // 0x17A6D0
        default: break;
        }
        info.start_count = steps * info.seconds;
    }
    if (info.start_count != 0) {
        if (--info.start_count == 0) events.push_back(post(4, 0, 0));
    } else if (info.timer_on != 0 && --info.timer == 0) {
        info.timer_on = 0;
        events.push_back(post(7, 0, 0));
    }
}

// 0x1E8730: each body's committed state from its car (position, velocity, heading, yaw rate) and its road segment hint.
void ExactRace::copy_in() {
    for (size_t i = 0; i < cars_.size(); ++i) {
        cx::Body& b = bodies_[i];
        const Car& c = cars_[i];
        b.cx = c.pos.x, b.cy = c.pos.y, b.cz = c.pos.z;
        b.cvx = c.vel.x, b.cvy = c.vel.y, b.cvz = c.vel.z;
        b.hint = c.road_seg;
        b.ch = c.heading, b.cw = c.yaw_rate;
    }
}

// Phase 10, the conductor's virtual 12 (0x1F3918 / 0x1F3950): the copy-in, the step (all bodies, or each body against the
// walls), the copy-out 0x1E8828; each response's report to the race (0x1DFEB8: the conductor's virtual 41, the car's hit
// record), in the order the step made them. The impact effects (0x1FB890) write the car's rumble strength. The step's second
// entry mode runs 0x1F3950 for the bodies from `first` (1).
void ExactRace::collide(size_t first) {
    const size_t n = cars_.size();
    copy_in();
    for (size_t i = 0; i < n; ++i) {
        cx::Body& b = bodies_[i];
        Car& c = cars_[i];
        b.dt_in = c.dt, b.steer = c.steer_pct, b.ghost = c.ghost != 0, b.control = c.control;
        b.rumble = &c.hit_rumble;
    }
    // Posed cars: the body starts back along the posed motion (the pose is the end of this step) from its own outline, with
    // none of last step's contact flags.
    for (size_t i = 0; i < n; ++i) {
        if (!posed_[i]) continue;
        cx::Body& b = bodies_[i];
        const Car& c = cars_[i];
        b.cx = c.pos.x - (c.vel.x * c.dt), b.cy = c.pos.y - (c.vel.y * c.dt), b.cz = c.pos.z - (c.vel.z * c.dt);
        b.ch = c.heading - (c.yaw_rate * c.dt);
        b.have_points = false;
        for (cx::Point& q : b.p) q.flags = 0;
    }
    static thread_local cx::Trace trace;
    trace.clear();
    if (first == 0 && all_bodies(kind_)) cx::step_all(bodies_, &trace);
    else
        for (size_t i = first; i < n; ++i) cx::step_walls(bodies_, int(i), &trace);
    for (size_t i = 0; i < n; ++i) {
        cx::Body& b = bodies_[i];
        Car& c = cars_[i];
        b.rumble = nullptr;
        hit_[i] = b.wall_hit || b.car_hit;
        hit_43c_[i] = b.wall_hit;
        if (posed_[i]) continue; // its record keeps the pose: its owner's machine answers its hits
        c.pos = {b.cx, b.cy, b.cz};
        c.vel = {b.cvx, b.cvy, b.cvz};
        c.heading = b.ch, c.yaw_rate = b.cw;
    }
    auto report = [&](int car, s32 kind, s32 part, F x) {
        hits_.push_back({car, kind, part, x});
        Car& c = cars_[size_t(car)];
        hit_mood(c, race_.later.moods, kind, part); // (the later builds' special car 1)
        hit_course_out(c, kind_, kind, x);
        hit_record(c, kind, part, x);
    };
    for (const cx::Response& r : trace) {
        switch (r.kind) {
        case cx::Response::Point: report(r.body, 0, r.feature, r.mag); break;      // 0x1FE100
        case cx::Response::Corner: report(r.body, 0, r.feature + 8, r.mag); break; // 0x1FE578
        case cx::Response::Car: {                                                 // 0x1FC5C0: |j| / 15000 to both
            const F s = r.mag / F::raw(0x466A6000);
            report(r.body, 1, r.feature + 8, s);
            report(r.other, 1, r.vertex, s);
            // The impulse on the struck body is -|j| along its edge's outward normal (pair_impulse: j n with j < 0 for a
            // vertex moving in), the striking body's the opposite.
            car_contacts_.push_back({r.body, r.other, float(r.x), float(r.y), float(-r.j * r.nx), float(-r.j * r.ny)});
            break;
        }
        }
    }
}

// 0x1DF150 hands car i's four requests to the course's tyre effect emitter 0x1A46C8 (0x18FDE0): a particle when the surface's
// effect kind is on (Env0 +0x4DC at least 0.01) and the wheel emits more than 0.001, with six draws of the VU0 random register.
// The later builds' (Concept 2002 Tokyo-Geneva Europe 0x1ED4B8) then hand a wheel on ground with flag 0x20 to the particle
// manager's leaf maker (0x18E5C0 -> Rule::Leaves) with the car's velocity, wheel by wheel after its smoke.
void ExactRace::emit(int i, const ChassisOutputs& out) {
    if (!effects_) return;
    const Vec3 vel = course_velocity(cars_[size_t(i)]);
    for (const TyreEffect& q : out.effects) {
        smoke(i, q);
        if (q.ground_flags & 0x20) sparks_.leaf(q, vel, rng_);
    }
}

void ExactRace::smoke(int i, const TyreEffect& q) {
    const std::vector<u8>& env = course_->env;
    const u32 kind = effect_kinds_[u32(q.surface) & 15]; // (below 16: RaceCourse::load)
    const u32 base = 0x44 * kind;                        // (in the course's Env0: the race's construction)
    if (env_f(env, base + 0x4DC) < F::raw(0x3C23D70A)) return; // 0x34FEF4: 0.01
    F e = q.smoke_emit;
    if (e <= F::raw(0x3A83126F)) return; // 0x34FEF8: 0.001
    SmokeParticle p;
    p.car = i, p.wheel = q.wheel;
    F r = vu0_random(rng_);
    s32 cls = ee::to_int(r * F::raw(0x41000000));
    if (!(cls < 8)) cls = 7;
    p.size_class = u8(cls);
    e = e * effect_scales_[size_t(cls)];
    if (q.wheel & 1) p.size_class = u8(cls | 0x20);
    p.kind = u8(kind);
    const F g = env_f(env, 0x910);
    F a = q.attr_a * (kOne - g);
    a = a + g;
    p.colour = pack_colour(env_f(env, base + 0x4D0) * a, env_f(env, base + 0x4D4) * a, env_f(env, base + 0x4D8) * a, kZero,
                           F::raw(0x43000000));
    p.emit = e;
    p.size = env_f(env, base + 0x4E0) * e;
    r = vu0_random(rng_);
    p.growth = env_f(env, base + 0x4E8) * (((r - F::raw(0x3E4CCCCD)) * F::raw(0x3E99999A)) + kOne); // 0x34FEFC / 0x34FF00
    r = vu0_random(rng_);
    p.angle = r * F::raw(0x43B40000);
    p.x10 = e + ((kOne - e) * env_f(env, base + 0x500));
    r = vu0_random(rng_);
    const u32 count = rd32(ByteSpan(env.data(), env.size()), base + 0x510);
    F cf;
    if (s32(count) >= 0) cf = ee::int_to_f(s32(count));
    else {
        cf = ee::int_to_f(s32((count >> 1) | (count & 1)));
        cf = cf + cf;
    }
    F life = (r * (cf + F::raw(0x3E4CCCCD))) + kOne; // 0x34FF04: 0.2
    if (F::raw(0x437F0000) <= life) life = F::raw(0x437F0000);
    p.life = s16(ee::to_int(life * F::raw(0x43800000)));
    r = vu0_random(rng_);
    p.x1f = u8(ee::to_int(r * F::raw(0x42800000)));
    r = vu0_random(rng_);
    p.x1e = u8(ee::to_int((((r - kHalf) * F::raw(0x3E4CCCCD)) + kOne) * F::raw(0x43000000)));
    p.x = q.x, p.h = q.h, p.z = q.z;
    p.normal = q.normal, p.plane_d = q.plane_d;
    p.ground = (-(((q.normal.x * q.x) + (q.normal.z * q.z)) + q.plane_d)) / q.normal.y;
    particles_.push_back(p);
}

// The step after phase 13 (0x1F3DF0 .. 0x1F4254): virtual 13 and each car's race flow over the order (tick_flow; the free run
// ghost's extra step inside), virtual 1 (the sector order's time differences), virtual 14 (race_mode_clock), the gap matrices,
// virtual 3 (the ranking), the rubber band. The second entry mode: the race flow from the order's position 1, the rubber band.
void ExactRace::flow_after(AiPlan& plan, std::span<const PadFrame> pads, int mode) {
    const size_t n = cars_.size();
    // The free run's lap handlers read the recorders as phase 3 left them, the data logger the devices' frames (RaceInput +0xFC:
    // its recorder's count; its table counts from its first entry's in mode 2, +0xC8).
    if (rec_) {
        flow_in_.recorder = rec_->inputs(flow_in_.behaviour);
        flow_in_.logger_frame[0] = rec_->player.rec.count, flow_in_.logger_relative[0] = rec_->player.mode == 2;
        if (ghost_car_ > 0 && ghost_car_ < 8)
            flow_in_.logger_frame[size_t(ghost_car_)] = rec_->ghost.rec.count, flow_in_.logger_relative[size_t(ghost_car_)] = rec_->ghost.mode == 2;
    }
    FlowStep f;
    f.in = flow_in_;
    f.flow = &flow_;
    f.order = std::span<const s32>(order_.data(), n);
    f.first = mode != 0 ? 1 : 0;
    f.hit = hit_, f.hit_43c = hit_43c_;
    f.mode_start = mode == 0;
    f.pit = pit_in_;
    f.events = &events_, f.pit_events = &pit_events_;
    f.ghost_step = [this, pads] {
        std::array<PadFrame, kMaxCars> p{};
        for (size_t i = 0; i < pads.size() && i < kMaxCars; ++i) p[i] = pads[i];
        const std::span<PadFrame> frames(p.data(), cars_.size());
        if (nested_pads_) nested_pads_(frames);
        apply_recorder_events(); // (the ghost's restart before the step runs for it)
        run(frames, 1);
    };
    f.save_body = [this](int k, Snapshot& s) {
        if (size_t(k) >= bodies_.size()) return;
        s.body = bodies_[size_t(k)].p, s.has_body = true;
    };
    f.restore_body = [this](int k, const Snapshot& s) { restore_body(k, s); };
    tick_flow(cars_, f, plan);
    apply_recorder_events();
    if (mode == 0) {
        f.pit.flow = &f.in;
        f.pit.clock = flow_.clock;
        RaceFlowHooks hooks;
        hooks.rolling_handback = [&](Car& c) { pit_exit(c, plan); };
        hooks.finish_drive = [&](Car& c, int, int m) { end_of_run_drive(c, m, f.pit, plan); };
        hooks.ai_takeover = [&](Car& c, int) { plan.replan(c); };
        hooks.drive_on = [&](Car& c, int) { exact::drive_on(c, plan); };
        hooks.stop_drive = [&](Car& c, int) { stop_lap(c, plan); };
        hooks.save_body = f.save_body;
        race_mode_display(cars_, f.in, flow_, events_);
        race_mode_clock(cars_, f.in, flow_, events_, hooks);
        gap_matrix(cars_, pit_in_.lap, gaps_);
        race_ranking(cars_, order_, kind_);
    }
    rubber_band(cars_, std::span<const s32>(order_.data(), n), band_mode_, band_, pit_in_.lap, band_cap_);
}

void ExactRace::step(std::span<const PadFrame> pads) {
    events_.clear(), pit_events_.clear(), hits_.clear(), particles_.clear(), car_contacts_.clear(), flow_.recorder.clear();
    rec_applied_ = 0;
    race_info_frame(info_, events_, steps_per_second(data_->behaviour()));
    run(pads, 0);
    tire_plan_step();
    if (day_traffic_) day_step();
    rng_step_ = rng_;
    spark_frame();
}

// RacePS2Base::vf30 after the race step: every car's bursts (0x1779D8 -> 0x1AADD0; each entry's model is loaded, its +0x18BC
// set), in race order; then RacePS2Base::vf29's update of the sparks (0x19F698, dt 1/60: 0x34FCD8), after the cars' animators,
// the flares, the tyre smoke's update and the course's rigid bodies, none of which draws the random register. A posed car
// (online) makes none: its record has no drawn pose of its own. The later builds' update (their RacePS2Base::vf30, a slot
// on) takes the frame's time RaceBase::vf2 passes: 1/60 (2002 Tokyo-Geneva Asia's 0x3C888888), 1/50 on Europe's disc at
// its own 50 steps a second; it updates the leaves too, with or without sparks.
void ExactRace::spark_frame() {
    if (!sparks_on_ && !sparks_.leaves_on()) return;
    for (size_t i = 0; i < cars_.size() && sparks_on_; ++i) {
        const Car& c = cars_[i];
        if (posed_[i]) continue;
        sparks_.emit(c, spark_points_[i], *course_->query, draw_mode(c, x70_, ghost_switch_) >= 2, rng_);
    }
    sparks_.update(particle_dt(data_->behaviour()), rng_);
}

void ExactRace::race_step(std::span<const PadFrame> pads) {
    events_.clear(), pit_events_.clear(), hits_.clear(), particles_.clear(), car_contacts_.clear(), flow_.recorder.clear();
    rec_applied_ = 0;
    run(pads, 0);
    tire_plan_step();
}

// Ours (Quick race's pit-stop tyre plan): a stop's tyre change (0x1DD110 in the stop line's hold: every wheel's wear back to
// the fresh value, on the stop line) puts the car on the set its plan gives that stop: the words of its parameter block that
// differ between the set it is on and that one (the tyre records and what the converter derives from them) take the new
// set's values. A stop the plan leaves open, or past its third, keeps the set it is on (fresh, as GT3's).
float tire_load_term(const Params& p) {
    // Phase 13's load term (tire_wear) at each wheel's share of the car's weight and of its axle's downforce at
    // kWearLoadSpeed, summed over an axle's wheel of each axle. (A race car's wide tyres leave its weight alone little
    // over the term's offset; at speed its downforce loads them far more: measured, a field of race and road cars' wear
    // follows this within about 17 % of each car's, the weight alone 32 %.)
    constexpr float kWearLoadSpeed = 60; // m/s
    float u = 0;
    for (size_t a = 0; a < 2; ++a) {
        const float load = p.mass.host() * 9.8f / 4 + p.downforce_coef[a].host() * kWearLoadSpeed * kWearLoadSpeed / 2;
        u += std::max(0.0f, p.wear_load_offset[a].host() + load * p.wear_load_gain[a].host());
    }
    return u;
}

void tune_tires(Params& p, const TireTune& t) {
    if (t.identity()) return;
    float wear = t.wear;
    if (const float u = tire_load_term(p); t.load_ref > 0 && u > 0) wear *= t.load_ref / u;
    for (TireRecord& r : p.tire) {
        r.wear_rate = r.wear_rate * F(wear);
        const float floor = r.mu[11].host();
        for (size_t s = 0; s < r.mu.size(); ++s)
            if (s != 11) r.mu[s] = r.mu[s] * F(t.grip);
        r.mu[11] = F(t.floor > 0 ? t.floor : std::min(1.0f, floor / t.grip));
    }
}

void ExactRace::put_set(Car& c, TirePlan& plan, int to) {
    static_assert(std::is_trivially_copyable_v<Params> && sizeof(Params) % 4 == 0);
    const auto* a = reinterpret_cast<const u32*>(&plan.sets[size_t(plan.on)]);
    const auto* b = reinterpret_cast<const u32*>(&plan.sets[size_t(to)]);
    auto* d = reinterpret_cast<u32*>(&c.p);
    for (size_t w = 0; w < sizeof(Params) / 4; ++w)
        if (a[w] != b[w]) d[w] = b[w];
    plan.on = to;
}

bool ExactRace::fit_tires(int i, int k) {
    if (i < 0 || size_t(i) >= tire_plans_.size() || k < 0 || k > 2) return false;
    TirePlan& plan = tire_plans_[size_t(i)];
    const int to = plan.stop_set[size_t(k)];
    if (to < 0) return false;
    Car& c = cars_[size_t(i)];
    if (to != plan.on) put_set(c, plan, to);
    tyres_start(c, race_.prep.wear);
    plan.used = false;
    return true;
}

bool ExactRace::set_aids(bool asm_on, bool tcs_on) {
    if (day_.empty()) return false;
    cars_[0].p.aids = day_aids_[size_t((asm_on ? 1 : 0) | (tcs_on ? 2 : 0))];
    return true;
}

bool ExactRace::to_pit_box() {
    if (!home_) return false;
    Car& c = cars_[0];
    Car h = *home_;
    // What the car keeps: its tyres' set, its best lap and place, its engine's condition and its dirt.
    h.p = c.p, h.best_lap = c.best_lap, h.rank = c.rank;
    h.odo_carry = c.odo_carry, h.odometer = c.odometer, h.engine_wear = c.engine_wear, h.oil = c.oil, h.dirt = c.dirt;
    h.x408 = c.x408;
    h.pedal_style = c.pedal_style;
    c = h;
    tyres_start(c, race_.prep.wear);
    if (!tire_plans_.empty()) tire_plans_[0].used = false;
    copy_in();
    // (the body's outline from the new place: the old one's would be swept across the course to it, into the walls between)
    cx::Body& b = bodies_[0];
    b.have_points = false;
    for (cx::Point& q : b.p) q.flags = 0;
    gap_matrix(cars_, pit_in_.lap, gaps_);
    return true;
}

// Track Day's traffic: each AI car is asked in now and then (the pit request bit, as worn tyres ask), stands in its box a
// while after its stop, and goes out again. The boxes are shared (five for the AI's cars): one car a box, and only a few in
// at once; a car coming in on worn tyres for a box that is taken sends the car in it out.
void ExactRace::day_step() {
    ++day_steps_;
    const size_t n = cars_.size();
    auto random = [&](u32 lo, u32 hi) { // (its own: the race's register stays the race's)
        day_random_ ^= day_random_ << 13, day_random_ ^= day_random_ >> 17, day_random_ ^= day_random_ << 5;
        return lo + day_random_ % (hi - lo + 1);
    };
    auto inside = [&](size_t i) { return cars_[i].driver_kind >= 2 && cars_[i].driver_kind <= 4; };
    size_t in = 0;
    for (size_t i = 1; i < n; ++i) in += day_[i].in || inside(i) || (cars_[i].x535 & 8);
    const size_t most = std::clamp<size_t>((n + 4) / 6, 1, 4);
    for (size_t i = 1; i < n; ++i) {
        Car& c = cars_[i];
        DayCar& d = day_[i];
        auto box_wanted = [&] { // another car in, or on its way in, to the same box
            for (size_t k = 1; k < n; ++k)
                if (k != i && cars_[k].pit_box == c.pit_box && (day_[k].in || inside(k) || (cars_[k].x535 & 8))) return true;
            return false;
        };
        if (d.in) {
            constexpr u16 kStand = 20; // (on its wheels, before the hold's end)
            if (c.driver_kind == 3 && c.hold != 0 && c.hold < kStand && day_steps_ < d.until && !box_wanted()) c.hold = kStand;
            if (c.driver_kind == 3 && d.until == 0) d.until = day_steps_ + 60 * random(12, 50);
            if (!inside(i) && !(c.x535 & 8)) d.in = false, d.until = 0, d.next = day_steps_ + 60 * random(180, 600);
        } else if (day_steps_ >= d.next) {
            if (in >= most || inside(i) || box_wanted()) {
                d.next = day_steps_ + 60 * random(10, 30);
                continue;
            }
            c.x535 = u8(c.x535 | 8);
            d.in = true, d.until = 0;
            ++in;
        }
    }
}

void ExactRace::tire_plan_step() {
    const F fresh = race_.prep.wear.fresh;
    for (size_t i = 0; i < tire_plans_.size() && i < cars_.size(); ++i) {
        TirePlan& plan = tire_plans_[i];
        if (plan.sets.empty()) continue;
        Car& c = cars_[i];
        bool is_fresh = true;
        for (const Wheel& w : c.w) is_fresh = is_fresh && w.wear == fresh;
        if (plan.used && is_fresh && c.driver_kind == 3) {
            const int k = plan.stops++;
            const int to = k < 3 && !plan.keep ? plan.stop_set[size_t(k)] : -1;
            if (to >= 0 && to != plan.on) put_set(c, plan, to);
        }
        plan.used = !is_fresh;
    }
}

void ExactRace::run(std::span<const PadFrame> pads, int mode) {
    pit_in_.flow = &flow_in_, pit_in_.rules = &cfg_;
    // (the later builds' special car 1: its rival from the pass-by states and the gap matrices the last step left)
    race_.later.pass_by = &pass_.state, race_.later.gaps = &gaps_, race_.later.lap_length = pit_in_.lap;
    flow_in_.start_count = info_.start_count, flow_in_.flow = flow_byte_;
    race_.prep.start_count = info_.start_count;
    // 0x1F39D8 (conductor, mode): the gate over every car, then the cars from `first` (1 in the second entry mode)
    const bool ran = race_flow_gate(cars_, flow_byte_, time_scale_);
    if (mode == 0) ran_ = ran;
    if (ran) {
        const size_t n = cars_.size(), first = mode != 0 ? 1 : 0;
        std::vector<CarInputs>& in = inputs_;
        in.assign(n, CarInputs{}); // (one per car, kept from step to step: a big field's do not fit on the stack)
        const bool pits = has_pits(kind_);
        const s32 pmode = pit_mode(kind_, category_, flow_in_.behaviour.rule(Rule::LicenceJudge));
        for (size_t i = 0; i < n; ++i) {
            CarInputs& k = in[i];
            const Car& c = cars_[i];
            if (i >= first) k.pad = device_frame(i, i < pads.size() ? pads[i] : PadFrame{});
            k.ai.start_count = info_.start_count;
            k.ai.clock = flow_.clock;
            const cx::Body& b = bodies_[std::min(size_t(c.index), n - 1)];
            k.ai.hit_x = 0, k.ai.hit_front = b.front, k.ai.hit_rear = b.rear;
            k.ai.course_category = category_;
            k.ai.start_speed = cfg_[0];
            k.ai.full_grid = full_grid_;
            k.ai.relaunch = relaunch_;
            k.mark_flagged = pits;
            k.box_heading = pit_box_heading(course_->ai, c.pit_box);
            // 0x1E0668 reads the switch only with +0x70 clear; NTSC-J's (0x1DE040) reads only the switch
            if (ntsc_j_rules(c, Rule::DrawMode)) k.x70 = 0, k.ghost_switch = ghost_switch_;
            else k.x70 = x70_, k.ghost_switch = x70_ ? 0 : ghost_switch_;
            k.pit = {pits, pmode, flow_byte_};
            // (ours: a CPU car past its plan's stay-out lap keeps its worn tyres to the end)
            if (i < tire_plans_.size() && tire_plans_[i].stay_out_lap > 0 && c.control != 0)
                k.pit.hold = int(c.laps) - int(c.lap_base) >= tire_plans_[i].stay_out_lap; // (the lap it is on, from 1)
            k.posed = posed_[i] != 0;
        }
        const std::span<const CarInputs> ins(in.data() + first, n - first);
        const std::span<Car> run_cars = std::span<Car>(cars_).subspan(first);
        CoursePlan plan(course_->ai, race_.prep.wear, &flow_.zone, course_->query.get());
        if (pace_) plan.set_pace(pace_.get(), &pace_cars_, cars_);
        tick_until_collision(run_cars, ins, race_, plan);
        collide(first);
        tick_after_collision(run_cars, ins, race_, mode == 0 ? &prox_ : nullptr, rng_,
                             [this, first](int i, const ChassisOutputs& o, Vu0Random&) { emit(i + int(first), o); });
        flow_after(plan, pads, mode);
    }
    // 0x1F2B18: the race's end countdown (event 1 at its end).
    if (flow_.end_count != 0 && --flow_.end_count == 0) events_.push_back(post(1, 0, 0));
    // 0x1F59B0: the pass-by states (the later builds' special car 1 reads them in the next step).
    pass_by_step(pass_, prox_, int(cars_.size()), flow_in_.behaviour.pal_rate());
}

// Phase 3's pad read (0x1E4D38 -> 0x210740) for car i: with the solo recorders the ghost car's frame is its device's next
// one and the player's car's frame is recorded on its device; then, a car that is no ghost in the free run, the frame into
// the lap recording (the conductor's virtual 20 (0x1F14E8) records it (0x2106B0) for a car with an input device: the
// player's).
PadFrame ExactRace::device_frame(size_t i, const PadFrame& given) {
    if (!rec_) return given;
    PadFrame f = given;
    if (int(i) == ghost_car_) {
        if (!external_ghost_) f = rec_->ghost_frame();
    } else if (i == 0) {
        f = rec_->player_frame(given);
    }
    if (kind_ == Conductor::FreeRun && i == 0 && cars_[i].ghost == 0) rec_->lap_frame(f);
    return f;
}

bool ExactRace::logger_jump(int k) {
    if (flow_.logger.empty() || !flow_.logger[0].count(k)) return false;
    info_.start = 0;
    auto jump = [&](int i) {
        if (size_t(i) >= flow_.logger.size() || size_t(i) >= cars_.size()) return;
        const auto it = flow_.logger[size_t(i)].find(k);
        if (it == flow_.logger[size_t(i)].end()) return; // (no such entry: the program would read the table's stale entry)
        const Snapshot& s = it->second;
        Car& c = cars_[size_t(i)];
        restore_car(c, s, flow_.clock);
        restore_body(c.index, s);
        if (!rec_) return;
        ControlManager& m = i == 0 ? rec_->player : rec_->ghost;
        // its frame (+4), but the first entry's of a table counting from it (+0xC8 2): 0
        const u32 frame = k == 0 && m.mode == 2 ? 0 : s.frame;
        m.rec.seek(i == 0 ? rec_->pool0 : rec_->pool1, frame);
    };
    jump(0);
    if (rec_ && !rec_->ghost_empty && ghost_car_ == 1) jump(1);
    return true;
}

void ExactRace::apply_recorder_events() {
    if (!rec_) return;
    for (; rec_applied_ < flow_.recorder.size(); ++rec_applied_) {
        const RecorderEvent& e = flow_.recorder[rec_applied_];
        rec_->apply(e);
        // 0x17AAD8 (1, 1) taking the lap at once (the Ghost option on): race info + 0x48 cleared (nothing left to ask), the
        // player's entry copied into the ghost car's (0x177488: its lap list among the rest) and that list then counted only
        // (0x17B4E8 (1): no laps yet).
        if (e.kind == RecorderEvent::ghost && rec_->ghost_option) {
            flow_.ghost = 0;
            if (ghost_car_ > 0 && size_t(ghost_car_) < flow_.entries.size()) {
                LapList& l = flow_.entries[size_t(ghost_car_)].laps;
                l = flow_.entries[0].laps;
                l.count = 0, l.counted_only = 1;
            }
        }
    }
}

namespace {
// 0x1FBB50: the snapshot's body points but their local geometry (+0x00 .. +0x0F of each).
void restore_points(cx::Body& b, const Snapshot& s) {
    for (size_t j = 0; j < 8; ++j) {
        const cx::Point keep = b.p[j];
        b.p[j] = s.body[j];
        b.p[j].lx = keep.lx, b.p[j].ly = keep.ly, b.p[j].ux = keep.ux, b.p[j].uy = keep.uy;
    }
}
} // namespace

// 0x1EE6D8's body: 0x1FA710 (the body rebuilt from its car, 0x1FA740; every pair table, 0x1FA870), then 0x1FBB50 the
// snapshot's points but their local geometry. NTSC-J's 0x1EE6D8 does not rebuild the body: only the snapshot's points.
void ExactRace::restore_body(int k, const Snapshot& s) {
    if (size_t(k) >= bodies_.size()) return;
    cx::Body& b = bodies_[size_t(k)];
    if (ntsc_j_rules(cars_[size_t(k)], Rule::LapStartRestore)) {
        if (s.has_body) restore_points(b, s);
        return;
    }
    const Params& p = cars_[size_t(k)].p;
    // 0x1FAE38 writes the body's geometry, mass, radius and its flags and effect counters (a point's held state and wall,
    // the start points' carry-over); the sweep, the hits and the points' and edges' crossing state stay.
    cx::Body built;
    cx::build(built, p.body_front, p.body_rear, p.body_width, p.mass, p.yaw_inertia, k);
    b.im = built.im, b.ii = built.ii, b.car = built.car, b.mass = built.mass, b.radius = built.radius, b.enabled = built.enabled;
    b.have_points = false, b.rumble_steps = 0, b.rumble_level = built.rumble_level, b.sound_steps = 0, b.sound_level = built.sound_level;
    b.course = course_->collision.get();
    for (size_t j = 0; j < 8; ++j) {
        cx::Point& q = b.p[j];
        q.lx = built.p[j].lx, q.ly = built.p[j].ly, q.ux = built.p[j].ux, q.uy = built.p[j].uy;
        q.flags = 0, q.wall = -1;
        cx::Edge& e = b.e[j];
        const cx::Edge& n = built.e[j];
        e.sx = n.sx, e.sy = n.sy, e.ex = n.ex, e.ey = n.ey, e.nx = n.nx, e.ny = n.ny, e.d = n.d;
    }
    cx::pair_tables(bodies_);
    if (s.has_body) restore_points(b, s);
}

void ExactRace::set_posed(int i, bool on) { posed_.at(size_t(i)) = on ? 1 : 0; }

bool ExactRace::posed(int i) const { return posed_.at(size_t(i)) != 0; }

void pose_motion(Car& d, const Car& s) {
    d.pos = s.pos, d.vel = s.vel;
    d.fwd = s.fwd, d.lat = s.lat, d.up = s.up;
    d.pitch = s.pitch, d.roll = s.roll, d.heading = s.heading;
    d.yaw_rate = s.yaw_rate, d.pitch_rate = s.pitch_rate, d.roll_rate = s.roll_rate;
    d.speed = s.speed, d.lat_speed = s.lat_speed;
    d.road_seg = s.road_seg;
    d.dt = s.dt, d.time_scale = s.time_scale;
    d.steer_pct = s.steer_pct, d.steer_cmd = s.steer_cmd;
    d.throttle_pedal = s.throttle_pedal, d.brake_pedal = s.brake_pedal, d.handbrake = s.handbrake;
    d.gear = s.gear, d.rpm = s.rpm, d.omega = s.omega, d.rev_limiter = s.rev_limiter;
    d.x535 = u8((d.x535 & ~0x10u) | (s.x535 & 0x10u));
}

void ExactRace::pose(int i, const Car& src) { pose_motion(cars_.at(size_t(i)), src); }

void ExactRace::apply_impulse(int i, F px, F py, F jx, F jy) {
    Car& c = cars_.at(size_t(i));
    const cx::Body& b = bodies_.at(size_t(i));
    const F rx = px - c.pos.x, ry = py - c.pos.y;
    c.vel.x = c.vel.x + (jx * b.im);
    c.vel.y = c.vel.y + (jy * b.im);
    c.yaw_rate = c.yaw_rate + (((rx * jy) - (ry * jx)) * b.ii);
}

bool ExactRace::drive_on(int i) {
    CoursePlan plan(course_->ai, race_.prep.wear);
    return exact::drive_on(cars_.at(size_t(i)), plan);
}

bool ExactRace::hand_back(int i) {
    CoursePlan plan(course_->ai, race_.prep.wear);
    return pit_exit(cars_.at(size_t(i)), plan);
}

void ExactRace::end_run(int i, int mode) {
    CoursePlan plan(course_->ai, race_.prep.wear);
    PitInputs in = pit_in_;
    in.flow = &flow_in_, in.rules = &cfg_, in.clock = flow_.clock;
    end_of_run(cars_.at(size_t(i)), mode, in, plan);
}

void ExactRace::close_recordings(bool lap) {
    if (!rec_) return;
    rec_->player.rec.close(rec_->pool0);
    if (lap) rec_->lap.rec.close(rec_->pool1);
}

} // namespace gt3r::sim::exact
