# The Pace AI

Race Edition's own CPU driver (`src/sim/exact/pace_ai.{h,cpp}`), in place of GT3's driver while a car races on its line.
Config: `[race] ai = pace` (the default) or `gt3` for GT3's own driver. Steps 1 and 2 of the plan below are done.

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

- **Path.** The main AI line (game line 6) sampled every metre of race distance, resampled every 2 m of its own length and
  smoothed (a jump in the line's race distances would read as a hairpin), then moved off any wall within 2 m (the course's
  wall polylines; each push spread and smoothed so the two sides never fight).
- **Model and plan.** Grip a(v) = lat (1 + k v^2) and braking from the car's tyres, downforce and brakes as GT3's planner
  reads them (`pace_model_guess`); each path point's cornering speed times a learned scale; braking back from every point
  within the grip its cornering leaves (a friction ellipse), round the lap twice.
- **Practice** (`pace_practice`, race.cpp): when a race is built, each distinct CPU car (same parts, settings, ballast) drives
  alone on the course, up to 12 laps (about 2 s of host time). After each lap a point's scale goes down 4 % (tapering over the
  40 m before it) where the car ran wide on a corner's outside, ended up more than 2 m off the line, slid (rear slip angle
  past 1.25 x the tyres' peak, fronts past 1.5 x), was still too fast while braking hard, or hit a wall; up 0.8-2.5 % where
  every point near it was driven within 75-92 % of the tyres' peak. The best lap's plan (time + 0.1 s per point over) is kept.
- **Steering.** The curvature 0.15 s ahead less the offset and heading error seen from a look-ahead of 0.9 s of travel gives
  a wanted yaw rate; the front tyres are asked for a slip angle towards it (a feed-forward share of their peak for the
  corner's lateral acceleration, a slow integral of the yaw error, a little proportional yaw feedback), never more than 95 %
  of their peak; the steering is that angle plus the front wheels' own velocity direction, slewed at the driver's rate.
- **Speed.** The plan 0.15 s ahead (scaled by the square root of the tyres' wear grip off the straights), capped behind a
  slower car within 35 m and 2.1 m sideways; full throttle 1 m/s below it, braking by the plan's deceleration plus the
  shortfall; the throttle eased when the tyres are asked for more than they have. GT3's event throttle cap (90 %) does not
  apply: the level sets the pace.
- **Levels.** Quick race's Easy / Medium / Hard / Professional: 92 / 95 / 98 / 100 % of the learned corner speeds and braking
  (`StartEntry::pace_pm`, recorded in replays from record version 12).
- **GT3's driver underneath.** It still runs every step: the start hold, the pit lane and stop line, the recovery after a
  spin or crash (its state), its line bookkeeping. The Pace AI hands back to it in the pit lane, in recovery, more than 12 m off
  its path, and on dirt courses.
- EE arithmetic throughout (ee::F): the same on every host, so replays and online races' CPU cars agree.

## Results (2026-12-19, ai-bench)

Solo, 3 laps, GT500 NSX and road RX-7 on 13 GT3 tarmac circuits: 2.6 % faster than GT3's driver on average, 1 wall contact.
8 cars, 4 laps: faster on 22 of 26 course/car pairs; car contacts per car-lap down from 0.5-5.5 to 0-0.6. GT4 courses
(8 cars): 5-10 % faster, car contacts from 1-15 per car-lap to 0-1.8 (Hong Kong 3.8 -> 0.08). Pit stops work as before.

Known: cars do not pass yet (step 4) - they queue behind a slower car; a few corners are slower than GT3's driver where it
cuts inside the line (step 3); Seattle reversed is about 1 % slower.
