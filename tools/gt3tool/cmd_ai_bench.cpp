// ai-bench: a race of CPU cars on the exact core, without the renderer, as fast as the host runs it, and how the drivers did:
// each car's laps, its contacts with walls and cars, its time off the road and crawling, its steering reversals. For tuning
// the AI (sim/exact/pace_ai.h) against the program's.
//
//   ai-bench <course> <car>[,<car>...] [cars=N] [laps=L] [event=E] [ai=gt3|pace] [trace=<file.csv>] [mods=<dir>]
//            [tires=<start>[,<stop>...] wearmode=prop|real lapm=<m>]
//
// tires=: every car on that tire plan (stages: 3 hard, 5 medium, 7 soft) with Quick race's tire wear at wearmode= (the
// race's lap lapm= metres, as Quick race's plans take it), as the custom race tunes each car's sets; each lap's lowest
// wheel wear grip follows its time ("@0.97"), and each car's stops are printed.
//
// The cars take the list in turn; the first is the player's, which the AI drives too. trace= writes every car's state each
// step (car, step, lap distance, x, y, speed km/h, steering, throttle, brake, lateral g / mu, wheels off the road).

#include "gt4/gt4_courses.h"
#include "game/race_classes.h"
#include "tool.h"

#include "disc/core_image.h"
#include "game/data/car_database.h"
#include "race/backend.h"
#include "race/exact_field.h"
#include "race/tire_strategy.h"
#include "sim/exact/program_data.h"
#include "sim/exact/race.h"
#include "vfs/vfs.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <map>
#include <memory>
#include <sstream>

namespace gt3r::tool {

namespace {

namespace ex = gt3r::sim::exact;

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    for (std::string t; std::getline(ss, t, sep);)
        if (!t.empty()) out.push_back(t);
    return out;
}

struct CarStats {
    std::vector<double> laps;
    std::vector<float> lap_grip; // (tires=) the lowest wheel's wear grip at each lap's end
    int lap_seen = -1;
    bool done = false;
    u32 finish_step = 0;
    int pit_kind = 0;
    u32 lap_start = 0;
    int wall = 0, car = 0;       // contacts (each new hit after 0.5 s without one)
    u32 last_hit = 0;
    int off = 0, crawl = 0;      // steps with two wheels off the road / under 15 km/h after the start
    int reversals = 0;           // steering reversals of more than 2 degrees at over 60 km/h
    double err_sum = 0, err_max = 0; int err_n = 0;
    float steer_peak = 0;
    // the brake lamps: presses, and flicks (a press after under 0.25 s off: the lamps blink)
    int presses = 0, flicks = 0; u32 brake_off_at = 0; bool braking = false;
    int steer_dir = 0;
};

int ai_bench(Disc& disc, const Args& a) {
    const std::string course = a[0];
    const std::vector<std::string> list = split(a[1], ',');
    std::map<std::string, std::string> opt;
    for (size_t i = 2; i < a.size(); ++i) {
        const size_t eq = a[i].find('=');
        if (eq != std::string::npos) opt[a[i].substr(0, eq)] = a[i].substr(eq + 1);
    }
    const int cars = opt.count("cars") ? std::stoi(opt["cars"]) : 8;
    const int laps = opt.count("laps") ? std::stoi(opt["laps"]) : 3;
    const std::string event = opt.count("event") ? opt["event"] : "ANST0001";
    if (opt.count("ai")) {
#ifdef _WIN32
        _putenv_s("GT3R_AI", opt["ai"].c_str());
#else
        setenv("GT3R_AI", opt["ai"].c_str(), 1);
#endif
    }

    Volume& vol = disc.volume();
    Vfs vfs(&vol);
    if (opt.count("mods")) vfs.scan_mods(opt["mods"], nullptr), gt4::attach(vfs, opt.count("gt4") ? opt["gt4"] : "", opt["mods"] + "/../gt4_cache"); // (mod cars and courses: a mods folder)
    data::CarDatabase db;
    if (!db.load(vfs)) {
        std::fprintf(stderr, "no car database\n");
        return 1;
    }
    std::optional<Bytes> core = vol.read_program();
    if (!core) return 1;
    auto data = std::make_shared<const ex::ProgramData>(ex::ProgramData::load(CoreImage::decode(*core)));
    std::optional<Bytes> file;
    if (opt.count("file")) {
        FILE* f = std::fopen(opt["file"].c_str(), "rb");
        if (f) {
            Bytes b;
            u8 buf[65536];
            for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) b.insert(b.end(), buf, buf + n);
            std::fclose(f);
            file = std::move(b);
        }
    } else {
        file = vfs.read(course_file_path(vfs, course));
    }
    if (!file) {
        std::fprintf(stderr, "no course %s\n", course.c_str());
        return 1;
    }
    auto track = race::make_track(vfs, *file, course);
    race::FieldConfig cfg;
    cfg.event = event;
    for (int k = 1; k < cars; ++k) cfg.opponents.push_back(list[size_t(k) % list.size()]);
    cfg.max_opponents = cars - 1;
    cfg.made_grid = true;
    cfg.no_rubber_band = true;
    if (const char* ai = std::getenv("GT3R_AI"); ai && std::string(ai) == "pace") cfg.pace_ai = true;
    if (opt.count("level")) { // one level for all, or a list taken in turn by the opponents in grid order
        std::vector<int> lv;
        for (size_t p = 0; p < opt["level"].size();) {
            lv.push_back(std::stoi(opt["level"].substr(p)));
            p = opt["level"].find(',', p);
            if (p == std::string::npos) break;
            ++p;
        }
        for (int k = 0; k + 1 < cars; ++k) cfg.opponent_levels.push_back(lv[size_t(k) % lv.size()]);
    }
    cfg.player_slot = opt.count("slot") ? std::stoi(opt["slot"]) : 0; // (slot=: where car 0 starts, 0 pole)
    // bop=1: every car on Race Edition's class balance of performance, as the game's races (game/race_classes.h)
    auto class_bop = [](race::ExactCarSource& s) {
        if (const game::CarClassEntry* e = game::race_classes().car(s.label)) s.ballast_kg = e->ballast_kg, s.power_pm = e->power_pm;
    };
    if (opt.count("bop")) {
        cfg.opponent_sources.resize(cfg.opponents.size());
        for (size_t i = 0; i < cfg.opponents.size(); ++i) cfg.opponent_sources[i].label = cfg.opponents[i], class_bop(cfg.opponent_sources[i]);
    }
    race::ExactFieldOptions o;
    o.data = data;
    o.course_file = std::make_shared<const Bytes>(*file);
    o.course = course;
    o.kind = ex::Conductor::SinglePlayer;
    o.config = 3; // the AI drives the player's car too
    o.laps = laps;
    o.player.car = {list[0]};
    if (opt.count("bop")) class_bop(o.player.car);
    if (opt.count("wear")) cfg.tire_wear = 1, o.wear_x = std::stoi(opt["wear"]);
    if (opt.count("tires")) { // every car on a tire plan, tuned as Quick race's custom race tunes it
        race::TirePlan plan;
        const std::vector<std::string> st = split(opt["tires"], ',');
        plan.start = std::stoi(st[0]);
        for (size_t k = 1; k < st.size() && k <= 3; ++k) plan.stops[k - 1] = std::stoi(st[k]);
        race::RaceSpec spec;
        spec.mode = opt.count("wearmode") && opt["wearmode"] == "real" ? race::WearMode::Realistic : race::WearMode::Proportionate;
        spec.laps = laps, spec.lap_m = opt.count("lapm") ? std::stof(opt["lapm"]) : 4000.0f, spec.course = course;
        cfg.tire_wear = 1, cfg.tire_scrub_in = false;
        auto on_plan = [&](race::ExactCarSource& s) {
            std::optional<race::ExactCarSource> src = race::car_source_on_tires(db, s.label, plan.start, course);
            if (!src) return;
            src->stop_tires = race::stop_tire_parts(db, s.label, plan);
            const race::PlanTuning t = race::plan_tuning(db, s.label, plan, spec);
            src->tire_tune = t.tune, src->stay_out_lap = t.stay_out_lap;
            src->ballast_kg = s.ballast_kg, src->power_pm = s.power_pm;
            std::printf("  plan: %s wear x%.2f floor %.2f, stays out from lap %d\n", s.label.c_str(), double(t.tune[0].wear),
                        double(t.tune[0].floor), int(t.stay_out_lap));
            s = *src;
        };
        cfg.opponent_sources.resize(cfg.opponents.size());
        for (size_t i = 0; i < cfg.opponents.size(); ++i) {
            if (cfg.opponent_sources[i].label.empty()) cfg.opponent_sources[i].label = cfg.opponents[i];
            on_plan(cfg.opponent_sources[i]);
        }
        on_plan(o.player.car);
    }
    cfg.exact = o;
    std::string err;
    std::unique_ptr<race::RaceField> field = race::RaceField::create(*track, db, cfg, &err);
    if (!field) {
        std::fprintf(stderr, "no race: %s\n", err.c_str());
        return 1;
    }
    const ex::ExactRace* race = race::exact_race_of(*field);
    if (!race) return 1;
    const int n = race->size();
    std::vector<CarStats> st(static_cast<size_t>(n));
    FILE* trace = opt.count("trace") ? std::fopen(opt["trace"].c_str(), "w") : nullptr;
    if (trace) std::fprintf(trace, "car,step,s,x,y,kmh,steer,throttle,brake,latg,off,e,alpha,idx,yaw,surf,off,goal,pass,kind,line,pitbits,vz,pitchrate,rollrate\n");

    // passes: a pair of racing cars changing order within 30 m of each other (race distance: laps and the lap's metres)
    const double lap_m = race->course().ai.lap_length.host();
    if (opt.count("lines")) { // lines=1: every game line's points as the course setup made them (position, race distance)
        const auto& k = race->course().ai;
        for (size_t g = 0; g < k.lines.size(); ++g)
            for (size_t j = 0; j < k.lines[g].size(); ++j) {
                const auto& a = k.lines[g][j];
                std::printf("  line %zu point %zu kind %d x %.2f y %.2f dist %.2f seg %d radius %.2f surface %d\n", g, j, int(a.kind),
                            double(a.x.host()), double(a.y.host()), double(a.dist.host()), int(a.seg), double(a.radius.host()), int(a.surface));
            }
        for (size_t j = 0; j < k.pit_path.size(); ++j)
            std::printf("  pit_path %zu x %.2f y %.2f\n", j, double(k.pit_path[j][0].host()), double(k.pit_path[j][1].host()));
    }
    std::vector<double> prog(size_t(n), 0.0);
    std::vector<s8> order(size_t(n * n), 0);
    int passes = 0;
    // lapping: each time a car catches another a lap down (within 40 m) until it is 8 m past it: the seconds that took, and those
    // it was within 14 m behind it
    std::map<std::pair<int, int>, std::array<int, 2>> lapping;
    int lappings = 0, lap_steps = 0, lap_held = 0;
    std::vector<int> lap_times;
    const auto t0 = std::chrono::steady_clock::now();
    const u32 limit = opt.count("secs") ? u32(std::stoi(opt["secs"])) * 60 : u32(60 * 60 * std::max(laps, 1) * 4); // (secs=: stop then, to look at the start) // 4 minutes a lap at most
    u32 step = 0, started = 0;
    for (; step < limit; ++step) {
        field->player().step(sim::ControlInputs{}, 1.0 / 60.0);
        const std::span<const ex::Car> cs = race->cars();
        if (!started && cs[0].race_hold == 0 && race->start_count() <= 0) started = step;
        bool all_done = true;
        for (int i = 0; i < n; ++i) {
            const ex::Car& c = cs[size_t(i)];
            CarStats& s = st[size_t(i)];
            if (!c.finished) all_done = false;
            if (s.done) continue;
            if (s.lap_seen < 0) s.lap_seen = c.laps, s.lap_start = step;
            if (c.laps != s.lap_seen) {
                if (c.laps > s.lap_seen && s.lap_seen >= 1) {
                    s.laps.push_back((step - s.lap_start) / 60.0);
                    float g = 1;
                    for (const auto& w : c.w) g = std::min(g, w.wear_grip.host());
                    s.lap_grip.push_back(g);
                }
                s.lap_seen = c.laps, s.lap_start = step;
            }
            if (c.finished) {
                s.done = true;
                s.finish_step = step;
                continue;
            }
            if (!started) continue;
            if (const bool b = c.brake_pedal.host() > 0.0f; b != s.braking) {
                if (b) ++s.presses, s.flicks += step - s.brake_off_at < 15 ? 1 : 0;
                else s.brake_off_at = step;
                s.braking = b;
            }
            if (c.driver_kind >= 2 && c.driver_kind <= 4 && s.pit_kind != c.driver_kind && (opt.count("pits") || opt.count("tires")))
                std::printf("  pit: car %d step %u lap %d kind %d\n", i, step, int(c.laps), int(c.driver_kind));
            s.pit_kind = c.driver_kind;
            if (c.feedback != 0) {
                if (step - s.last_hit > 30) {
                    (c.hit_kind == 0 ? s.wall : s.car)++;
                    if (opt.count("hits"))
                        std::printf("  %s: car %d step %u s %.0f at %.1f km/h\n", c.hit_kind == 0 ? "wall" : "carhit", i, step, c.f3e4.host(),
                                    c.speed.host() * 3.6f);
                }
                s.last_hit = step;
            }
            int offw = 0;
            for (const auto& w : c.w) offw += w.surface >= 2 && w.surface <= 5; // (grass, gravel, sand, dirt)
            if (offw >= 2) s.off++;
            const float kmh = c.speed.host() * 3.6f;
            if (step > started + 600 && kmh < 15) s.crawl++;
            const float steer = c.steer_cmd.host() * 57.2958f;
            if (kmh > 60) {
                const int dir = steer > s.steer_peak + 2 ? 1 : steer < s.steer_peak - 2 ? -1 : 0;
                if (dir != 0) {
                    if (s.steer_dir != 0 && dir != s.steer_dir) s.reversals++;
                    s.steer_dir = dir, s.steer_peak = steer;
                } else if ((s.steer_dir > 0 && steer > s.steer_peak) || (s.steer_dir < 0 && steer < s.steer_peak)) {
                    s.steer_peak = steer;
                }
            }
            if (const ex::PaceCar* q = const_cast<ex::ExactRace*>(race)->pace_car(i); q && q->driving) {
                const double e = std::fabs(q->lat_err.host());
                s.err_sum += e, s.err_max = std::max(s.err_max, e), s.err_n++;
            }
            if (trace) {
                const ex::PaceCar* pc = const_cast<ex::ExactRace*>(race)->pace_car(i);
                std::fprintf(trace, "%d,%u,%.2f,%.2f,%.2f,%.1f,%.3f,%.2f,%.2f,%.3f,%d,%.2f,%.4f,%d,%.4f,%x%x%x%x,%.2f,%.2f,%d,%d,%d,%02x,%.4f,%.4f,%.4f\n", i, step, c.f3e4.host(), c.pos.x.host(),
                             c.pos.y.host(), kmh, steer, c.throttle_pedal.host(), c.brake_pedal.host(), c.lat_g.host(), offw,
                             pc ? pc->lat_err.host() : 0.f, pc ? pc->alpha.host() : 0.f, pc ? pc->idx : -1, c.yaw_rate.host(),
                             unsigned(c.w[0].surface & 15), unsigned(c.w[1].surface & 15), unsigned(c.w[2].surface & 15), unsigned(c.w[3].surface & 15),
                             pc ? pc->off.host() : 0.f, pc ? pc->off_goal.host() : 0.f, pc ? pc->pass_car : -1,
                             int(c.driver_kind), int(c.ai.line), unsigned(c.x535), c.vel.z.host(), c.pitch_rate.host(), c.roll_rate.host());
            }
        }
        if (started && lap_m > 0) {
            for (int i = 0; i < n; ++i) {
                const ex::Car& c = cs[size_t(i)];
                double s = c.f3e4.host();
                const double p = double(c.laps) * lap_m + s;
                // (the lap count and the lap's metres turn over at slightly different places: keep the nearer reading)
                double q = p;
                if (std::abs(p - lap_m - prog[size_t(i)]) < std::abs(q - prog[size_t(i)])) q = p - lap_m;
                if (std::abs(p + lap_m - prog[size_t(i)]) < std::abs(q - prog[size_t(i)])) q = p + lap_m;
                prog[size_t(i)] = prog[size_t(i)] == 0.0 ? p : q;
            }
            for (int i = 0; i < n; ++i)
                for (int j = 0; j < n; ++j) {
                    const double d = prog[size_t(i)] - prog[size_t(j)];
                    if (i == j || d < 0.5 * lap_m) continue;
                    const double gap = std::ceil((d - 8) / lap_m) * lap_m - d; // (i to the car it is catching, ahead; past it: negative)
                    const auto it = lapping.find({i, j});
                    if (it == lapping.end()) {
                        if (gap > 0 && gap < 40 && !cs[size_t(i)].finished && !cs[size_t(j)].finished) lapping[{i, j}] = {0, 0};
                        continue;
                    }
                    if (gap > 60 || cs[size_t(j)].driver_kind > 1 || cs[size_t(i)].driver_kind > 1) { // (by, or either away: the next lap down is far off)
                        if (gap > lap_m * 0.9) ++lappings, lap_steps += it->second[0], lap_held += it->second[1], lap_times.push_back(it->second[0]);
                        lapping.erase(it);
                        continue;
                    }
                    ++it->second[0], it->second[1] += gap > 4 && gap < 14;
                }
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j) {
                    const ex::Car &a = cs[size_t(i)], &b = cs[size_t(j)];
                    const double dpos = prog[size_t(i)] - prog[size_t(j)];
                    const s8 o = dpos > 0 ? 1 : -1;
                    s8& was = order[size_t(i * n + j)];
                    if (was != 0 && o != was && std::abs(dpos) < 30.0 && !a.finished && !b.finished && step > started + 300) {
                        ++passes;
                        if (opt.count("passes"))
                            std::printf("  pass: step %u car %d %s car %d at %.0f m\n", step, o > 0 ? i : j, "past", o > 0 ? j : i,
                                        std::fmod(prog[size_t(i)], lap_m));
                    }
                    was = o;
                }
        }
        if (all_done) break;
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (trace) std::fclose(trace);

    std::printf("%s: %d cars, %d laps, %u steps in %.1f s (%.0f steps/s)\n", course.c_str(), n, laps, step, secs, step / secs);
    double sum_best = 0, sum_mean = 0;
    int counted = 0, walls = 0, carhits = 0, off = 0, crawl = 0, rev = 0, lapsum = 0, flicks = 0;
    for (int i = 0; i < n; ++i) {
        const CarStats& s = st[size_t(i)];
        const ex::Car& c = race->cars()[size_t(i)];
        double best = 0, mean = 0;
        for (double l : s.laps) best = best == 0 ? l : std::min(best, l), mean += l;
        if (!s.laps.empty()) mean /= double(s.laps.size());
        std::printf("  car %2d %-24s laps", i, (i == 0 ? list[0] : list[size_t(i) % list.size()]).c_str());
        for (size_t k = 0; k < s.laps.size(); ++k) {
            std::printf(" %.2f", s.laps[k]);
            if (opt.count("tires") && k < s.lap_grip.size()) std::printf("@%.3f", double(s.lap_grip[k]));
        }
        std::printf(" | best %.2f wall %d car %d off %.1fs crawl %.1fs rev %d press %d flick %d err %.2f/%.1f%s\n", best, s.wall, s.car, s.off / 60.0,
                    s.crawl / 60.0, s.reversals, s.presses, s.flicks, s.err_n ? s.err_sum / s.err_n : 0.0, s.err_max, c.finished ? "" : " (not finished)");
        if (!s.laps.empty()) sum_best += best, sum_mean += mean, ++counted;
        flicks += s.flicks, walls += s.wall, carhits += s.car, off += s.off, crawl += s.crawl, rev += s.reversals, lapsum += int(s.laps.size());
    }
    {
        std::vector<int> ord(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) ord[size_t(i)] = i;
        std::stable_sort(ord.begin(), ord.end(), [&](int a, int b) {
            const u32 fa = st[size_t(a)].finish_step ? st[size_t(a)].finish_step : ~0u, fb = st[size_t(b)].finish_step ? st[size_t(b)].finish_step : ~0u;
            return fa < fb;
        });
        std::printf("ORDER");
        for (int i : ord) std::printf(" %d", i);
        std::printf("\n");
    }
    if (lappings) {
        std::sort(lap_times.begin(), lap_times.end());
        std::printf("LAPPING %d: %.1f s each (median %.1f, worst tenth from %.1f), %.1f s of it held up close behind\n", lappings, lap_steps / 60.0 / lappings,
                    lap_times[lap_times.size() / 2] / 60.0, lap_times[lap_times.size() * 9 / 10] / 60.0, lap_held / 60.0 / lappings);
    }
    const double cl = std::max(lapsum, 1);
    std::printf("SUMMARY %s best %.2f mean %.2f | per car-lap: wall %.2f car %.2f off %.2fs crawl %.2fs rev %.1f flick %.1f | passes %d\n",
                course.c_str(), counted ? sum_best / counted : 0, counted ? sum_mean / counted : 0, walls / cl, carhits / cl,
                off / 60.0 / cl, crawl / 60.0 / cl, rev / cl, flicks / cl, passes);
    return 0;
}

} // namespace

GT3TOOL_COMMAND(ai_bench, "ai-bench", "<course> <car>[,car...] [cars=N] [laps=L] [event=E] [ai=gt3|pace] [trace=f.csv] [file=course]",
                "a headless race of CPU cars and how their drivers did", 2, ai_bench);

} // namespace gt3r::tool
