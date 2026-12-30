# The Pace AI

Race Edition's own CPU driver (`src/sim/exact/pace_ai.{h,cpp}`), in place of GT3's driver while a car races on its line.
Config: `[race] ai = pace` (the default) or `gt3` for GT3's own driver. Steps 1 to 3 of the plan below are done.

## Plan

1. Baseline: `gt3tool ai-bench` races CPU cars headless as fast as the host runs (8 cars, 4 laps of Trial Mountain in about
   2 s) and reports laps, wall and car contacts, time off the road and crawling, steering reversals; `trace=` writes every
   car's state each step. Harness scripts in `~/Documents/GT/gt3-pace-ai` (bench.sh, solo.sh, score.py, cmp.py).
2. Car tests, speed plan and controller on the course's existing main line (this document).
3. Its own racing line per course from the road's edges (the existing lines were drawn for GT3's driver, which cuts inside
   them; following them exactly is slower in places).
4. Racecraft: overtaking and defending by a free lateral offset from the line, in place of GT3's passing-line switches.
5. Difficulty and driver character, a menu setting (mockup first), tuning on every course.

## How it drives

- **Racing line** (step 3). The main AI line (game line 6) sampled every metre of race distance, resampled every 2 m of its
  own length and smoothed (a jump in the line's race distances would read as a hairpin): the reference. At every point the
  road is probed sideways in 0.25 m steps with the course's own ground query (EE arithmetic) as far as it stays drivable
  (tarmac, kerb, paved: materials 0, 1, 7, 8, 9; not the pit lane; not a triangle flagged 0x40, paved run-off past the
  track's edges, which a mod course's converter may mark; within 2.5 m of the height, so no bridge or road below),
  and the walls within 4 m of that height that run along the road are found. The car's centre may go to 1.1 m from a
  tarmac edge, 1.65 m from a kerb's outer edge (kerbs cost grip: Midfield lost 2 s using them), 2.3 m from a wall; a
  point narrower than that (a pit lane's split) is left free. Within that corridor the least curving line (sum of squared
  second differences) by accelerated projected gradient steps (Nesterov), 400 on every 32nd point, then every 16th, ...
  down to all; then resampled and moved off any wall it still passes within 2.3 m of. About 0.2 s a course.
  GT3's own lines run within a metre of the inside edge or the wall in most corners, and cut inside them on the way in;
  the racing line uses the whole width instead.
- **Model and plan.** Grip a(v) = lat (1 + k v^2) and braking from the car's tyres, downforce and brakes as GT3's planner
  reads them (`pace_model_guess`); each path point's cornering speed times a learned scale; braking back from every point
  within the grip its cornering leaves (a friction ellipse), round the lap twice.
- **Practice** (`pace_practice`, race.cpp): when a race is built, each distinct CPU car (same parts, settings, ballast) drives
  alone on the course, up to 12 laps (about 2 s of host time). After each lap a point's scale goes down 4 % (tapering over the
  40 m before it) where the car ran wide on a corner's outside, ended up more than 2 m off the line, slid (rear slip angle
  past 1.25 x the tyres' peak, fronts past 1.5 x), was still too fast while braking hard, or hit a wall; up 0.8-2.5 % where
  every point near it was driven within 75-92 % of the tyres' peak. The best lap's plan (time + 0.1 s per point over) is kept.
- **Rules 1** (`StartEntry::pace_rev`, 2026-12-27; a race recorded before it is driven as before, record version 16):
  - *Tight corners solved again.* (42 of 76 tarmac layouts) The line's measure grows with the points' spacing, which favours the inside of a tight
    corner. The line is solved three times, each from the one before, the later passes moving only points near bends tighter
    than 150 m. La Sarthe's final chicane: 52 -> 98 km/h. Some courses are quicker with one pass: `course_passes`, race.cpp.
  - *Keeping off* (`pace_keep_off`). Practice notes where a kerb struck the car (more speed lost in a step than its brakes can
    take) and where a side's wheels left the road. If the best lap had any, a second part of up to 9 laps goes on from it with
    the car steering further from those places; a point off the road costs a lap 0.02 s. The better part is kept, so a kerb
    that pays is still used. Each car learns its own: a low car (Formula Gran Turismo) avoids kerbs a GT500 car rides.
    Off on r_route5_dry (`course_keeps_off`): the Formula car's floor stuck in its chicane, the field behind it.
  - *Trials.* One best lap may be luck: the quickest three plans and the best eased 1.5 % each drive two laps unchanged and
    the best pair wins. Last, the winner is tried running wide 10 % over the plan onto long straights; before, every car did
    that in races, untried (High Speed Ring: 58.7 s in practice, 61 s in the race).
- **Rules 2** (2026-12-27, record as rules 1's; the rest of rules 1 unchanged): *sharper steering for formula tyres.* Those tyres
    are at their best at a smaller slip angle (0.175 rad, the others 0.209), and the steering below turned such a car in early:
    it ran 1 to 1.5 m inside its line through tight corners and struck the inside kerbs (Hong Kong's last chicanes: 68 -> 51 and
    58 -> 37 km/h). A car on them practises three times: as before, and with twice the yaw feedback and the curvature seen 0.3 or
    0.6 as far ahead (`PaceProfile::sharp`); the quickest plan is kept, the plain one within 0.2 %. Formula Gran Turismo alone,
    76 layouts: -1.3 % mean, 69 quicker or level, worst +1.2 % (r_20r60r_gt4), Hong Kong 67.6 -> 64.5 s. The same steering made
    GT500, Le Mans and GT300 cars 0.3-0.9 % slower, so they keep the plain one.
    Not at Laguna Seca (`course_sharp`): Formula fields bunched up at 2.4 km more often.
- **Rules 3** (2026-12-28, record as rules 1's): *a course's own corrections* (`PaceNudge`, `course_nudges`): smooth sideways
    moves of the finished line at chosen places. Seattle so far (the user: turn 2 and the double left down to the back straight
    slow): there, and in the chicane after that straight, cars ran up to 1.8 m inside the line onto kerbs. Found by driving
    (CMA-ES over the spline's knots, 28 m apart; each place scored on its own section's time and the straight after it, six
    cars, three laps each; the search's mean, not its luckiest line). Alone, 11 cars: -1.3 % a lap, all quicker; Mobil NSX
    92.05 -> 90.2 s, Formula Gran Turismo 73.7 -> 72.6. Fields of 16 and 32 (Formula, GT500, Le Mans, road): mean lap 0.5 to
    2 % quicker, walls 0.05-0.37 a car-lap (0.06-0.28 before). GT3R_PACE_NUDGE (dev) tries others on any course.
- **Rules 4** (2026-12-29): *a downloaded course's own line.* A course file that says `pace_line=given` (slot 47, key=value lines after
    "GT3R") is driven on its main line as its maker drew it: smoothed (14 passes) and kept off walls, not solved again
    (`pace_path`, 0 passes), and cars race side by side within 5 m of it. The converter writes it into every GT4 Revisited mod
    course: their paved run-off reads as the track's tarmac, and our line cut across it (Yas Marina: up to 22 m from the mod's).
    32 cars, median and furthest distance from the given line: Yas Marina 3.9 / 14.7 -> 0.65 / 5.2 m, Spa 0.8 / 18.6 -> 0.45 / 5.5,
    Interlagos 1.8 / 8.1 -> 0.7 / 5.3, Bathurst 0.6 / 6.3 -> 0.45 / 6.3. A Corvette alone: Yas Marina 111.1 -> 114.3 s, Spa 135.9 -> 140.5,
    Bathurst 127.7 -> 127.7, Interlagos 97.3 -> 95.3. The disc's courses and our own mods' (Spa 2013, Interlagos, Adelaide) are as before.
- **Rules 5** (2026-12-30): *walls in traffic.* Alone no car touches Seattle's walls, but it takes the inside of some corners a
    metre inside its line and passes the wall with 0.4 m to spare; in a field of 32 a nudge or a pass put it in (61 of 79 hits at
    three places). Practice now keeps where the car ran alone (`PaceProfile::ran`) and all is measured from there. With another car
    within 30 m (`PaceCar::crowd`, in over 1 s, out over 2): the car keeps 2.4 m from such walls (`pace_wall_room`: centre to
    wall, 1 m of change at most, from 0.6 s before to 8 m past); one that would come nearer than 2 m within 1.3 s steers off it
    and, only where steering will not do it in the time left (0.4 m + 1.5 t^2), lifts up to 15 %; a pass does not start where the wall leaves no room for it (`wall_slack`, 3 s ahead less 1.4 s to
    move back). Alone the car drives as before, and so does one on formula tyres, always: with the room kept it lost 2 to 3 s a
    lap and hit no less. GT Pack, 32 cars, 4 laps, wall hits a race / passes: Seattle 74 -> 23 / 101 -> 91 (4 grids). Three laps, one
    run each: Seattle reverse 52 -> 27 / 119 -> 61, Akasaka 13 -> 2 / 185 -> 148, Rome 9 -> 7 / 142 -> 168, Seoul 6 -> 2 / 113 -> 94, Hong Kong 6 -> 1 / 40 -> 43,
    New York 10 -> 8 / 133 -> 163. The first version (031d4168, a few hours) lifted for any wall it was too near: 14 hits at Seattle, but the
    field's median speed fell 14 km/h by its walls and 24 at Akasaka, and the user saw it at once; now at most 4 and 9. Judge such
    a rule by the field's speed along the lap too, not only by hits and lap times. Tried and dropped: the room kept alone too (1 % a lap slower), all passes held tighter (3 to 6 hits at
    Seattle, but half the passes). `ai-bench gt4=<iso>` with `mods=` races the GT4 disc's courses.
    *Pushes* (`course_pushes`, Seattle only so far; the user: cars slow at the left up the hill, which goes flat, and at the right
    on top): practice stops raising a corner at the first points "over the limit", well short of what it can take. After the
    trials each listed corner is tried faster on the best plan, two laps each, kept if the steps from 100 m before it to 400 m
    after it are fewer (whole laps vary by more than a corner gives) and the car's centre comes no nearer than 1.5 m to a wall. Alone,
    13 cars: turn 2 GT Pack 111-126 -> 129-139 km/h, the right 77-82 -> 83-90, laps 0.3 to 0.7 s quicker (Cerbera, M3 GTR level;
    formula cars not tried). In a pack at that speed cars ran out of road at the exit (hits there 2 -> 16 a race), so with
    others about they leave 7 % off in turn 2 (`PaceProfile::ease`): 32 cars, 4 grids, median 115 -> 132 and 80 -> 88 km/h, hits 23 -> 25, passes 98 -> 106.
- **Rules 6** (2026-12-30): *every course's corners tried faster.* What Seattle's pushes did, for the other tarmac courses
    (`course_corners`, `pace_corners.inc`; not downloaded courses that keep their own line, nor formula cars; Seattle keeps its own list). Corners
    whose stretches (100 m before to 400 m after) lie apart are tried together, two laps a batch: first at the listed share, those turned down
    at half of it. One is kept if it is quicker by a step a lap, puts no more wheels off the road, comes no nearer a wall than
    1.5 m and moves the car 3 m at most (more is another way round, a cut). The plan with all kept must then beat the old one over two whole laps; if not, those
    no quicker than at first go and it is driven again, twice at most. Practice may take three hours of driving, not one, so La Sarthe's finishes (the
    Nordschleife's still does not: its plan has no trials or tries, as before; it would load too slowly).
    *Finding them:* `GT3R_PACE_SURVEY=1 GT3R_PACE_LOG=1 gt3tool ai-bench ...` tries every corner of a course at 5, 10 and 20 % and logs a CORNER line each;
    ten cars, 68 layouts, listed where the mean gain a car was 12 ms or more. `GT3R_PACE_CORNERS="from,to,by,ease;..."` tries a list.
    *With others about* a car leaves off 35 % of what it gains at a corner, or all of it (the list's 100) where a field of 32 hit the walls more.
    A pack's plan (`PaceProfile::pack_v`, `pace_pack_plan`) brakes for that lower speed; taking it off in the corner alone (Seattle's `ease`) left
    cars braking as late as before: r_seattle 27 hits a race against 14, with the plan 16.
    *Results:* alone, nine cars (five not in the survey): -0.4 s a lap on average, up to 2.4 (r_seattle). Fields of 32, 3 laps, GT Pack and a mixed one, 68 layouts:
    mean lap -0.32 s (51 layouts quicker, 11 level, 6 slower by one race each; four of the doubtful ones with four grids: level or quicker), wall hits a race 1.97 -> 2.28,
    passes 154 -> 155, off the road as before. One race's mean lap can be 1 s out by chance (a pile-up 4), so use several grids.
    Most hits still: Opera Paris (GT Pack 15 -> 20). Not listed: Super Speedway, Motegi's oval and west course, Beginner Course, Motorland (nothing worth it). Loading: Trial
    Mountain 26 -> 30 s, La Sarthe 32 -> 52 (13 distinct cars). Dirt, ice and snow are GT3's own driver's.
- **Rules 7** (2026-12-31): *no pass for a gap that only closes under braking.* A car a little quicker than the one ahead (the
    player, say) fell away from it: into a corner the gap closes because the car ahead brakes first, it took that for being faster, pulled
    out from 0.6 to 1 s back and lost 0.2 to 0.4 s, at the same corners every lap. Now one it is catching must be 2 m/s slower than its own
    plan *at that car's place*, within 20 m, and not just given up on (`PaceShared::same_spot`). And in a corner, not yet beside it and no
    nearer for 0.7 s, it goes back to the line rather than round on the outside.
    *Results:* the same car behind itself slowed 1 to 2 %, Tsukuba: 20 to 24 m behind (median) against 35 to 39. Seattle, 32 GT Pack cars, five
    grids: mean lap -0.7 s, wall hits 25 -> 22, passes 101 -> 87. Hong Kong, Laguna, Rome, Trial Mountain (two grids): laps and wall hits level,
    contact 3 to 13 % less, passes 1 to 15 % fewer. Tried: the first rule alone (Seattle's walls 36); giving up at once in any corner (passes 67) or by any wall (40).
- **Steering.** The curvature 0.15 s ahead less the offset and heading error seen from a look-ahead of 0.9 s of travel gives
  a wanted yaw rate; the front tyres are asked for a slip angle towards it (a feed-forward share of their peak for the
  corner's lateral acceleration, a slow integral of the yaw error, a little proportional yaw feedback), never more than 95 %
  of their peak; the steering is that angle plus the front wheels' own velocity direction, slewed at the driver's rate.
- **Speed.** The plan 0.15 s ahead (scaled by the square root of the tyres' wear grip off the straights), capped behind a
  slower car within 35 m and 2.1 m sideways; full throttle 1 m/s below it, braking by the plan's deceleration plus the
  shortfall; the throttle eased when the tyres are asked for more than they have. GT3's event throttle cap (90 %) does not
  apply: the level sets the pace.
- **Racecraft (step 4).** Each car drives its own offset from the racing line (the steering tracks the line moved
  sideways, its heading led by the offset's rate). The room each side of the line is probed at every point (the same road
  limits as the line, 1.6 m from walls, the least over 6 m). A car held up - within 14 m of a slower car and itself 3 %
  under its plan for 0.3 s - pulls out before a braking zone (6 s ahead at most) to the inside of its corner, 2.6 m beside
  the other car, when that room is there; it gives up after 4 s without gaining or 20 m back, then waits 2 s. It does not
  pull out behind a car that is itself pulling out (it follows it through). Cars overlapping side by side keep 2.5 m between
  centres by steering (the one squeezed against the edge holds its line); nobody slows for a car beside it and clear of it
  (1.95 m). The offset moves at 0.8-2 m/s with 2.5 m/s^2 at most, never more than 6 m, and never more than the car can give
  back before the road narrows (1.8 m/s, answering 0.8 s late, 0.6 m kept back); the corners' speeds on the inside of the
  line are lowered for the tighter radius. Following: 4 m nose to tail (2 m after 10 s held up: the longer, the closer), down to 0.2 m as it pulls out beside
  the car it is passing; pulled out beside it, the car brakes 2 % later. Following 4 m nose to tail, down to 1.2 m after
  10 s held up. A car catching another fast (2 m/s and more, within 2.5 s of it) pulls out on the straight to the side
  with room for 1.5 s. A car with a car held up 8 s behind it pulling out beside it (nose within 8 m) lets it by: 1 m over
  to the other side and 3 % off its pace (4 s held since round 3). Round 3: a car of its own pace close ahead counts after
  2 s in its tow; with the inside of the next corner shut it goes round the outside, with no braking zone ahead it pulls
  out on the straight; room is checked only up to the braking point; a car pulling out close behind gets 1.5 m of racing
  room.
- **Levels.** Quick race's Easy / Normal / Hard / Professional: 82 / 88.2 / 93 / 100 % of the learned corner speeds and
  braking (`StartEntry::pace_pm`, recorded in replays from record version 12; `level_pace_pm` in exact_field.cpp,
  `GT3R_PACE_LEVELS="e,n,h,p"` tries others). Easy and Normal also make the odd small mistake (`PaceCar::slip`): in about
  12 % (Easy) or 5 % (Normal) of the 200 m stretches of a lap, picked from the car, lap and stretch (so a replay repeats
  them), it brakes early and runs 10 % slow, or runs 1.5 m wide of the line through the corners there. Racecraft is the
  same at every level (the user's choice). The level is recorded (`StartEntry::pace_level`, record version 13 when any car
  is below Professional). Measured (2026-12-20, `levels.sh`: an opponent's mean lap, 6 circuits x 2 cars): Hard +1.5 %,
  Normal +4.0 %, Easy +7.8 % on Professional. 16-car races, 6 circuits (sums of per car-lap): Professional walls 0.46,
  car hits 8.4, passes 426; Hard 0.19, 5.8, 362; Normal 0.12, 4.2, 338; Easy 0.05, 4.1, 385; mixed 0.20, 8.0, 529.
- **Per course.** The line's margin from a road edge is 1.1 m for the car's centre, 1.4 m on Super Speedway (`course_edge`
  in race.cpp, by the course file's fingerprint): through its long turns the car drifts a steady 0.5 m inside its line, and
  at 1.1 m its inside wheels ran on the infield grass (1.2 s a lap); 1.4 m everywhere was 0.15 % slower a lap. On Super
  Speedway (2026-12-20) the Pace AI laps 36.2 s solo (GT3's driver 38.9 s); 16 cars, 8 laps: car hits 0.62 per car-lap
  (GT3's 1.58), passes 139 (198). Its lift and brake into turns 3-4 is real: GT3's driver slows more there (190 km/h, the
  Pace AI 208).
- **GT3's driver underneath.** It still runs every step: the start hold, the pit lane and stop line, the recovery after a
  spin or crash (its state), its line bookkeeping. The Pace AI hands back to it in the pit lane, in recovery, more than 12 m off
  its path, and on dirt courses.
- EE arithmetic throughout (ee::F): the same on every host, so replays and online races' CPU cars agree.

## Results of rules 1 (2026-12-27, ai-bench)

76 tarmac layouts (GT3, GT4, mod), rules 0 -> 1. Alone (6 cars from a road Skyline to the Formula Gran Turismo, 3 laps, a course's better
of one and three passes): quicker or level on 75 of 76, up to 2.3 % a lap; r_route5 0.5 % slower. Fields of 16, 3 laps, before
eight courses went back to one pass: GT500 and Le Mans cars mean lap -0.24 %, car contacts 0.84 -> 0.81 a car-lap, time off the road
0.93 -> 0.43 s; Formula Gran Turismo -0.99 %, contacts 0.99 -> 0.83, off 2.9 -> 1.2 s, passes 43 -> 37. Check fields at several sizes for
places where many cars all but stop: solo laps do not show them (the Nurburgring, r_route5_dry). Known, as with rules 0: Formula
fields at the Nurburgring (11.9 km), Laguna Seca (2.4 km) and Assisi (2.7 km). Practice takes about twice as long.

## Results (2026-12-19, ai-bench)

Run-off (2026-12-20, the user racing a mod course whose run-off is tarmac and whose walls do not collide): the line took
the paved run-off as road (7 m past the track's edge out of a hairpin, the inside of a chicane cut across its painted
kerbs). The probe now stops at road triangles flagged 0x40 (`kRunOffFlag`); the course's converter marks tarmac more than
0.3 m and kerbs more than 1 m past its own track edges. 24 cars, 5 laps: time with the car's centre over 1 m past the edge
9 s -> 0 a car-lap, no walls, car contacts 2.3 -> 1.8, passes 258 -> 164 (less room), the best lap 0.7 s slower. Courses
without the flag are unchanged (the disc's have none).

More aggressive (after the user's races, 2026-12-19): 24 mixed GT500 cars, all Professional, grid as listed, 9 courses
(f24.sh): passes 246 -> 425, walls 0.06 -> 0.09, car contacts 2.4 -> 4.3 (GT3's driver 39.8). Mixed levels 64 -> 164
passes, contacts 1.65 -> 3.69; same level 23 -> 51, 1.55 -> 2.17. Many passes go both ways between cars with different
strengths (straight against corner speed).

Loading (2026-12-20): practice runs as the race is built (7.5 s for 23 cars at Autumn Ring Mini, 22 s at Trial
Mountain). Its replay straight after used to practise again; the race's plans now ride on its in-memory record
(RaceRecord::pace, never written) and the replay reuses them (a replay read from a file practises, as before; test
pace_ai_replay_reuses_plans). Every rebuild of the race (qualifying, free practice, settings applied,
a restart) practised again too: the plans are now kept for the run of the game by what each practice drove (practice_setup:
the car as raced, the course, the rules; not the session, which practice no longer sees), so each car practises once per
weekend (sim::exact::clear_practice_cache forgets them). Practice ignores what does not change its own run: the race's stay-out lap and
the stops' tyre sets. The practices run several at once (up to 8 threads, one fewer than the cores; GT3R_PACE_THREADS=n),
each car alone on its own copy of the race, so every plan is the one practising alone gives: 32 cars at Trial Mountain
load in 8.8 s rather than 33 s, the same race either way (test pace_ai_replay_reuses_plans). While the cars practise the race screen draws a loading screen between practice laps
(sim::exact::set_pace_progress, App::draw_interim, RaceScreen::render_practice; GT3R_INTERIM_SHOT=<png>:<n> saves one).

Fast corners onto straights (the user, 2026-12-20: Trial Mountain's last chicane and first corner are flat out in a
muscle car, the AI braking): the plan is learned on the line, and practice cuts a corner's speed when the car runs 1 m wide
of it, though the road there has 15-20 m to spare and a straight follows. Forced flat out, the Charger ran 2.5-4 m wide and
was 0.4 s faster. Loosening practice's checks (wide only past the room; to the tyres' limit before straights) did not
converge in 12 practice laps and lost time elsewhere (the road RX-7 up to 1.8 s), so practice is unchanged; in the race a
corner with no braking zone in the next 400 m of the plan and 3 m of road on its outside is taken 10 % over the plan. Solo:
6.24 -> 6.52 % faster than GT3's driver, no walls; Trial Mountain chicane 152 -> 159 km/h, first corner 151 -> 157 (Charger,
0.5 s a lap). f24: 1403 passes, walls 0.43 (unchanged).

Third round (the user: still processional, at Hong Kong and Autumn Ring Mini with 24 American cars). Traced: held cars
wanted to pass thousands of steps but found no room on the corner's inside (the car ahead already there, coming off the
corner before); the ones that pulled out never drew alongside. Scored on the two races x 4 grid orders x 4 laps
(multi.sh): 295 -> 441 passes, walls 0.01, contacts 7.3 -> 10.1. f24: 1045 -> 1237 passes, inversions 698 -> 616, walls
0.43 and contacts 11.5 unchanged; same level: 88 -> 161 passes, walls 0.27 -> 0.66, contacts 5.1 -> 8.5. Tried and
dropped: corner-to-corner pace variation and later braking when attacking (both fewer passes).

Off the start (2026-12-21; GT3R_PACE_LAUNCH=0 turns it off, to compare): every car used to steer for the line at once, the grid
squeezing into one file within 3 s and the boxed-in cars lifting. Now each keeps its grid slot's place across the road (`lane_at`:
the line itself crosses the road, so an offset from it would not do; the road's width the median over 60 m each way) for 1.5 s, then
drifts towards the line at 0.8 m/s while no car is within 3.8 m on that side, 14 m ahead or 10 m behind (more when closing), until
the first braking zone (85 % rule, as `rejoin_end`). Cars on the line hold their place too, or the line carries them into their
neighbours. A slot out past the road's edge joins the lane along the edge at once. 16 GT500 cars, off -> on, the slowest car at 3 s:
Laguna Seca 67 -> 82 km/h, Grand Valley 69 -> 84, Suzuka 76 -> 84. Contacts in the first corners and the rest of lap 1 are up on
some courses (more cars side by side). From the
grid the Pace AI drives a car up to 25 m from the line (12 m otherwise): on Trial Mountain slot 31 of 32 is 14 m off it, and GT3's
driver, which had it, crept for 8 s. Checked on 85 courses with 32 cars (`ai-bench secs=28`): no car left standing on tarmac but in
the queues of Capri's and Assisi's narrow streets.

Lapped cars (2026-12-21; GT3R_PACE_LAPPING=0 turns it off, to compare): a car with one a lap or more ahead within 30 m behind
starts no pass of its own, moves 1.5 m off the line away from that car's side and lifts 3 % once it is within 10 m. The car lapping
it goes for the pass at once, from 18 m back (12 m otherwise), and tries again after 0.5 s (2 s). `laps_car`: the race distance
between them less that on the road, held 0.5 s (laps and metres turn over a moment apart at the line). ai-bench's LAPPING line:
16 cars of Le Mans, GT2 / GTS and GT2 / GTS B, seconds from 40 m behind to 8 m past, off -> on, 14 or 16 laps: Trial Mountain
17.7 -> 14.1, Laguna Seca 21.0 -> 16.2, Seattle 19.4 -> 16.2, Suzuka 15.1 -> 13.7, Midfield 19.5 -> 15.0, Grand Valley 19.8 ->
18.5; car contacts per car-lap 0.21-0.33 -> 0.21-0.35. No lapping: the same race to the bit. Tried and dropped: a bigger lift from
further back, and pulling out into less room (slower lapping on Trial Mountain, more contact).

Second round (the user: half the field stuck behind a slow car at Hong Kong; contact acceptable): the user's race
replayed (hk.sh: 24 GT500 cars with the GT4 ones, ai-bench mods= and slot=): the Amuse S2000 GT1, 3 % slower (corner
car: slow on the straights) held 9 cars for 10 laps. Catching, 1.2 m follow when stuck and letting long-held cars by:
35 -> 90 passes there, 4 cars by it, no wall contact. f24: 425 -> 1045 passes, walls 0.09 -> 0.43 (most at Seattle and
Akasaka), car contacts 4.3 -> 11.5 (GT3's driver 39.8).

After step 4: mixed levels (pole Professional, then 3 Easy, Medium, Hard, 2 Professional; NSX, 6 laps, 13 circuits):
64 passes, wall contacts 0.04 and car contacts 1.65 (sums of per car-lap) - without racecraft 0 passes, 0 and 2.4; GT3's
driver 514 passes (mostly swapping back and forth: its finishing order is no closer to the levels'), 1.6 and 19.9. Same
level, 8 cars: 23 passes, wall 0.25 and car 1.55 over 26 runs (GT3's driver 2.5 and 38), laps 0.9 % quicker than after
step 3. Solo unchanged (6.2 % faster than GT3's driver, no wall contact). Following closer than 4 m nose to tail triples
the car contacts; the passes it brings are not worth it.

After step 3: solo, 13 GT3 tarmac circuits x 2 cars: 6.2 % faster than GT3's driver (2.6 % on GT3's lines), every pair at
least 3.3 % faster, no wall contact in 26 runs. 8 cars: 6.25 % faster, wall contacts 2.5 -> 0.06 and car contacts 38 -> 0.3
(sums over the runs, per car-lap). GT4 courses: 1-5 % faster than on their main lines (Sarthe and Hong Kong 4-5 %).

After step 2:

Solo, 3 laps, GT500 NSX and road RX-7 on 13 GT3 tarmac circuits: 2.6 % faster than GT3's driver on average, 1 wall contact.
8 cars, 4 laps: faster on 22 of 26 course/car pairs; car contacts per car-lap down from 0.5-5.5 to 0-0.6. GT4 courses
(8 cars): 5-10 % faster, car contacts from 1-15 per car-lap to 0-1.8 (Hong Kong 3.8 -> 0.08). Pit stops work as before.

Known: passing is cautious - a car only a few % faster often stays behind for laps (the same car is no faster on a
straight; it gains only braking and mid-corner). The line is least curvature, not least time: a
little slow where a corner's exit leads onto a long straight (a later apex would pay).
