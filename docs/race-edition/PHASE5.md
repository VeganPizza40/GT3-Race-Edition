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

## 5.2 Race weekend

Practice → qualifying → race as one event: practice with the field on track, a timed qualifying session (minutes, not
laps), then the race from the qualifying grid; the results of each session kept.

## 5.3 Rules and penalties

Track limits (corner cutting: a warning, then a time penalty), collision penalties (light, for causing a hit), pit
lane speed limit, flags (blue to lapped cars, yellow after an incident); each rule on/off on the custom race page.

## 5.4 Championships

A series of races (courses, laps, class or theme, multiclass too), points per finish (per class in multiclass), a
standings table between rounds, saved like the custom races.
