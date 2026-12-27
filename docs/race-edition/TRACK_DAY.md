# Track Day

An open session with traffic: no grid, no flag, no finish. Setup page: `Page::TrackDay` in `src/app/screen_quick_race.cpp`
(config keys `[quickrace] day_*`). Session: `src/app/screen_race_day.cpp`. The day's laps: `src/race/track_day.h`.

- **The session** runs on GT3's free practice (`Conductor::FreePractice`) with `RaceSetup::track_day`. The player starts in
  the pit box, or on track (`day_on_track`: a rolling start, driven by the AI for 3 s). It is not recorded.
- **Traffic** (`day_traffic`, `ExactRace::day_step`): now and then an AI car is asked in by the pit request bit, stands in
  its box for 12-50 s, then goes out. At most four are in at once, one a box. 25 minutes with 31 cars at Trial Mountain:
  every car came in and went out again.
- **The pit menu** opens a second into the player's stop, or from the pause menu ("Return to the pits"). Tires and heading
  out are at once (`fit_tires`, `to_pit_box`). Another car, other traffic or another time of day ends the session and the
  page starts the next one with the same `TrackDayLog`, so laps, best times and the clock go on.
- **No pit boxes** (dirt and snow, Amalfi, Aria): the player starts on track and the AI's cars stay out. The pause menu's
  "Change car or traffic" opens the pit menu, and new tires there start the session again.
- **Tests:** `GT3R_QUICKRACE="page=day,course=trialmt,laps=<other cars>,place=2 (on track),start"`; `GT3R_DAY_LOG=<s>` logs
  every car's pit state each 10 s and asks the player in at `<s>`. A GT4 course needs `[gt4] disc` in the test's config.ini.

## Checking it with a driver on the player's controls

`gt3tool day-check <iso> <course> <car> [file=<course file>] [others=N] [kmh=K] [mods=dir] [trace=1|all]` runs a day without the
renderer: out of the box, a lap on the pad's inputs, into the pit lane, the stop, out again, "Return to the pits" and out
once more; then a start on the track. A GT4 course is a `file=` (`gt4/files/<label>`). All 97 courses in half a minute, seven at once.
(The first tests had the AI drive the player's car, which hid all of these, fixed 2026-12-27:)

- The setup page looked at the wrong lines of the course file (its lines 2 and 3 are the game's 3 and 4), so GT4 courses had
  "No pits here": `course::AiLines::has_pit_box`.
- A start on the track was never handed to the player: `race_mode_start` counts `ai_hold` down in a free practice too.
- "Return to the pits" left the collision outline on the track; swept to the box it hit walls and moved the car
  (`ExactRace::to_pit_box`).
- Spa's lane distance leaps past the player's box in one step: served there (`tick_pit.cpp`).

The pit menu's Gearbox, Stability (ASM) and Traction (TCS) act at once (`ExactRace::set_aids`: the car's aids block, built each
way as the day starts) and are kept for the day (`TrackDayLog::manual`, `asm_on`, `tcs_on`), a change of car included. The next
day starts on the game's options again (the gearbox: the setup page's).
