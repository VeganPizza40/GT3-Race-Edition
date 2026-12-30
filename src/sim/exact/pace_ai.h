#pragma once

// Race Edition's own CPU driver, the Pace AI (not GT3's; docs/race-edition/PACE_AI.md). It drives the course's main AI line
// as a dense path, at speeds planned over the whole lap from what the car itself can do: its cornering grip at each speed
// and its braking, learned before the race in practice laps on the course (ExactRace runs them, race.cpp). Its steering
// asks the front tyres for a slip angle short of their peak towards the yaw rate that keeps the car on the path, so it never
// asks for more than the tyres give. GT3's driver still runs underneath: the start, the pit lane, the recovery after a spin
// or a crash and the line changes are its own, and the Pace AI takes over only while the car races on its line.
//
// Everything here is EE arithmetic (ee::F), as the rest of the race step: the same bits on every host, so replays and the
// online races' CPU cars play the same everywhere.

#include "sim/exact/ai_course.h"
#include "sim/exact/car_record.h"
#include "formats/course/road.h"

#include <array>
#include <memory>
#include <span>
#include <vector>

namespace gt3r::sim::exact {

// The main line resampled every kPaceStep metres of race distance.
struct PacePoint {
    F x, y;      // position (physics frame)
    F tx, ty;    // unit tangent
    F len;       // path length to the next point (m)
    F kappa;     // curvature (1/m, left positive), smoothed
    F wall_l = F(24.0f), wall_r = F(24.0f); // the nearest wall along the road on its left / right (m from the line's point; 24: none)
    F room_l, room_r; // how far left / right of it the car's centre may go when it races beside another (m; 0: no room)
};

struct PacePath {
    std::vector<PacePoint> p;
    F lap;       // the lap length (race distance)
    bool ok() const { return p.size() > 16; }
    size_t wrap(s64 i) const {
        const s64 n = s64(p.size());
        return size_t(((i % n) + n) % n);
    }
};
class CourseQuery;
// From the course's main line (game line 6, or its fallback), moved off any wall it runs within `clear` metres of (walls:
// the course's wall polylines, course frame: physics x = course x, physics y = -course z); empty without a line. With the
// road (`road` set): the racing line, the least curving line within the road's drivable width either side of the main line
// (tarmac and kerbs, `edge` metres in from their edge for the car's centre, and `clear` from the walls); `passes` 0: the main line kept as
// the course gives it (off the walls, smoothed; rooms beside it kGivenRoom at most), > 1: its tight corners solved
// again from the line found, which opens them out. `nudges`: a course's own corrections, added last.
//
// A nudge moves the line sideways (metres, > 0 to the left) by a smooth curve: a cubic B-spline whose knots lie `step` metres
// apart along the line from `at` metres past its first point (kStep a point), each weighing `off[k]`; nothing beyond them.
struct PaceNudge {
    float at, step;
    std::vector<float> off;
};
PacePath pace_path(const AiCourse& k, const std::vector<std::vector<course::Vec3>>& walls, F clear,
                   const CourseQuery* road = nullptr, F edge = F(1.1f), int passes = 1, const std::vector<PaceNudge>& nudges = {});

// What a car can do, the speed planner's model: lateral grip a(v) = lat (1 + lat_k v^2) (m/s^2, lat_k the downforce
// term), braking deceleration brake (m/s^2) on the same terms.
struct PaceModel {
    F lat, lat_k, brake;
};

// A car's plan for the lap: the model, a learned scale on its cornering speed at each path point, and the speeds planned.
struct PaceProfile {
    PaceModel m;
    std::vector<F> scale; // per path point (1: the model's)
    std::vector<F> v;     // planned speed (m/s) per path point
    F brake_scale = F(1.0f);
    // The offset from the line the car steers for (m, left positive; empty: none): practice moves it out where a kerb struck
    // the car or its wheels left the road.
    std::vector<F> aim;
    // Where the car ran on this plan, alone (m from the line, left positive, by path point; empty: not known): it takes corners
    // up to a metre inside its line. What a car in traffic is off by is measured from here (PaceShared::wall_guard).
    std::vector<F> ran;
    // How much further off a near wall than it runs there alone it keeps with other cars about (m, left positive, by path
    // point; empty: none; pace_wall_room).
    std::vector<F> room;
    // By path point, the share of the plan's speed left off with other cars about (empty: none): where practice found a corner's
    // last few km/h (course_pushes), which take all the road.
    std::vector<F> ease;
    // Since pace_rev 6: the speeds planned with that left off, the braking for it too (pace_pack_plan; empty: `ease` is taken off
    // the plan's speed where it is, as at Seattle).
    std::vector<F> pack_v;
    // Over the plan onto a long straight (pace_drive): 0 never, 1 in practice too (its trials found it quicker), 2 in the race
    // only, untried (before pace_rev 1).
    u8 wide_exit = 2;
    // 1, 2: sharper steering (pace_drive): twice the answer to the turning rate's error, and the bend seen 0.3 or 0.6 as far ahead,
    // so the car does not turn in early and cut inside its line. Formula tyres' cars practise with it too (pace_sharp).
    u8 sharp = 0;
};
// The speeds from the model and scales: each point's cornering speed, then braking back from every point within the grip
// left over (a friction ellipse), around the lap twice. top: the car's top speed.
void pace_speeds(const PacePath& path, PaceProfile& prof, F top);
// Plans `pack_v` from the plan's scales and `ease`.
void pace_pack_plan(const PacePath& path, PaceProfile& prof, F top);

// The race's Pace AI data, shared by its copies: the path and each car's profile (null: GT3's driver drives that car).
struct PaceShared {
    PacePath path;
    std::vector<std::shared_ptr<const PaceProfile>> cars;
    std::vector<u8> level; // each car's level (StartEntry::pace_level)
    bool full_grid = false; // the cars start on places of their own (StartEntry::place)
    bool wall_guard = false; // (from pace_rev 5) cars steer off a wall coming up on where they are, not on their line's distance from it
    bool same_spot = false; // (from pace_rev 7) a car passes only one slower than it at the same place, and gives up in a corner sooner
    F skill = F(1.0f); // the race's speeds as a share of the learned limit
};

// A car's Pace AI state (the race keeps one per car, copied with it).
struct PaceCar {
    s32 idx = -1;        // the nearest path point
    F alpha;             // the front slip angle last asked
    F alpha_i;           // the yaw error's integral's share of it (what the first guess at the slip angle misses)
    F lat_err;           // the offset from the path (m, left positive)
    F e_i;               // its integral (m s)
    u8 driving = 0;      // 1 while the Pace AI drives
    // Racecraft: the offset from the path the car drives (m, left positive) and the one it is moving to; the car it is
    // passing (-1 none) and on which side (1 left, -1 right); how long it has been held up behind a slower car (s).
    F off, off_goal, stuck;
    F off_v, off_a;      // how fast the offset is changing (m/s), and its rate's change (m/s^2)
    s32 pass_car = -1;
    F pass_best, pass_t; // the closest it has come to the car it is passing (m), and how long since it last gained
    s8 pass_side = 0;
    s32 near = -1;       // (any car, driven or not: its nearest path point as the others last found it)
    F fr;                // how long it has been held up lately (s): it follows closer the longer
    u8 give = 0;         // 1 while letting a car past that has long been held up behind it (a little off the pace)
    // Being lapped: the car a lap or more ahead close behind it (-1 none) and for how long (s).
    s32 lapper = -1;
    F lapper_t;
    // Out of the pit lane: the side of the road it came out on (1 left, -1 right, 0 none), kept until the path point where the
    // first braking zone after the exit starts (it does not cut across the cars on the racing line); left_pits: GT3's driver
    // was driving it out of the pit lane (kind 4) when it last had it.
    s8 rejoin = 0;
    u8 left_pits = 0;
    s32 rejoin_end = -1;
    // Off the start: 2 before the car first drives, 1 while it keeps the lane it started in (lane, its offset from the path;
    // lane_at, its place across the road: 0 the right edge, 1 the left), drifting onto the line when there is room, until the path point where the first braking zone starts; then 0.
    u8 launch = 2;
    s32 launch_end = -1;
    F lane, lane_at, launch_t;
    // Easy and Normal's mistakes: the laps it has run past the path's start, and the slip it is making in this stretch of
    // it (0 none, 1 braking early and slow through the corner, 2 running wide out of it).
    u16 lap = 0;
    u8 slip = 0;
    // Practice: what each path point saw this lap (bit 0 over the limit: slid, ran wide, off the road or a wall; bit 1
    // driven), and the most grip used there.
    std::vector<u8> seen;
    std::vector<F> used;
    std::vector<F> ran;  // the offset from the line there
    F crowd; // with another car within 30 m: up to 1 over a second, and back to 0 over two (PaceProfile::room's share)
    std::vector<s8> hit; // a kerb struck it there (1 on its left, -1 on its right), or that side's wheels left the road (2, -2)
    F last_v;
    std::array<s32, 6> why{}; // (dev) the steps over the limit by reason: wide, off, rear, front, wall, braking
};

// Phase 3: after GT3's decision (ai_decide), the Pace AI's steering, throttle and brake in its place when the car races on
// its line (true). cars: every car of the race (traffic).
// all: every car's state, the others' read (and, for a car the Pace AI does not drive, its nearest point kept).
bool pace_drive(Car& c, PaceCar& st, const PaceShared& sh, std::span<const Car> cars, std::span<PaceCar> all);

// The model's first guess for a car, from its tyres, downforce and brakes as GT3's planner reads them (ai_corner_speed,
// ai_braking), before practice corrects it.
PaceModel pace_model_guess(const Car& c);

// Whether a car's tyres may suit the sharper steering (PaceProfile::sharp): a formula car's, their grip at its most at a smaller
// slip angle (0.175 rad) than the others' (0.209).
bool pace_sharp(const Car& c);

// For the race: the plan's `room`, where the car, alone, passed a wall nearer than a race leaves room for (its `ran`).
void pace_wall_room(const PacePath& path, PaceProfile& prof);

// Practice: after a lap, each point's scale up where the car had grip to spare, down before where it went over.
// Returns the points that went over.
int pace_learn(const PacePath& path, PaceProfile& prof, PaceCar& st, F top);
// Its part for the steering: moves the plan's aim out from where a kerb struck the car or its wheels left the road (st.hit).
void pace_keep_off(const PacePath& path, PaceProfile& prof, PaceCar& st);

} // namespace gt3r::sim::exact
