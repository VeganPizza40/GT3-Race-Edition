# Race Edition: Gran Turismo 4's cars

GT4 cars that GT3 lacks, made by the game on the player's machine from their own GT4 disc (Settings > Disc & saves > GT4
disc, or the first start's prompt). Nothing of GT4 is kept with the game.

- `src/gt4/gt4_cars.ini`: the list, with what GT4's database does not say (maker, name, donor, drag, grip, road tests).
- `src/gt4/gt4_cars.*`: each car's file, from the disc's database (`spec_db.*`: the formats of `specdb/<version>/`) and its
  car file (`car_body.*`: body, evening and night body, showroom body, rims; `car_picture.*`: its picture in the car lists,
  drawn without the GPU).
- `gt4::Prebuild` makes the courses, then the cars, on a thread of its own, into `<data>/gt4/cars.new`; finished, that takes
  the place of `<data>/gt4/cars`, which the Vfs scans as a mod the game made (`Vfs::set_made_mod`: id `gt4_cars`, not in the
  Mods page, in place of a `mods/gt4_cars` of the player's). They join on the home menu (`App::poll_gt4`), never in a race.
  All 95 take about 10 seconds. Another disc, or a new `kCarsVersion`, makes them again.

To make them into a folder, or only some:

```bash
gt3tool gt4-cars <GT3 disc> <GT4 disc> <out folder> [GT4 car label ...]
```

Until 2026-12-27 a Python tool made them with GT4 Revisited's `gt4tool` (below, `make_gt4_cars.py`, `gt4tool`, `gt4-car` and
`gt4-wheel` are what it used). The game's cars were checked against that tool's: all 475 models are the same files, and so are
the specifications but for torque figures 1 N m apart (that tool read them in ft.lb).

## What comes from where

| Part | From |
|---|---|
| Name, year, price, dimensions, weight and balance, tracks, tyre sizes | GT4's spec sheet (`gt4tool cardb <car> specs`) |
| Torque curve, rev limit | GT4's curve (`gt4tool cardb <car> curve`), ft.lb to N m |
| Gearbox and final drive | GT4's spec sheet; a race car's ratios from `gt4tool car` (its gearbox stores none: GT4 makes them from the top-speed slider) |
| Stock ride height | GT4's `SUSPENSION` row (`su_<car>_a` +0x04 front, +0x0A rear) |
| Lamp glows | `gt4tool car-lamps` (its points already stand on GT3's ground) |
| Body: race model (driver in, lights off), evening and night model (lights on) and showroom model | `gt3tool gt4-car`: the car's CAR4 file through GT4 Revisited's car model code (`src/gt4r/formats/model/car_model.*`) |
| Rims | `gt3tool gt4-wheel`: the car file's own wheel set, as a mod wheel only that car wears (`gt4_<disc model>`: a wheel's label is at most 32 characters) |
| Suspension geometry, steering, compounds, brakes, aids, sound | The GT3 donor (docs/MODDING.md "Adding cars") |
| Drag (cd, frontal area), paint, road-test figures, figures GT4 leaves blank (the Chaparral 2J's height) | `CARS` in the converter |
| Weight and drivetrain GT4's sheet leaves blank | `gt4tool car`, the car as sold |
| Dimensions GT4 leaves blank | the body's own bounds (`<label>_menu.glb`), or `CARS` where aerials stand above the roof (the Ford GTs) |
| Power GT4 leaves blank (the dealer's text only) | the curve's peak |

Two things differ between GT4's car files and GT3's:

- **The body's height.** GT4's y = 0 is the body's underside at its ride height (GT4 Revisited: docs/formats/model.md
  "Frame"); GT3's is the ground. `gt4-car` lifts the body by the stock ride height.
- **The brake discs and calipers.** GT4 draws them in each wheel's frame, so in a still body they sit together under
  its middle; `gt4-car` leaves them out (GT3 draws the wheels).

- **The driver** (cars version 6, `src/gt4/car_driver.h`). A car file holds its own driver as a model set at +0x34: a whole
  figure in the eight open cars, a dark head and shoulders in the closed ones; the Caterham has none and takes the disc's
  `character/driver3.mdl`. GT4 Revisited's `driver_posture` and `posture_*` (`src/gt4r/race`) seat it, hands on the wheel, once,
  as the car is made: it does not move in a race. It joins the race and lights models (drawn before the body's windows), not the
  showroom's, and its primitives are marked `driver` (`scene::kDriver`): the hood and roof cameras are placed as if it were not
  there, and a view from the driver's seat (an in-car custom camera, VR) leaves it out. 32 Caterhams (1,403 triangles each)
  cost about 5 % of the frame rate, 32 closed cars under 1 %.
- **What a lamp lies under.** The lit brake lens goes where GT4 draws it among the body's shapes (drawn last, the depth
  of a clear cover hid it: the Audi R8 and A4), and a shine pass (`specular_local`, blended) writes no depth: it is drawn
  without an alpha test, so over the holes of the shape it lies on its depth hid the lamps in them (the Xanavi GT-R).
- **The lamps.** GT4 draws a lamp's lens in a switch of its draw program: callback 7 the lamp level (case 1: the lit
  head and marker lenses), callback 0 the brake (case 1: the lit brake lens, case 0 the unlit one; GT4 Revisited:
  docs/formats/model.md "Callbacks"). GT3's mod bodies have no switches, so `gt4-car` builds the body with the brake's
  cases compared: the lights' case it chooses (`off` for `race` and the showroom, `on` for `eve` and `night`, whose lit
  lenses become self-lit "lamp" materials), and both brake cases kept, the lit lens marked `brakeon` (drawn only in
  GT3's brake-lamp body: while braking, and as a tail lamp after sunset) and the unlit one `brakeoff` (only outside it). The lights-on model keeps only the lit lens, self-lit, as the tail
  lamp (GT4 lights a tail lamp by its glow alone; GT3's evening and night models have lit lenses), brighter while braking.
- **See-through texels.** GT4 leaves out the texels of alpha 0 in shapes it draws without a blend state (an emblem's
  surround, a trim's middle); GT3 drew them black, so they are cut out. Only those: a solid shape's other alpha is its
  reflection's, and alpha 1 to 7 is a dull part. (Until cars version 2 everything under alpha 8 was cut, and a shape
  over a lamp with no whole texel was blended: the Alfa 155's and M3's tail lamps, the GTO's, Chevelle's and GNX's
  grilles and the DeLorean's bumper had holes.) Only evenly see-through blended shapes are windows ("glass": GT3 adds a reflection over a window's whole
  shape, which showed as squares over GT4's decals).

GT4's wheel set needs no turning: its outer face is at x = 0 facing +x, as GT3's rims are. `gt4-wheel` scales it to
GT3's rim unit: the tyre's radius less three quarters of its sidewall.

Paints: a car has up to six of GT4's (`kMaxPaints`; 44 of the 96 have more than one, the Charger 29): its first, then each time
the one least like those taken, by the colours in GT4's `VARIATION<language>` table (which also names them; race cars' are
unnamed: "Colour 2"). GT4 paints a car by patching its textures, where GT3's mod cars tint their paint materials, so a car's
models carry the textures of its other paints (`GlbExportOptions::paints`, `GlbOptions::paint_images`), and a paint whose rims
look different has rims of its own (`[model] paint_wheels`).

## The cars (2026-12-15)

The four classic muscle cars, **American Muscle** (classes and balance since 2026-12-20: see the last section):

| Car | GT4 | Power | Weight | Balance |
|---|---|---|---|---|
| Chevrolet Chevelle SS 454 '70 | `chevelle_ss_454_ls6_70` | 449 HP | 1762 kg | as built |
| Plymouth Superbird '70 | `roadrunner_superbird_70` | 425 HP | 1755 kg | 95% power |
| Dodge Charger Super Bee 426 Hemi '71 | `charger_superbee_426_hemi_71` | 425 HP | 1841 kg | as built |
| Pontiac Tempest Le Mans GTO '64 | `pontiac_gto_389_348_64` | 325 HP | 1420 kg | 101% power |

Plymouth and Pontiac get dealers on the US page (`makers/`).

**Donor: the Mustang SVT Cobra R.** On the Camaro SS (the first choice: the same size and layout) the Chevelle spun at
Laguna Seca every lap, alone on the road (best 119.9 s against the Camaro's 103.0 s). Its tyres, power, track, wheelbase,
weight, body section and curve each swapped for the Charger's did not stop it; the Corvette Grand Sport and Camaro Z28
as donors did no better; the Cobra R did (104.8 s).

**Class by pace**, as the disc's road cars were placed (docs/race-edition/CLASSES.md): best of three laps on Trial
Mountain, Laguna Seca and Midfield. The mean of the three, before balance:

| Car | Trial Mountain | Laguna Seca | Midfield | Mean |
|---|---|---|---|---|
| Superbird | 108.0 | 101.8 | 91.0 | 100.3 |
| Charger Super Bee | 108.7 | 103.6 | 92.8 | 101.7 |
| *Camaro SS (Road A, as built)* | *109.0* | *103.0* | *93.4* | *101.8* |
| GTO | 109.4 | 103.8 | 93.6 | 102.3 |
| Chevelle SS 454 | 108.4 | 104.8 | 94.6 | 102.6 |
| *Integra Type R (Road B)* | *115.2* | *113.6* | *98.7* | *109.2* |

The Superbird at 97% power: 100.9; the GTO at 101%: 102.2. The Chevelle stays as built: at 102% it spun more at
Laguna.

## The prototypes (2026-12-15)

Fourteen sports prototypes, on GT3's 787B as donor (its suspension, compounds, brakes and downforce). Race cars have no
road tests; their gearboxes' ratios are GT4's own, made from the slider (`gt4tool car`). New dealers: BMW (Germany),
Bentley (UK), Chaparral (US) and Pescarolo (France).

**Class by pace**, best of three laps on Trial Mountain, Laguna Seca and Midfield, the mean of the three. Thirteen join
**Le Mans Prototypes & GT1**; the Chaparral 2D ('67, 86.1 s against the GT40 race car's 85.9 s) joins **Classic Racers**
as built. The GT4 cars were 1-3.5 % quicker than GT3's three, so the quickest carry the class file's light balance
(at most 40 kg and 92 % power, about 1.4 %) and GT3's three run at 104 % power:

| Car | GT4 | As built | Balance | Balanced |
|---|---|---|---|---|
| Peugeot 905 Evo 1B '92 | `_905b_evo1_exxon_92` | 77.66 | 40 kg, 92 % | 78.73 |
| Toyota 7 '70 | `toyota7_70` | 77.65 | 40 kg, 92 % | 78.78 |
| MINOLTA Toyota 88C-V '89 | `minolta_toyota_88cv_89` | 77.99 | 40 kg, 92 % | 78.85 |
| Jaguar XJR-9 '88 | `xjr9_race_88` | 78.64 | 20 kg, 94.5 % | 78.98 |
| Sauber Mercedes C9 '89 | `sauber_mercedes_c9_89` | 78.30 | 40 kg, 93 % | 78.99 |
| Pescarolo Courage C60 Peugeot '03 | `pescarolo_c60_03` | 78.88 | 95 % | 79.05 |
| Nissan R89C '89 | `r89c_89` | 78.40 | 40 kg, 94.5 % | 79.35 |
| Nissan R92CP '92 | `r92cp_92` | 78.04 | 40 kg, 92 % | 79.36 |
| Pescarolo Courage C60 Judd '04 | `pescarolo_c60_lmp1_04` | 79.04 | 96.5 % | 79.41 |
| BMW V12 LMR '99 | `v12_lmr_99` | 79.44 | as built | 79.44 |
| *Mazda 787B (GT3)* | | *80.43* | *104 %* | *79.47* |
| Bentley Speed 8 '03 | `exp_speed8_03` | 79.48 | as built | 79.48 |
| Audi R8 '01 | `r8_race_01` | 79.03 | 96.5 % | 79.53 |
| Chaparral 2J '70 | `chaparral_2j_race_70` | 79.74 | as built | 79.74 |
| *Nissan R390 (GT3)* | | *80.29* | *104 %* | *79.93* |
| *Toyota GT-One (GT3)* | | *80.59* | *104 %* | *80.38* |

The class's 16 prototypes and GT1 cars lap within 2.1 % (3.8 % before). The Panoz and XJ220 race cars stay far behind,
as before. GT4 leaves blanks the converter fills: the Pescarolos' weight (`gt4tool car`: 900 kg) and the 2J's height
(1,040 mm).

## GT1, GT and DTM cars (2026-12-15)

Each on the GT3 race car nearest it. GT3 already has the Zonda LM race car and the Calibra, so GT4's are left out.

| Car | GT4 | Donor | Class | As built | Balance | Balanced |
|---|---|---|---|---|---|---|
| AMG Mercedes CLK-GTR '98 | `clk_gtr_race_98` | R390 GT1 | Le Mans Prototypes & GT1 | 79.79 | as built | |
| BMW McLaren F1 GTR '97 | `mclaren_f1_gtr_long_97` | R390 GT1 | Le Mans Prototypes & GT1 | 80.95 | 104 % | 80.64 |
| Ford GT LM '02 | `ford_gt_concept_gulf_02` | Zonda race car | GT2 / GTS | 82.79 | as built | |
| Ford GT LM Spec II '04 | `ford_gt_lm_sp2_04` | Zonda race car | GT2 / GTS | 82.83 | as built | |
| BMW M3 GTR '01 | `m3_gtr_alms_01` | Corvette C5-R | GT2 / GTS | 86.59 | 104 % | 86.23 |
| Corvette Z06 (C2) Race Car '63 | `corvette_z06_race_63` | Camaro race car | Classic Racers | | 40 kg, 92 % | 85.91 |
| Abt Audi TT-R '02 | `tt_dtm_02` | CLK DTM car | Touring Cars | 86.00 | as built | |
| Audi A4 DTM '04 | `a4_dtm_04` | CLK DTM car | Touring Cars | 86.65 | as built | |
| Alfa Romeo 155 V6 TI '93 | `_155_v6ti_dtm_93` | Calibra ITC car | Touring Cars | 88.46 | 104 % | |
| AMG Mercedes 190 E Evo II DTM '92 | `_190e_evo2_dtm_92` | CLK DTM car | Touring Cars | 89.00 | 104 % | |

References (same three courses): GT2/GTS's Zonda 82.38, C5-R 84.03, Viper GTS-R Oreca 84.11; Touring Cars 85.83 (Falcon)
to 87.29 (Calibra); Classic Racers' GT40 race car 85.93. The 155 and 190E stay the class's slowest even at 104 %.

The '63 Corvette (GT4 gives it about 600 PS on 195 mm tyres) spun every lap on the Cobra; on the Camaro race car or the
C5-R it ran clean, at the Viper GTS-R's pace as built.

## Formula Gran Turismo (2026-12-27)

**Formula Gran Turismo '04** (`formula_gran_turismo_04`): Polyphony's own formula car, 550 kg and 900 PS at 17,000 rpm, on
GT3's F094/H (its tyres, downforce, brakes and sound). The disc names no engine for it: its page shows the F094's V10 and no displacement. Its drag
(cd 0.6, 1.2 m2) gives 346 km/h, GT4's own drivers reaching 348 on its test course. 63.7 s against Formula Classic's
65.8-66.9 (three courses' mean), so it has a class to itself, **Formula Gran Turismo**.
It idles at 2,550 rpm (the most a car file holds): at 700 it bogged down after every spin.

**Reverse gears.** Its cars got stuck for good in Laguna Seca's gravel: in reverse they drove forwards. A race car's gearbox
on the disc holds -1 as its reverse (its real ratios are made up when it is built), and a mod car with gears of its own on
such a donor kept that. 47 of the 96 GT4 cars had it. `add_mod_car` (mod_cars.cpp) now gives them a reverse of 0.91 of first,
as GT3's own race cars get. With 8 cars at Laguna Seca, crawling fell from 22.8 to 0.16 s a lap. A replay saved before this
in which such a car used reverse plays differently.

## Group B rally cars (2026-12-15)

GT4's seven Group B cars, on GT3's rally cars: the Delta HF Integrale's for the 4WD cars, the Stratos's for the Renault
(MR) and the Nissan (FR). Timed on dirt, Tahiti and Smokey Mountain North (mean of laps 2 and 3, one same-car opponent).
Five are far quicker than GT3's Historic Rally pair, so they get a class of their own, **Group B** (rally group); the
Starion and the 240RS run at the Historic Rally cars' pace and join them.

| Car | GT4 | Donor | Class | As built (Tahiti / Smokey) | Balance | Balanced |
|---|---|---|---|---|---|---|
| Peugeot 205 Turbo 16 Evolution 2 '86 | `_205_t16_wrc_ev2_86` | Delta Integrale | Group B | 103.22 / 79.70 | 40 kg, 92 % | 105.25 / 81.47 |
| Lancia Delta S4 '85 | `delta_s4_wrc_85` | Delta Integrale | Group B | 103.25 / 80.11 | 40 kg, 92 % | 105.54 / 81.80 |
| Ford RS200 '85 | `rs200_rally_85` | Delta Integrale | Group B | 105.55 / 81.83 | as built | |
| Renault 5 Maxi Turbo '85 | `_5_maxi_turbo_rally_85` | Stratos rally car | Group B | 107.56 / 84.36 | 104 % | 106.58 / 83.56 |
| Peugeot 205 Turbo 16 '85 | `_205_t16_rally_85` | Delta Integrale | Group B | 108.28 / 84.21 | 104 % | 107.35 / 83.45 |
| Mitsubishi Starion 4WD '84 | `starion_4wd_gpb_84` | Delta Integrale | Historic Rally | 114.72 / 90.28 | 104 % | 113.51 / 89.65 |
| Nissan 240RS '85 | `_240rs_gpb_rally_85` | Stratos rally car | Historic Rally | 120.24 / 95.24 | 104 % | 118.96 / 94.36 |
| *Lancia Delta HF Integrale (GT3)* | | | *Historic Rally* | *113.78 / 89.44* | | |
| *Lancia Stratos (GT3)* | | | *Historic Rally* | *113.33 / 88.91* | | |

Group B's five lap within 2.2 % balanced (5.2 % as built). The 240RS stays Historic Rally's slowest, about 5 % off, even
at 104 %. GT4 leaves the RS200's power, weight and dimensions blank: power from its curve, weight from `gt4tool car`
(980 kg), dimensions the road car's (4,000 x 1,764 x 1,321 mm).

## JGTC, touring and road cars (2026-12-16)

The rest of the list: 27 cars (`make_gt4_cars.py` 1.4). GT3 already has the FTO and Impreza super touring cars, the Apex
MR-S, the Lexus IS and the Escudo Pikes Peak, so GT4's are left out. Audi's "Pikes Peak quattro" is the 2003 show car (a
road-going SUV), not a hill climb car, so it races with the road cars. New dealers: ASL, Lexus, Isuzu, Hyundai (Japan
page), Saleen, DMC (US), Alpine (France), Cizeta (Italy), Caterham (UK), Spyker, Volvo (Belgium page), Holden (Australia).

Timed as before (best of three laps on Trial Mountain, Laguna Seca and Midfield, mean of the three), against GT3's cars
of each class in the same runs, then again with the balance on:

| Car | GT4 | Donor | Class | As built | Balance | Balanced |
|---|---|---|---|---|---|---|
| Nissan XANAVI NISMO GT-R '03 | `xanavi_nismo_gtr_03` | Calsonic Skyline | GT500 | 84.62 | 40 kg, 93 % | 85.76 |
| Nissan MOTUL PITWORK Z '04 | `motul_pitwork_z_04` | Calsonic Skyline | GT500 | 84.40 | 40 kg, 92 % | 85.77 |
| Toyota WOODONE Tom's Supra '03 | `woodone_supra_03` | Castrol Supra | GT500 | 84.83 | 40 kg, 95 % | 85.82 |
| Toyota au CERUMO Supra '01 | `au_supra_01` | Castrol Supra | GT500 | 85.33 | as built | |
| Honda Mobil 1 NSX '01 | `mobil_nsx_01` | Castrol NSX | GT500 | 85.59 | as built | |
| Honda TAKATA DOME NSX '03 | `takata_dome_nsx_03` | Castrol NSX | GT500 | 85.66 | as built | |
| Toyota WEDSSPORT CELICA '03 | `wedssport_celica_03` | RAZO Silvia | GT300 | 90.55 | 40 kg, 92 % | 92.41 |
| AMEMIYA ASPARADRINK RX-7 '04 | `amemiya_aspara_rx7_04` | RAZO Silvia | GT300 | 91.29 | 40 kg, 94 % | 92.68 |
| ASL ARTA Garaiya '03 | `arta_garaiya_03` | Apex MR-S | GT300 | 90.99 | 40 kg, 93 % | 92.70 |
| CUSCO SUBARU ADVAN IMPREZA '03 | `cusco_impreza_03` | RAZO Silvia | GT300 | 90.91 | 40 kg, 92 % | 92.84 |
| BMW 320i Touring Car '03 | `_320i_etcc_03` | CLK DTM car | BMW 320i Cup (was GT300 to 2026-12-20) | 98.91 | 104 % | 97.94 |
| Nissan FALKEN GT-R Race Car '04 | `falken_gtr_nur_04` | Impreza LM race car | Touring Cars | 88.21 | 104 % | 87.82 |
| Cizeta V16T '94 | `cizeta_v16t_94` | XJ220 road car | Road X | 88.97 | 40 kg, 92 % | 89.59 |
| RUF CTR "Yellow Bird" '87 | `ctr_87` | 911 GT3 | Road X | 89.80 | 40 kg, 92 % | 91.34 |
| Saleen S7 '02 | `saleen_s7_02` | Zonda C12S | Road X | 93.75 | as built | |
| Spyker C8 Laviolette '02 | `c8_laviolette_02` | Zonda C12S | Road X | 94.30 | as built | |
| Audi Pikes Peak quattro '03 | `pikespeak_quattro_03` | RUF CTR2 | Road S | 99.94 | 104 % | 99.83 |
| Holden Monaro CV8 '04 | `monaro_cv8_04` | Camaro Z28 | Road A | 103.02 | 104 % | 102.40 |
| Jaguar E-Type Coupe '61 | `e_type_coupe_61` | Tuscan Speed 6 | Road B | 104.34 | 40 kg, 95 % | 105.57 |
| DMC DeLorean S2 '04 | `dmc12_stage2_04` | 911 GT3 | Road B | 105.38 | 20 kg, 97 % | 106.20 |
| Caterham Seven Fire Blade '02 | `caterham_7_fb_02` | S2000 | Road B | 105.88 | 97 % | 106.43 |
| Lexus SC430 '01 | `lexus_sc430_us_01` | CL600 | Road B | 106.98 | as built | |
| Mercedes-Benz 300 SL Coupe '54 | `_300sl_coupe_54` | Tuscan Speed 6 | Road B | 108.32 | as built | |
| Alpine A110 1600S '73 | `alpine_a110_16s_73` | 911 GT3 | Road B | 108.75 | as built | |
| Hyundai Tiburon GT '01 | `tiburon_gt_v6_01` | Celica SS-II | Road C | 111.56 | 98.5 % | 111.86 |
| Isuzu 117 Coupe '68 | `_117_coupe_68` | 328ci | Road D | 122.61 | as built | |
| Volvo 240 GLT Estate '88 | `_240_glt_estate_88` | 328ci | Road D | 131.08 | 104 % | 129.82 |

References (same runs, balance on): GT500's Castrol Supra 85.39, Castrol NSX 86.06; GT300's RAZO Silvia 92.91, Apex MR-S
92.89, Clio 93.35, Spoon S2000 97.58; Touring Cars' CLK 86.16; Road X's Zonda C12S 92.02 and Mine's R34 93.46; Road S's
Esprit Sport 350 98.30; Road A's Evo VI RS 101.09 and R33 GT-R 102.48; Road B's MR2 GT-S 105.09 and Integra Type R
109.20; Road C's Roadster RS 112.61; Road D's Demio 123.47.

- GT500's six new cars lap within 0.6 % balanced; GT300's four within 0.5 % of GT3's three.
- The 320i (a 2003 European touring car, 256 HP) is 12 % off the DTM cars, so it races in GT300 with the Spoon S2000;
  its theme stays Touring Cars. The Falken GT-R (a Nurburgring 24 hours car) is a touring car's pace.
- The Volvo 240 estate is Road D's slowest even at 104 %.
- GT4 leaves the C8's drive blank and its simulation runs it as FR; the car is mid-engined (`drive` in `CARS`). On the
  Esprit V8 it spun at Laguna Seca; on the Zonda C12S it runs clean. The Pikes Peak quattro's weight is GT4's simulation's
  (1,900 kg) and its size its body's; its price is set in `CARS` (GT4 has none).
- The Caterham's curve has 23 points; GT3 holds 16, so the converter keeps an even spread and the peak.

## Classic, modern and race cars, Cadillac and Buick (2026-12-16)

Thirty-three more (`make_gt4_cars.py` 1.6), and a theme for the old road cars, **Classic Sports Cars** (the E-Type,
300 SL, A110 and 117 Coupe move to it from their earlier themes). GT3 has the Shelby Cobra 427, so GT4's AC 427 is left
out. GT4's only Cadillac is the Cien, a mid-engined V12 show car (no figures but its engine: weight from GT4's
simulation, size its body's). The Buick Special '62 is a 556 HP hot rod.

| Car | GT4 | Donor | Class | As built | Balance | Balanced |
|---|---|---|---|---|---|---|
| Nissan 350Z Concept LM Race Car '02 | `_350z_lm_us_02` | Calsonic Skyline | GT500 | 84.60 | 40 kg, 94 % | 85.59 |
| Honda NSX-R Prototype LM Race Car '02 | `nsx_r_proto_lm_01` | Castrol NSX | GT500 | 85.81 | as built | |
| Amuse S2000 GT1 '04 | `amuse_s2000_gt1_04` | Spoon S2000 race car | GT500 | 87.15 | 104 % | 86.58 |
| Cadillac Cien '02 | `cien_dmv_02` | XJ220 road car | GT1 Road | 86.55 | as built | |
| Amuse Carbon R (R34) '04 | `amuse_carbonr_04` | Mine's R34 | Road X | 92.64 | as built | |
| Ford GT '05 | `ford_gt_05` | Zonda C12S | Road X | 94.37 | as built | |
| Audi Le Mans quattro '03 | `lemans_quattro_03` | RUF CTR2 | Road S | 95.83 | 40 kg, 92 % | 95.53 |
| Mercedes-Benz SLR McLaren '03 | `slr_mclaren_03` | Vanquish | Road S | 96.17 | 40 kg, 94 % | 96.61 |
| NISMO Fairlady Z Z-tune '03 | `nismo_fairlady_z_ztune_03` | Supra RZ | Road S | 96.56 | 40 kg, 95 % | 97.44 |
| Buick Special '62 | `buick_special_62` | Mustang Cobra R | Road S | 97.29 | 30 kg, 97 % | 97.73 |
| BMW M5 '05 | `m5_05` | CL600 | Road S | 97.59 | 20 kg, 98 % | 97.89 |
| Dodge Viper SRT10 '03 | `viper_srt10_03` | Viper GTS | Road S | 98.45 | as built | |
| Chevrolet Corvette ZR-1 (C4) '90 | `corvette_zr1_90` | Corvette Z06 | Road S | 100.13 | 102 % | 99.91 |
| Audi RS 6 '02 | `rs6_02` | S4 | Road A | 101.24 | as built | |
| Chevrolet Corvette Stingray L46 (C3) '69 | `corvette_l46_350_69` | Mustang Cobra R | Road A | 101.34 | as built | |
| Mitsubishi Lancer Evolution VIII MR GSR '04 | `lancer_evo8_mr_gsr_04` | Evo VII GSR | Road A | 101.90 | as built | |
| Nissan 350Z '03 | `_350z_03` | 300ZX | Road A | 102.43 | 101 % | 102.18 |
| BMW M3 '04 | `m3_04` | 328ci | Road A | 102.43 | 101 % | 102.68 |
| Chevrolet Camaro SS '69 | `camaro_ss_69` | Mustang Cobra R | Road A | 103.12 | 102 % | 102.74 |
| Ford Mustang GT '05 | `mustang_gt_05` | Mustang Cobra R | Road B | 105.56 | as built | |
| Buick GNX '87 | `buick_gnx_87` | Camaro Z28 | Road B | 105.91 | as built | |
| Lancia Stratos '73 | `stratos_73` | MR2 GT-S | Road B | 106.27 | as built | |
| Lotus Europa Special '71 | `europa_special_71` | Elise 190 | Road C | 111.24 | as built | |
| Audi quattro '82 | `quattro_82` | S4 | Road C | 111.30 | as built | |
| Toyota 2000GT '67 | `_2000_gt_67` | Tuscan Speed 6 | Road C | 115.06 | 102 % | 114.55 |
| Nissan Skyline 2000GT-R (KPGC10) '70 | `kpgc10_skyline_gtr_70` | 328ci | Road C | 115.31 | 102 % | 114.82 |
| Nissan Skyline 2000GT-R (KPGC110) '73 | `kpgc110_skyline_gtr_73` | 328ci | Road C | 115.61 | 102 % | 115.11 |
| Lotus Elan S1 '62 | `elan_s1_62` | Roadster RS | Road C | 117.31 | 104 % | 116.13 |
| Chevrolet Corvette (C1) '54 | `corvette_convertible_54` | Mustang Cobra R | Road D | 121.12 | as built | |
| Honda S800 RSC Race Car '68 | `s800_rsc_68` | Spoon S2000 race car | Road D | 122.14 | as built | |
| Alfa Romeo Spider Duetto '66 | `spider_duetto_66` | Roadster RS | Road D | 122.22 | as built | |
| Isuzu Bellett 1600 GT-R '69 | `bellett_1600_gtr_69` | 328ci | Road D | 122.45 | as built | |
| Honda S800 '66 | `s800_66` | Roadster RS | Road D | 137.83 | 104 % | 136.25 |

References as in the section before (same three courses, balance on).

- The Amuse Carbon R is an R34 GT-R; GT4 runs it as FR, and 512 HP on the rear wheels spun at Laguna Seca on every donor
  tried (Mine's R34, R34 R-tune, Corvette Z06, Viper GTS). As the four-wheel-drive car it is (`drive` in `CARS`) it runs
  clean. The Z-tune spun on the 300ZX; on the Supra RZ it runs clean.
- The S800 race car (98 HP, 660 kg) laps at Road D's pace, so it races there with the classics. The S800 road car is
  Road D's slowest even at 104 %; the Cien laps at the GT1 road cars' pace.

## Reflections, arch room and the road cars against GT4 (2026-12-20)

- **Reflections.** GT4 weights a solid shape's reflection by its texel alpha (body paint, chrome, a grille). `gt4-car`
  drops GT4's own reflection passes (untextured blends weighted by a frame alpha GT3 has no way to give: drawn by their
  own alpha they turned the body white) and gives each solid textured shape whose texture reflects anywhere (alpha 8 or
  more) a GT3-style pass: additive, environment-mapped, with GT3's Fresnel rows, textured with the shape's own texture
  so each texel's alpha is its weight. The pass's strength, 0.8, is in its vertex alpha (GT3 skips a texel at full
  weight, so it stays under 0.97); `GT4CAR_ENV` tries others.
- **Loading.** GT4's glbs share one vertex list among a mesh's primitives; the glTF loader now keeps only the vertices
  each primitive uses (a car body was 450-890k vertices loaded, now about 10k).
- **Arch room.** GT4's GT500 bodies leave 4-30 mm over the tyre, and GT3's springs compress further than that under
  load, so the Motul Z's tyres came up through its arches. `make_gt4_cars.py` measures each body's room over the
  front and rear tyres (the lowest bodywork over the tread within 12 cm of the axle, less 5 mm) and writes it as
  `[body] wheel_room_mm = <front> <rear>` where either is under 100 mm; the race draws the wheels no further up than
  that (the springs and the driving are unchanged).
- **Road cars against GT4.** Twenty GT4 road cars timed by each game's own computer driver on Tsukuba, Autumn Ring and
  Fuji, each car's pace against the field's in its own game: the six muscle cars ran 1.3-2.2 % quicker against the
  field than in GT4 (the Mustang Cobra R's tyres and suspension corner better than a 1970 car's), the 350Z 4 % and
  the M3 2.5 % slower. So the muscle cars got 94 % street-tyre grip (`grip=94`) and the class file's 40 kg / 92 %;
  the three GT4 places with the Mustang GT and SC430 (Superbird, Camaro '69, GTO) moved to Road B; the 350Z and M3
  got 104 % power. Within 1 % of GT4's places now, except the 350Z (still 2.8 % slow at the limit).

| Car | Class | GT4 place (field 1.000) | Ours, before | Ours, after | GT3 tracks, after |
|---|---|---|---|---|---|
| Corvette '69 | Road A | 1.013 | -1.4 % | +0.9 % | 1.007 |
| Chevelle SS 454 | Road A | 1.018 | -2.0 % | +0.2 % | 1.004 |
| Charger Super Bee | Road A | 1.018 | -1.4 % | +0.7 % | 1.010 |
| Superbird | Road B | 1.027 | -1.7 % | -0.2 % | 1.003 |
| Camaro SS '69 | Road B | 1.037 | -1.3 % | +0.9 % | 1.027 |
| GTO | Road B | 1.043 | -2.2 % | +0.3 % | 1.024 |
| 350Z | Road A | 0.986 | +4.0 % | +2.8 % | 0.995 |
| M3 | Road A | 0.988 | +2.5 % | +0.8 % | 0.984 |

(GT3 tracks: Trial Mountain, Laguna Seca, Midfield against the median road car; Road A 0.948-1.009, Road B 1.007-1.067.)
