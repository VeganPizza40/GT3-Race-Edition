# Phase 5: sim race features

Order of work (each step builds, is tested headless and is committed on its own):

## 5.1 Multiclass (done 2026-12-09)

Up to **4 race classes** in one race (classes from `CLASSES.md`), like an endurance or IMSA field.

- **Setup.** The custom race's **Classes** row opens a page: Multiclass on/off and classes 2–4 (your car's class is
  class 1). The opponents are shared out evenly between the classes, each class's cars picked as "Same class" picks
  them. The grid starts the classes in blocks, the fastest class (by its cars' power-to-weight) in front; within a
  class the Grid order row applies.
- **Race HUD.** The position counter counts **your class only** ("2nd" = second GT300 car); no extra tag (tried and
  dropped: it crowded the rank corner). The gap shown at each split and at the line is to **your class's** leader
  (or, leading, to your class's second car), with that car's picture.
- **Qualifying.** The gap at each split and at the line is to **your class's pole lap** (its fastest lap's
  splits), the pole message is per class ("… on GT300 pole"), and the grid is set by class blocks, then lap time.
- **Results and the race menu's list.** Each car with its class and class place ("GT300 P2"), in the overall order.
- **Single-class races** are unchanged.

## 5.2 Race weekend (done 2026-12-09)

The custom race's **Weekend** row (was Qualifying) opens a page: **Practice** (off, 5-60 minutes) and **Qualifying** (off,
untimed as GT3's QUALIFY, or 5-30 minutes).

- **Practice** starts by itself when the race loads, the whole field on track; it sets no grid and its times show on
  the race menu's list. Leave it from the pause menu at any time.
- **Qualifying** is the race menu's QUALIFY, once: the grid by best laps (in multiclass, by class then lap time).
- **Timed sessions** call "5 minutes left" and "1 minute left" on the event display, then the chequered flag: the lap
  the player is on finishes the session (3 minutes after the flag at most, for a car left in the pits).
- Then START: the race from the qualifying grid.

## 5.3 Rules and penalties (skipped, 2026-12-09)

Not for offline races: the AI could not follow them, and against the AI cutting the track only cheats the player out of
a good race. Track limits, contact and pit-lane penalties and flags belong to a future online mode (not planned yet).

## 5.4 Championships (draft)

A series of rounds with one field, points per finish and standings between rounds. GT3's own championship rounds
(GT mode) already work in the race: the points before the round on the race menu, the round's points and the totals on
the results pages (`GameRequest::champ_round`, `champ_points`, `champ_table`). The new work is on Quick race's side:
building a championship, running it round by round, and its standings.

### Building one

A **Championships** list on Quick race next to the saved custom races: New, then a setup page:

- **Name**, **rounds** (2-12): each round a course and its laps (the course picker, as the custom race's).
- **The field, for the whole series:** your car, the class or theme (or multiclass, up to 4 classes), the opponents
  (count, skill, cars picked as the custom race picks them). The same cars and drivers every round, as a real series.
- **Each round's settings** default to the series' (weekend sessions, time of day, tyre wear, BoP) and can be changed
  per round (a night round, a longer endurance finale).
- **Points system:** a few presets: GT3's (10-6-4-3-2-1), F1's (25-18-15-12-10-8-6-4-2-1), IMSA-style (35-32-30-28 ...,
  every finisher scores); optional +1 for pole and for fastest lap.

### Running it

- The championship's page shows the next round, the **standings** and the rounds done (each with its winner).
- **Next round** starts it as a custom race (with its weekend, if set); the race menu shows the points so far.
- After the race: the round's points and the new totals on GT3's results pages, then back to the standings.
- **Multiclass:** points and standings per class (your class's table first).
- **Saved after every round** (config, like the custom races): leave and continue later. Restart and Delete on its
  page. A finished championship keeps its final standings until restarted.

### Out of scope for now

Prizes or unlocks (no career mode), driver names (the cars are the entrants), custom points tables (presets only),
dropped worst results.

### Open questions

1. Points presets as above, or one fixed system?
2. Should the field be fixed for the whole series (my suggestion), or re-picked each round?
3. Retiring from a round: no points (my suggestion), or a quit counts as last place?
