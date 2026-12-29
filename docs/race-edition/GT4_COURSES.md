# GT4 courses

With a Gran Turismo 4 disc as well as GT3's, the player's GT4 courses race in Race Edition. Nothing of either
disc ships: every course is built on the player's machine from their own discs.

## Status

1. **Converter (done).** `src/gt4/course_import.{h,cpp}` makes a GT3 course file from a GT4 course: GT4 Revisited's
   readers (`src/gt4r`) read the disc, the scenery becomes slot 1's `.glb` (layers scenery, backdrop, sky), GT4's
   road (RNW4) becomes GT3's road section (GTRW, slot 28), and GT4's own driving lines (`crs/<name>.ad`) become GT3's
   drivers' file (slot 31: GT4's main line 6 as file line 5, its passing lines 1 / 2 as file lines 0 / 1 by side).
   Skies, smoke, lighting and driver sets come from a GT3 donor course (Trial Mountain) for now.
   `gt3tool gt4-course <gt3 disc> <gt4 disc> <course> <out>` writes one; Tsukuba takes about a second.
2. **The GT4 disc setting and the course cache (done; settings rows awaiting approval).** `[gt4] disc` in the config,
   set on Settings > Disc & saves > Gran Turismo 4 ("Add your GT4 disc...": the image is checked to be Gran Turismo 4
   with every listed course). `src/gt4/gt4_courses.{h,cpp}` puts the listed courses into the game as Vfs generated
   files (`Vfs::Generated`): each course's definition (<data dir>/gt4/courses/<label>.ini) and its course file, made from
   the disc the first time the game reads it into <data dir>/gt4/files/<label> (Tsukuba: 0.6 s) and read from there
   after, while the converter's version and the disc path are those it was made with. A course made before races with
   the disc away. The list: `gt4::course_list()` (a course joins once raced and its AI checked).
3. **Names, logos and maps (done).** Each listed course's definition names pictures made from the GT4 disc into
   <data dir>/gt4/pictures when missing: its logo (`piece/crs_logo/<crs>.img`, also the strip's tile, as GT3's
   courses' tiles are their logos) and its map (`piece/crs_map`). `gt3tool gt4-pic` / `gt4-ls` look at the disc's
   pictures. Not yet: a still behind the picker and on the race page's course card (GT4 has a photo of
   `tsukuba_wet` only, in an event flyer's frame).
4. **GT4's own skies and lighting (done).** The converted file holds GT4's scenery in the slots GT3 draws each
   part from, each a one-layer .glb: the race view's (1), the backdrop (22, which was missing before), the sky
   (21), the cars' reflection picture's scenery and sky (5, 23) and the mirror's sky (24). GT4's `Env0` replaces
   the donor's from +0x10 to +0xF40 (GT4 Revisited's course.md: every field GT3 reads is at the same offset):
   fog, far clip, car and scene lights, sun, shadows, mirror fog. GT4 keeps colours at half strength for its
   picture's multiply by +0x38; the scenery's colours (`scenery_color_scale`), its fog and its lights already
   come out at GT3's strength, but the sun's disc is drawn before that multiply in GT4, so its gain (+0x9D8) is
   doubled. Still the donor's: the tyre smoke texture (26) and the driver sets (37-40). Not carried: the scenery's
   CLUT animations (Tsukuba: two textures, most likely the start lights; `build_course_model` can now return
   them). The race view's scenery is built with the engine's road sheen (`ModelOptions::sheen`): GT4's second,
   lit pass (kind 4, ALPHA 0x58) over the road, kerbs, fences and advertising boards is added where the base
   pass's frame alpha lets it. Left as an ordinary blended layer it covered what was under it, and Tsukuba's
   boards, kerbs and Dunlop arch came out black (converter version 4).
5. **More courses (first batch done), then GT4 cars.** Listed: Tsukuba, Suzuka, Fuji Speedway 2005 and 90's, Twin
   Ring Motegi Road Course, Infineon Sports Car Course, Autumn Ring, Hong Kong. Each was raced headless (two cars,
   three laps, then a 32-car field on four of them) with no car stopping on the road. What the batch needed:
   - **Crossings.** The main line's heights are followed along the road (of the road's vertices near each point, the
     one nearest the previous point's height), and a triangle's lap distance is its nearest point on the line's steps
     with height weighted 10x. Before, Suzuka's bridge took the lower road's segment and the cars stopped under it.
     GT4's gates are no height guide: Infineon's are flat, 20 m above the road.
   - **Speed adjustment -128** on a line point means GT4's drivers pass over it when they plan their speed (GT4
     Revisited's `drivers.cpp`): written as 0. Copied as it was, it read as 128 km/h slower and the cars crawled at
     20 km/h into Fuji's, Motegi's, Suzuka's and Hong Kong's corners.
   - **Driver sets**: GT4's bytes 0-8 and its corner bonus (15, 17: none) over the donor's; the donor's 20 km/h bonus
     took the cars wide in hairpins, where they stopped at the apex and backed up.
   - **Made in the background**: `gt4::Prebuild` makes the courses not cached yet on its own thread when the disc is
     opened (about 8 s for the eight), so Quick race does not wait for them.
   Still: in a 32-car field a car that is hit and spins can take GT3's drivers half a minute to get going again (Motegi);
   that is GT3's drivers in a crowd, not the course. Fuji's two layouts share GT4's one logo in the course strip.
   Since: GT4's coplanar overlays marked across the meshes (Motegi's road shook); the passing lines' sides by the sign
   of each point's offset, not the mean (Fuji 2005's were swapped and its cars swerved into each other); grid places 7
   and 8 a row behind 5 and 6, 2.5 m clear of the walls (Hong Kong's grid went single file); GT4's course video
   (`mpeg/main/<crs>.pss`, its first field) behind the course picker and on the race page's course card; GT4's race
   display map (slot 33, `GTCM`, the same layout and transform as GT3's).
6. **The city courses.** New York, Seoul Central, Opera Paris and Côte d'Azur (`montecarlo`), raced with 2 and with
   32 cars over 4 laps: every car finishes, reversing 0.03-0.06 % of the samples. Costa di Amalfi (`capri`) and Citta
   di Aria (`assisi`) needed GT4's lines fitted to GT3's drivers (`fit_lines_to_gt3`, converter version 11):
   - Amalfi's double hairpin turns on 5.6-8 m. At the speed the radius gives, GT3's drivers (who aim a few metres ahead
     and take a corner's speed from its arc) reached the apex 2 m wide, their aim swung past the 60 degrees at which
     they brake (`tick_ai.cpp`, `DecideK::theta`) and they stopped and backed up every lap. Arcs under 9 m (only
     Amalfi's) are now 15 km/h slower. Widening the arcs instead moved the stop with them.
   - Aria: from 210 km/h into the S after the long straight the cars hit a building's corner that juts in 1.3 m inside
     the line. That place's two points move 1.5 m out from the arc's centre, the first 10 km/h slower (a fix by course
     and place). More, or more points, was worse; a shorter look ahead made the cars weave all round the lap; a general
     rule for walls or wall corners inside the bends also picked places on Hong Kong and Seoul that race well.
   With 32 cars, after the start: Amalfi reversing 0.68 % -> 0.39 % of the samples (at its hairpin 186 -> 13), Aria
   0.75 % -> 0.51 %; Aria's S is still where a crowd bunches. Aria's last grid rows (23-31) stand in the bend 200 m
   behind the line and back up for the first few seconds (the game's made grid).
7. **Color animations.** GT4's CLUT animations (flashing lights, signs, the start lights; GT4 Revisited's course.md
   "Color animations") go into each part's .glb with the shared layout (docs/formats/gltf.md "Color animations"), and
   the course reader (`load_glb` with `GlbOptions::clut_sets`) gives them back on the textures as it numbers them, so
   `CourseScene` plays them as it plays a GT3 course's. Tsukuba's start signal (2 animations), Hong Kong 11, New York 8,
   Seoul 7, Opera Paris 1, Côte d'Azur 15, Motegi, Infineon and Autumn Ring one set each. Converter version 10.
8. **Animated models (converter version 12).** GT4's flags, banners, turning signs and people are models whose draw
   programs take a key shape, a blend weight or a turn from registers the set's scripts set every frame. The converter
   plays them with GT4 Revisited's player (`src/gt4r/race/animated_models.*` and `formats/model/model_script.*`, copied;
   ours: no cars, a thread-local random generator) in `src/gt4r/race/animated_bake.cpp`: 40 s at 60 frames a second
   with no car near, each model's loop found (the shift after which its poses come closest again), and the loop kept
   as a GT3 moving part, a wave (animator type 7) of 8-32 poses each morphing into the next. A model with no loop in 20 s
   keeps the last 20 s played, its last pose morphing into its first; one whose pose never changes is kept as that
   pose. They go into the race view's .glb as a layer of their own, "animated" (its model holds only their pictures),
   and leave the still scenery; `build_course_model(..., moving_parts)` reads the layer with the exact reader
   (`load_glb_model`) and `CourseScene` plays the parts with the scenery's moving nodes (restart, photo mode's state).
   Seoul: the turning sign (12.5 s a turn) and 13 banners; New York 81 (flags, banners, flag-wavers); Aria 63 flag-wavers
   and 136 standing people; Amalfi 8 and 156; Autumn Ring 35, Tsukuba 19, Hong Kong 7, Suzuka 3, Motegi 3. The files
   grow 25 MB in all (New York 11.6 -> 23.1 MB); New York loads 0.14 s slower.
   Not carried: what the people do as cars pass (they ask the scripts for the nearest car: here none is ever near, so
   they keep their idle poses), and Seoul's aeroplane in the sky (the sky's own set, no loop within 20 s).
9. **Hong Kong's grid (converter version 13).** GT4's 6 places are about 31 m a row apart, and the game's places past
   GT3's 8 follow the table's spacing (6-8 m a car, sim/exact/start.cpp made_grid_slot): 32 cars reached about 400 m
   back, round the S-bend behind the start straight, and cars 22-31 piled into its inside wall at the start. Hong
   Kong's 8 places are now made 6 m apart from GT4's first two (RoadInput::grid_step), so the game's follow at 6 m:
   the field ends about 186 m back, places 27-31 in the S. With 32 cars no one hits the wall; the last two lose 5-8 s
   getting going.
10. **Hong Kong's whole grid (converter version 15; 14 was taken by a reverted change, so a copy made then would have been kept).** Even 6 m a car left places 26-31 in the S, where car 26
   backed up and held the rest for 5-10 s. The converter now writes all 32 places itself (RoadInput::grid_rows,
   replacing grid_step): three abreast, 11 m a row, the lanes 5 m apart about the road's middle, the field ending
   about 120 m back, on the start straight. The game takes places past GT3's 8 from the table in our bigger fields
   (sim/exact/start.cpp, "listed"); GT3's courses have 8 places and are unaffected. In the user's 32-car event no one
   backs up at the start; the back rows wait for room and go.
11. **Hong Kong's hairpin after the long straight (converter version 16).** The lap 1 pile-up there is the same with
   the old grid, the new one and a rolling start: the field brakes from 250 km/h in a pack, cars get pushed into the
   paved run-off and back out. 15 km/h slower at the apex (`fit_lines_to_gt3`'s table): about a quarter less
   reversing there over 3 laps; other amounts, or the apex moved out into the run-off, did no better.
12. **Hong Kong: 24 cars, two abreast (converter version 17).** The grid is now 24 places two abreast, 9 m a row
   (RoadInput::grid_cars, grid_wide), all on the start straight, and a course whose table has more than 8 places holds
   no bigger field than it (course_field_size, race/exact_field.cpp): Quick race offers 23 opponents there. At the
   hairpin after the long straight, over 3 laps: reversing 49 samples (32 cars three abreast: about 90). Tried and
   left out: a wall across the hairpin's outside pocket (cars stopped against it: 70), and one rounding off only its
   corner (54).
13. **GT3's drivers at GT4's pace (converter version 18).** The AI was 3-8 % slower a lap on every GT4 course than it
   should be. The control: GT4's own Trial Mountain, Deep Forest and Laguna Seca made by the converter and raced with
   the same car (Castrol NSX, alone, 4 laps) were 5.4, 5.7 and 12 % slower than GT3's versions of them. GT4's
   driver sets were most of it: with GT3's own Trial Mountain was within 0.6 %. What mattered, of bytes 0-8, 15 and 17:
   - **The corner bonus** (15, 17). Every GT3 course gives 20 km/h (after 0-50 ticks in an arc); GT4's sets have 0.
     GT3's drivers count on it to reach the grip in a corner: without it 3-6 % slower everywhere. Now 20 km/h after
     30 ticks (Trial Mountain's; with no delay Infineon's and Autumn Ring's cars spun).
   - **Steering gain and look-ahead** (3, 8). GT4's: gain 20-40, looking 20-25 m ahead at most; GT3's: 24 and 30-60 m.
     With GT4's the cars spun every lap at Suzuka, Fuji 2005 and Infineon. Now gain 24 and at least 40 m, except on
     the walled street courses (Hong Kong, Cote d'Azur, New York, Seoul, Aria): 25 m, as a long look cuts the corners
     between walls (Aria's cars hit the building in its S every lap at 40 m; GT3's own Cote d'Azur looks 32 m). At
     25 m the circuits' cars spun. GT4's shortest look-ahead (1-3 m) stays, for the hairpins.
   - Kept GT4's: braking distance, corner speed, and the lines with their speed adjustments.
   Laps 2-4, alone, before -> after: Fuji 2005 118.8 -> 109.9 s, Amalfi 135.4 -> 128.2, Paris 92.8 -> 88.0, Tsukuba
   62.6 -> 59.2, Hong Kong 94.2 -> 89.5, Autumn Ring 87.8 -> 83.4, Suzuka 141.7 -> 135.8, Motegi 129.7 -> 124.4, Infineon
   103.0 -> 99.3, New York 108.5 -> 104.7, Cote d'Azur 109.8 -> 106.0, Fuji 90's 101.2 -> 97.9, Seoul 65.6 -> 63.9, Aria
   100.4 -> 98.5; no new place where a car stops. Controls: Trial Mountain 0.6 %, Deep Forest 1.3 % off GT3's (Laguna
   still 8 %, its line). Full fields: Suzuka, 32 cars, reversing 1.05 -> 0.73 % of the samples; Tsukuba unchanged; Hong
   Kong, 24 cars, at the hairpin after the long straight 36 -> 83 samples over 3 laps (the pack arrives faster; 25-35
   km/h slower there, a 30 or 40 m look, a later or smaller bonus: no better). Tried and left out: GT3's bonus taken
   off again in arcs under 15 m (Hong Kong's hairpin worse, Aria no better). Surfaces are not a cause (GT4's numbers
   are GT3's). Harness: a lap script racing one car (scratch, not in the repo).
   Hong Kong (both ways) looks 32 m ahead (converter 21): its streets are wide, and the field's laps were 1.2 s faster
   than at 25 m (its reverse 1.9 s), with no more incidents. At 40 m the other street courses were 0.5-5 s a lap
   slower, and Citta di Aria's cars spent three times as long crashed. Its last turn's exit (converter 20): the apex
   10 km/h slower and the exit 3 m wider, 0.5 s faster through it (fit_lines_to_gt3).
14. **Pit lanes (converter version 19).** GT4's drivers' file has GT3's pit lines with GT3's meaning (docs/behaviour/ai.md
   §2.1, §13): line 3 a lap through the pit lane, line 4 the stop line (12-13 points: the entries, the boxes, the exits;
   its box points lie exactly on GT4's pit places). They are now file lines 2 and 3 (each with its own brake
   adjustments); before, only the racing and passing lines were written, and GT3's pit lane needs both, so no car
   could pit. GT4's road flags (+0x07: bit 0 the pit lane) were already GT3's. Every course with pits has them; Costa
   di Amalfi and Citta di Aria have none in GT4. Checked headless (8 cars, Proportionate wear, Controlled tyres off):
   GT4's Trial Mountain made by the converter pits as GT3's does (4 cars against 5, 5 s each in the boxes); Suzuka 5
   cars, Motegi 4, Fuji 2005 3, Infineon 5, Autumn Ring 4, Fuji 90's 3, Tsukuba 1, Cote d'Azur 1. Hong Kong (30 laps)
   and New York had none, as no tyre wore out there. Two causes, both fixed:
   - **The lap length.** The tyre plans took a course's length from GT3's arcade lists only: every GT4 course (and a
     mod's) counted as 4000 m. A mod course's length now comes from its road when it loads (data::ModCourse::length_m,
     Quick race's course_length): Hong Kong 2870 m.
   - **How hard a course is on tyres.** The sets' distances were measured on Trial Mountain; per metre, Seoul wears
     0.44 of it, New York 0.54, Fuji and Motegi about 0.65, Hong Kong 0.66, most of GT3's own 0.8-1.0, Infineon 1.22
     (race::course_wear, measured for every tarmac course: eight GT500 cars, Controlled tyres, Proportionate, laps 1-6).
     Realistic and Proportionate scale each set's wear by it, so a set lasts its planned distance everywhere.
   After (20 laps, 8 cars, Controlled tyres off): Hong Kong 3 cars stop, New York 5, Seoul 5.
## 15. Other layouts of the converted courses

The courses above with GT4's other layouts: the same scenery, each layout's own road, walls, driving lines and pit lines
(gt4::course_list; a reverse layout has no map picture or video of its own on the disc: CourseEntry::art names the
forward course's). Hong Kong, New York, Seoul Central, Opera Paris, Costa di Amalfi, Citta di Aria and Autumn Ring
Reverse; Autumn Ring Mini and its reverse; Suzuka East and West; Twin Ring Motegi East and West Short Courses and the
Super Speedway; Fuji Speedway 2005 GT; Fuji Speedway 80's; Infineon's Stock Car Course; Tsukuba Wet (GT4's wet flag on
every road triangle: the cars lap 10 % slower). The walled street courses' 25 m look-ahead (section 13) holds for their
reverses, and Hong Kong's grid for its reverse.

Raced (8 cars, 12 laps): no car stopped for more than a few seconds before its finish on any, but Autumn Ring Mini
Reverse, where the pit wall's end faces the cars out of the last corner, 2 m outside the line: cars hit it, and a
car hit on the pit surface goes into the pit lane (tick_pit.cpp pit_lane), so they pitted on fresh tyres every few
laps. Its line there is moved 3 m in (fit_lines_to_gt3): none since. Costa di Amalfi Reverse, Citta di Aria Reverse
and Suzuka West have no stop line on GT4's disc: no stops there. Each layout's tyre wear is in race::course_wear.

## 16. The rest of GT4's courses (converter version 26)

Every GT4 course GT3 does not have is now listed. Left out: the courses GT3 has its own of (Trial Mountain, Deep
Forest, Grand Valley Speedway, Laguna Seca, Midfield, Apricot Hill, Special Stage Route 5, Tokyo R246, Seattle, Swiss
Alps, Tahiti Maze, the Test Course and Cote d'Azur, `montecarlo`, which was in until 2026-12-28), the Sarthe 24-hour layouts (`sarthe24`,
`sarthe_old24`: the same road and lines as Sarthe I and II), the Las Vegas drag strip (no lap), and the license,
gymkhana, slalom and photo-spot courses.

- **Circuits**: Nurburgring Nordschleife, Circuit de la Sarthe and its no-chicanes layout (`sarthe_old`, under the same
  track), High Speed Ring, Grand Valley East Section, El Capitan, Clubman Stage Route 5, Driving Park Beginner Course and
  Motorland, each with its reverse where GT4 has one.
- **Dirt and snow**: Grand Canyon, Cathedral Rocks Trail I and II (one track), George V Paris, Ice Arena and Chamonix,
  with their reverses. Their definitions say `surface = dirt` (`CourseEntry::dirt`), so the race is GT3's dirt race:
  dirt tyres, the dirt drivers, no tyre wear. GT3 has no snow: Ice Arena and Chamonix race on GT3's dirt.

Raced headless (2 cars, 3 laps; Nordschleife and Sarthe 2), and the tarmac courses with 8 cars over 8 laps (4 on the
long two), which also measured their tyre wear for race::course_wear (Sarthe 0.43-0.49 a metre of Trial Mountain's,
Motorland 1.72). Fixed on the way:

- **Grand Canyon**: a rock's corner 2.6 m inside its 10 m hairpin about 3 km in. The cars cut the hairpin from 20 m out
  and pushed their noses against the corner for minutes (GT3's drivers back up only after a spin or a side or rear
  hit). Our own line edit there (`kLineEdits`: the apex 4 m out, 15 km/h slower) and a 25 m look-ahead (the walled
  street courses'; GT4's own is 30, ours elsewhere 40): laps 160 s, none stuck. Its reverse and the other dirt and snow
  courses keep 40 m: at 25 m they spun and stopped more.
- **Motorland**: the pit lane leaves round the last hairpin's outside behind a thin wall, one of the loops GT3's
  collision cannot use. The cars ran wide across it, hit the outer wall on the pit surface and were taken into the
  pits (tick_pit.cpp), nearly every car every lap. That hairpin 15 and 10 km/h slower (8 cars, 6 laps: box stops 7 to
  1). Its reverse: the line 2 m off the pit entry wall's nose (time under 15 km/h 109 s to 65).
- **Nordschleife**: the right passing line 2 m further from the nose of the pit lane's wall near the lap's end, where
  overtaking cars hit it (8 cars, 4 laps: time under 15 km/h 82 s to 23).

Still: Motorland is tight, and an 8-car field spins in traffic at its fast left and into its tight right: about 2 s a
car a lap spent under 15 km/h (Tsukuba, Autumn Ring and Autumn Ring Mini with the same field: 0-4 s in all). Slower
corners there, or a 25 or 30 m look-ahead, did no better.

## 17. Off the road less on the circuits (converter version 27)

Raced in December 2026 at Infineon, High Speed Ring and Le Mans, the drivers left the road at corner after corner. A
survey of every forward GT4 course (16 road cars, 3 laps; `aiq.py` in the tuning folder counts a car's wheels on grass
or sand, or off every triangle, as a time off): 4-13 times a car a lap at the circuits, none on the walled streets. The
plots showed it is mostly the outside of the corners: the cars come in faster than they can turn, which no line edit
fixes. GT3's drivers take a corner's speed from its arc, plus the 20 km/h corner bonus, and GT4's corner speeds
(98-106 %) are for GT4's drivers.

The circuits' corner speed is now 90 % of GT4's, 90 at most (driver set byte 1), on both classes, and their reverses'.
Road cars, times off and mean lap, before / after:

| Course | Times off | Lap (s) |
|---|---|---|
| Suzuka | 367 / 74 | 165.7 / 146.4 |
| Suzuka East | 206 / 77 | 77.2 / 60.5 |
| Suzuka West | 233 / 38 | 107.9 / 96.0 |
| Le Mans | 411 / 175 | 301.9 / 287.5 |
| Le Mans (no chicanes) | 334 / 160 | 274.9 / 261.6 |
| Infineon | 326 / 221 | 117.1 / 111.9 |
| Tsukuba | 198 / 175 | 70.7 / 67.2 |
| Grand Valley East | 147 / 77 | 79.5 / 77.2 |
| Fuji 80s, 90s, 2005, 2005 GT | 43 / 9, 43 / 12, 156 / 112, 65 / 44 | 0.6-2.4 s faster |
| Motegi, East, West | 194 / 192, 142 / 101, 80 / 64 | 1.5-4.8 s faster |
| Autumn Ring Mini | 50 / 14 | 44.4 / 44.3 |
| Nordschleife | 968 / 781 | 493.9 / 483.7 |
| Tsukuba Wet, Driving Park | 273 / 259, 136 / 131 | about the same |

GT500 cars: Suzuka 160 / 67 (laps 0.7 % slower), Suzuka East 72 / 30 (as fast), Infineon 271 / 191 (0.4 % slower),
Tsukuba 210 / 190 (2 % slower), Le Mans 313 / 241 (0.7 % slower).

Tried and not taken: no corner bonus as well (half as often off again, but the GT500 cars 3-6 % slower a lap); half
the bonus (as with all of it); 85 % (the road cars slower too); Infineon at 93 (90 % of its 103: 263 times off);
GT3's look-ahead shorter (25-30 m: fewer times off, many more swerves, laps 3-5 % slower); later braking; moving
the line points out of the cuts round by round (`ilc.py`: Infineon 20.2 to 17.7 a car a lap after a round, Le Mans
no better).

Kept as GT4 has them: Motorland and Infineon's NASCAR course (off as often at 90 %), Autumn Ring (its GT500 cars
slower and off as often), High Speed Ring (2 times off in 32 GT500 car-laps, 6 in 48 road car-laps; what remains there
is a 1-3 m drift at 185 km/h and over), the streets, the oval, dirt and snow.

Still off the road most: Motorland (about 8 a car a lap), Infineon's NASCAR course (9), Tsukuba Wet (8), Autumn Ring
reversed (12: at 90 % and its hairpin slower 10, but its GT500 cars 3 % slower), the Nordschleife (24 over its 21 km).
The streets, dirt and snow both ways: none or almost none, bar Grand Canyon (13 forward, 20 reversed, spread over the
stage: the cars slide wide on the dirt).

**Le Mans's Ford chicanes (converter version 28).** With the 40 m look-ahead the cars cut both corners' insides,
the most times off of the lap. A line edit of ours (`kLineEdits`) moves their apexes 2.5 and 3.5 m out (the second's
arc 36 m to 13.5, so it is taken slower): road cars 175 times off to 106, GT500 cars 241 to 145, none at the chicanes
(12 cars, 4 laps: 159 to 109, 199 to 127); laps 1.1-1.3 % slower. Moving the points either side with them kept the
arcs' shape and fewer cuts went (133-220 times off); the corners only slower, none (183, 220); the first chicane's apex
moved as well, more times off (144, 172).

**GT4's visibility lists (converter version 29).** GT4 keeps a coarse copy of much of its ground (32-pixel grass and
tarmac textures, rough edges) on the fine ground's surface, and its lists (Vls0, slots 2-4 and 7: GT3's layout, in the
same frame) name it only for far view points. With no lists the converted courses drew every node from everywhere,
and the coarse copy covered the fine one in patches: Suzuka's straight, run-offs and Esses showed blurred tarmac over
the grass, sand and kerbs. The converter now writes GT4's lists into the same slots (what is drawn after the cars,
slot 17, numbered past slot 1's nodes and listed everywhere), and the course reader keeps each glTF mesh's node
(`extras.gt3r.node`), which the lists draw by. Checked on every GT4 course: at road points within 12 m of the route,
the listed nodes cover the ground under the car (Suzuka's unlisted ground is the East course's link, off the route).

**Scenery drawn far ahead.** The lists are made for a PS2: scenery came in as the camera passed from one view point to the
next (La Sarthe has 60 of them for 13.6 km), and GT4 Revisited's mod courses hold everything twice, the detailed half
named within some 85 m only. `CourseScene` widens the main view's lists as a GT4 course loads
(`course::Visibility::look_further`; no converter version, the course files are as they were): every node some list names is
drawn from everywhere, but for the coarse stand-ins, which stay the lists' choice; a stand-in with a detailed node of the
same box gives way to it within 250 m (500 m took some 1 ms a frame more with 32 cars at Yas Marina). The far plane is 5000 m at least, and meshes under some four pixels are left out
(`DrawItem::min_size`). The city courses keep
their lists: the streets hide what they leave out, and from afar it showed (New York's fire escapes in the sky without their
houses). The mirror and the two-player halves keep GT4's lists, and GT3's own courses all of theirs.
`GT3R_LISTED_SCENERY=1` draws the lists as they are, to compare. Test `course_visibility_look_further`.

**Lit signs (converter version 30).** New York's screens stood still. Two causes:
- GT4 lights them with color animations over an additive checker (`set15_2`: 16 frames of 0.1 s). The .glb holds that
  picture twice, as it is and "as seen" (texelScale, for bright vertex colors), and the course reader gave the animation
  to one of its two textures only: the Nasdaq tower had it, the Panasonic screen did not. Every texture made of the
  picture has it now (`load_glb`, `read_color_sets`; test `gltf_color_animations_both_copies`).
- The scrolling signs are waves whose weight runs from 0 to 1 and starts over. The pose before the start-over morphed
  into the one after it: the whole picture ran backwards in an eighth of a second or so, once or more a loop, on all 38
  of New York's and all 6 of Hong Kong's. That pose's texture coordinates now carry on past the end
  (`animated_bake.cpp` `carry_scrolls_on`), so the sign keeps its direction.

## What carries over, and what does not

- GT4's surface numbers are GT3's (0 road, 1 kerb, 2 grass): copied as they are.
- GT4's checkpoint gates are kept as the disc has them. In hairpins they fan from the bend's centre, so their middles
  are off the road: the waypoints the road is cut into 30 m segments by are traced along the main driving line instead,
  each given its lap distance from where the line crosses the gates.
- Wall loops GT3's collision cannot use (narrow or small islands) are dropped; small holes in the road mesh are filled.
- The driver sets take GT4's look-ahead (bytes 6-8) for the course: with the donor's (18-50 m) four-wheel-drive cars ran
  wide at Tsukuba's hairpins and stopped and backed up at the apexes (the GT-R in a 2-car race: laps up to 64 s);
  with GT4's (3-25 m) it laps 54.7-55 s and never stops, and the NSX gains half a second.
- Tsukuba, raced headless with 32 Castrol NSXs over 3 laps: every car finishes, laps 54-58 s. A mixed 32-car field
  still has the odd stop in lap-1 and pile-up traffic on the narrow track.

Tests: `tests/test_gt4_course_import.cpp` (a made-up ring track; no game data).

**32 cars on every course.** Our bigger fields start on 32 places made for each of the 99 courses (src/race/full_grid.inc,
made by tools/full_grid): two columns, in the painted boxes where there are any, every car whole on the road. The places go with
each entry (StartEntry::place; race record version 14, online protocol 8), not in the course file, so no converter version. They
replace items 9, 10 and 12: Hong Kong holds 32 again, two cars to each painted box down each lane. In a race on these places a car's
start revs are counted as GT3's 8th at most (past the 25th the throttle fell below zero, and it stood for up to 10 s), and the
Pace AI does not take a car standing on a bend of the grid for a lost one.
On dirt a car knocked down to a crawl in first gear could stay there (6 km/h for 18 s at Grand Canyon: the clutch locked, the engine at
1,900 rpm, the wheels slipping). GT3's driver now lets the clutch out until the revs are up and launches again (tick_ai.cpp ai_step;
StartEntry::relaunch, race record version 15, online protocol 9; `GT3R_RELAUNCH=0` in gt3tool to compare).

## Without a GT4 disc

GT4 content is optional: with no disc its courses, cars, and the classes and themes only they fill are
left out of every list. A saved race, championship or Track Day that names something missing opens with others standing in, and
what was saved is kept: only what the player changes is written (`keep_missing`, `write_custom` in `screen_quick_race.cpp`).
A championship round on a missing course does not start and says why; so does a replay whose car is missing. The menus call them
by `game::missing_course_name` / `missing_car_name`. Checked 2026-12-23 with an empty data folder: a race in every class and
theme that has GT3 cars, a disc moved away, a GT3 disc given as the GT4 one, and a disc added to an empty folder.

Players are offered to add one: once on the first home menu (`[gt4] asked`), on the course picker's GT4 tab, and in Settings.
The courses and cars are then made in the background, the home menu showing how many are done. A course is listed only once its
file is made (`gt4::attach`'s `made_only`: the lists read every course file, and waited for each to be made: the menu stood still
for a minute), so after a converter change the courses are back in the lists when they are made again.
