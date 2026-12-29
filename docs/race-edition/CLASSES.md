# Race Edition: car classes

Every one of GT3's 188 distinct cars carries **two flags**, like Forza Horizon:

- **Performance class:** how fast it is. Road cars by measured pace (X, S, A, B, C, D, like Forza's PI); race cars by their series.
- **Theme:** what kind of car it is (JDM Sports, American Muscle, Tuner, ...). Race cars' theme is their series.

A race can filter on either flag or both: "Road A" (every car that fast), "JDM Sports" (every JDM car, any speed), or "JDM Sports, Road B" (R32–R34 GT-Rs, Supra RZ, Silvias...).

## How classes work

- **Data, not code.** Both flags live in one text file (`classes.ini`), so membership, names and balance change without a rebuild. A mod car joins with two lines in its own `.ini` (`class =`, `theme =`). Without them it joins by itself: a race car with GT2, GTE or GTLM in its name joins GT2 / GTS, one with GT3, LMGT3, GTD, R8 LMS or C8.R joins GT3 (not a GT3 Cup car), GT500 and GT300 likewise, unless far off its power to weight; one with JGTC in its name, id or tag joins GT500 or GT300, whichever is nearer in power to weight; one whose own name says no series takes it from the mod it came in (all the cars of a mod "NASCAR"; "GT3" there is the game's name); else its donor's race class while its power to weight is within 20% of that class's, else the class of its kind (road, race, rally) nearest in power to weight, with GT3 in GT500's place from 2006 on, today's GT300 cars too; no balance (`class_for_added_car`).
- **Classes for added cars only.** IndyCar / CART, Historic F1, IMSA GTO / Trans-Am, NASCAR, Super Touring and One-Make Cups have none of the game's own cars. A class without cars is not shown, so each appears with the first mod car in it. The words that lead there, on race and rally cars only: `series_class` in `src/game/race_classes.cpp`. "GT3R" says nothing (often the game's name).
- **Road classes by pace.** Every car was timed in headless AI races (three laps after a standing start, best lap) on Trial Mountain, Laguna Seca and Midfield (rally cars: Tahiti, Smokey Mountain, Trial Mountain). Road cars were ranked by their mean lap against the median road car and cut into classes of the sizes the power-to-weight draft had: 37 of the 123 road cars moved (the RX-7 RZ and NSX-R up to Road S, the Elise and Spoon Civic down to Road A...).
- **Balance of performance (BoP), a light touch.** Ballast (at most 40 kg) and a power limit or boost (92–104%) per car bring it toward its class's median lap; two rounds of test races set them. Cars within 0.4% of the median run as built. The Quick race's **Balance (BoP)** row turns it off. Measured lap spread (fastest car to slowest / middle half of the class), before → after:

  | Class | Before | After |
  |---|---|---|
  | Road X | 14.5% / 6.3% | 12.9% / 5.0% |
  | Road S | 5.5% / 4.1% | 4.3% / 2.0% |
  | Road A | 4.2% / 1.6% | 2.8% / 0.8% |
  | Road B | 5.3% / 2.4% | 3.6% / 1.1% |
  | Road C | 5.2% / 2.5% | 2.8% / 0.4% |
  | Road D | 8.1% / 6.6% | 5.1% / 3.4% |
  | GT500 | 3.7% / 1.4% | 1.2% / 0.4% |
  | GT2 / GTS | 11.9% / 2.1% | 10.2% / 0.4% |
  | WRC | 2.0% / 1.0% | 1.4% / 0.5% |
  | Touring Cars | 1.8% / 1.6% | 1.4% / 0.9% |
  | Classic Racers | 30.1% / 20.5% | 27.4% / 18.0% |

  The light caps leave the far outliers (Road X's ZZII, the GT40s against the Stratos) where they are; small classes like these wait for GT4's cars.
- **Tyres per class:** road classes on road tyres (the Quick race overhaul's compounds), race classes on slicks, rally on dirt tyres off tarmac.
- **Opponents vehicle**: Any, Same class, Same theme, Class & theme, Same model.

## Decisions so far

1. Both flags on every car (performance class + theme).
2. Tuned cars are in their performance class **and** carry the **Tuner** theme.
3. GT Championship's LM race cars are merged into **GT500** (13 cars).
4. Small classes stay as they are. Cars imported from GT4 can fill them later (after the GT4 tracks).
5. The GT1 road cars (GT-One Road, R390 Road, Speed 12) are their own **GT1 Road** class; they and the Zonda C12S and XJ220 carry the **Hypercars** theme (the 500+ PS tuners carry **Tuner**), so a theme race can still mix GT1 Road and Road X.
6. Names stay.
7. Road classes by measured pace, not power-to-weight; balance a light touch (2026-12-09).

## Performance classes

| Group | Class | Cars | Road: lap pace (1.00 = median road car) · race: kg/PS | Cars |
|---|---|---|---|---|
| Road | **GT1 Road** | 3 | pace 0.75–0.85 | fastest first: Speed 12, GT-ONE Road Car(TS020), R390 GT1 Road Car |
| Road | **Road X** (hypercars) | 5 | pace 0.79–0.90 | fastest first: ZZII(J), XJ220 Road Car, Zonda C12S, Mine's Skyline, Zonda C12 |
| Road | **Road S** (supercars) | 23 | pace 0.91–0.96 | fastest first: NISMO SKYLINE GT-R R-tune, Tuscan Speed 6, RUF RGT … SKYLINE GT-R V・spec II(R34,J), Mustang SVT Cobra R |
| Road | **Road A** (performance) | 34 | pace 0.96–1.00 | fastest first: DB7 Vantage Coupe, Mazda RX-7 Type RS(J), IMPREZA 22B-STi Version(J) … S2000, New Beetle RSi |
| Road | **Road B** (sports) | 36 | pace 1.00–1.06 | fastest first: S2000 Type V(J), 3000GT VR-4, SILVIA SPEC R AERO(J) … MR2 G-Limited(J), 240SX Fastback Type X(J) |
| Road | **Road C** (light sports) | 15 | pace 1.06–1.12 | fastest first: 156 2.5 V6 24V, 328ci, MR-S S EDITION(J) … Mazda MX-5 Miata 1.8 RS(J), Mazda MX-5 Miata(J) |
| Road | **Road D** (city & kei) | 10 | pace 1.12–1.22 | fastest first: STORIA X4(J), VITZ RS 1.5(J), Mazda MX-5 Miata(J) … Mini Cooper 1.3i, ALTO WORKS |
| Race | **Le Mans Prototypes & GT1** | 3 | 1.2–2.4 | Le Mans 1991–99 |
| Race | **GT500** | 13 | 1.7–2.4 | JGTC GT500 2000 + GT3's LM race cars |
| Race | **GT2 / GTS** | 8 | 1.7–2.9 | FIA GT / ALMS GTS |
| Race | **GT2 / GTS B** | 3 | — | GT2 / GTS cars off that class's pace |
| Race | **GT3** | 0 | 2.1–2.4 | today's GT3 race cars: added (mod) cars only, hidden while there are none; the Maserati MC20 GT2 (mod) by its own line, at their pace |
| Race | **GT300** | 3 | 3.3–3.9 | JGTC GT300 |
| Race | **Touring Cars** | 6 | 2.2–2.3 | DTM 2000 / ITC / V8 Supercars |
| Race | **Classic Racers** | 4 | 2.0–5.2 | GT40s, Cobra, Stratos |
| Race | **Formula Classic** | 6 | 0.6–0.8 | F1 1986–94 |
| Rally | **WRC** | 10 | 3.2–4.1 | WRC 1999–2001 |
| Rally | **Group B** | 0 + 5 | 1.9–2.7 | GT4's Group B cars only (GT4_CARS.md) |
| Rally | **Historic Rally** | 2 | 3.5–3.7 | Delta Integrale, Stratos Rally |
| One-make | **Beetle Cup**, **Lupo Cup**, **S2000 Cup**, **BMW 320i Cup** | 1 + 1 + 1 + 0 + 1 | — | VW one-make cups; the Spoon S2000 and GT4's 320i, 5–6% off GT300 at their power cap (2026-12-20) |
| — | **Unlimited** | 1 | 0.8 | Pikes Peak Escudo |

## Themes (road cars) by performance class

| Theme | GT1 Road | X | S | A | B | C | D | Total |
|---|---|---|---|---|---|---|---|---|
| Tuner | · | 2 | 8 | 4 | 1 | · | · | 15 |
| Hypercars | 3 | 2 | · | · | · | · | · | 5 |
| JDM Sports | · | · | 6 | 4 | 12 | 1 | 1 | 24 |
| Rally Homologation | · | · | · | 11 | 5 | · | 1 | 17 |
| Hot Hatches & Compacts | · | · | · | 2 | 5 | 4 | · | 11 |
| Roadsters & Lightweights | · | · | · | 4 | 6 | 6 | 1 | 17 |
| American Muscle | · | · | 3 | 3 | · | · | · | 6 |
| European GT | · | 1 | 6 | 3 | · | · | · | 10 |
| Sport Saloons & Coupes | · | · | · | 1 | 6 | 3 | · | 10 |
| City & Kei | · | · | · | · | · | 1 | 7 | 8 |
| Concept Cars | · | · | · | 2 | 1 | · | · | 3 |

Race cars' theme is their series (GT500, WRC, Touring Cars, ...).

**Left out (not cars you'd race):** the ten "Sample" development cars, region duplicates (`_ext`, `_opt`, US/EU S2000 copies), the hidden R34 M-spec and the special Trueno. They stay in the game, just not in a class.

## Full lists (theme in bold)

### GT1 Road
3 cars, lap pace 0.755–0.846 of the median road car (lower is faster)

- **Hypercars** · TVR Speed 12 (2000) · FR · 811 PS · 1020 kg · 1.26 kg/PS  ·  BoP 104% power  `cerbera_speed12_00`
- **Hypercars** · TOYOTA GT-ONE Road Car(TS020) (1999) · MR · 608 PS · 900 kg · 1.48 kg/PS  ·  BoP +40 kg, 92% power  `gt_one_road_99`
- **Hypercars** · NISSAN R390 GT1 Road Car (1998) · MR · 350 PS · 1180 kg · 3.37 kg/PS  ·  BoP 104% power  `r390_road_98`
### Road X (hypercars)
5 cars, lap pace 0.785–0.899 of the median road car (lower is faster)

- **Tuner** · Tommy kaira ZZII(J) (2000) · 4WD · 550 PS · 1000 kg · 1.82 kg/PS  ·  BoP +40 kg, 92% power  `zz2_00`
- **Hypercars** · Jaguar XJ220 Road Car (1992) · MR · 524 PS · 1375 kg · 2.62 kg/PS  ·  BoP +40 kg, 92% power  `xj220_gt_road_00`
- **Hypercars** · Pagani Zonda C12S (2000) · MR · 551 PS · 1250 kg · 2.27 kg/PS  `zonda_c12s_00`
- **Tuner** · Mine's Skyline (2000) · 4WD · 600 PS · 1340 kg · 2.23 kg/PS  `mines_r34_00`
- **European GT** · Pagani Zonda C12 (2000) · MR · 394 PS · 1250 kg · 3.17 kg/PS  ·  BoP 104% power  `zonda_c12_00`
### Road S (supercars)
23 cars, lap pace 0.913–0.963 of the median road car (lower is faster)

- **Tuner** · NISMO SKYLINE GT-R R-tune (2000) · 4WD · 450 PS · 1560 kg · 3.47 kg/PS  ·  BoP +40 kg, 92% power  `r34_gtr_rtune_00`
- **European GT** · TVR Tuscan Speed 6 (2000) · FR · 365 PS · 1100 kg · 3.01 kg/PS  ·  BoP +40 kg, 92% power  `tuscan_speed6_00`
- **Tuner** · RUF RGT (2000) · RR · 385 PS · 1330 kg · 3.45 kg/PS  ·  BoP +40 kg, 92% power  `r_gt_00`
- **European GT** · 911(996) GT3 (—) · RR · 385 PS · 1330 kg · 3.45 kg/PS  ·  BoP +40 kg, 92% power  `_996_gt3`
- **Tuner** · RUF CTR2 (1996) · 4WD · 520 PS · 1380 kg · 2.65 kg/PS  ·  BoP +40 kg, 92% power  `ctr2_00`
- **Tuner** · Mine's Lancer Evolution VI(J) (2000) · 4WD · 400 PS · 1210 kg · 3.02 kg/PS  ·  BoP +40 kg, 92% power  `mines_evo6_00`
- **Tuner** · NISMO 400R(J) (1996) · 4WD · 400 PS · 1550 kg · 3.88 kg/PS  ·  BoP +40 kg, 92% power  `nismo400r_00`
- **European GT** · TVR Griffith 500 (1998) · FR · 345 PS · 1060 kg · 3.07 kg/PS  ·  BoP +10 kg, 99.5% power  `griffith_500_00`
- **Tuner** · RUF 3400S (2000) · MR · 310 PS · 1300 kg · 4.19 kg/PS  ·  BoP +20 kg, 98.5% power  `_3400s_00`
- **American Muscle** · Chevrolet Corvette Z06 (2000) · FR · 385 PS · 1409 kg · 3.66 kg/PS  ·  BoP +25 kg, 98% power  `corvette_z06_00`
- **Tuner** · NISMO SKYLINE GT-R S-tune (2000) · 4WD · 400 PS · 1500 kg · 3.75 kg/PS  `r32_gtr_stune_00`
- **European GT** · Lotus Esprit SPORT 350 (2000) · MR · 354 PS · 1300 kg · 3.67 kg/PS  `esprit_sport350_00`
- **European GT** · Lotus Esprit V8 SE (1998) · MR · 354 PS · 1380 kg · 3.90 kg/PS  `esprit_v8_se_00`
- **European GT** · Aston Martin Vanquish (2000) · FR · 456 PS · 1820 kg · 3.99 kg/PS  ·  BoP 104% power  `vanquish_00`
- **Tuner** · Spoon S2000(J) (2000) · FR · 275 PS · 1100 kg · 4.00 kg/PS  ·  BoP 104% power  `spoon_s2000_00`
- **JDM Sports** · HONDA NSX Type S Zero(J) (1997) · MR · 280 PS · 1270 kg · 4.54 kg/PS  ·  BoP 104% power  `nsx_s_zero_97`
- **American Muscle** · Dodge Viper GTS (1998) · FR · 456 PS · 1531 kg · 3.36 kg/PS  ·  BoP 104% power  `viper_gts_00`
- **JDM Sports** · TOYOTA SUPRA RZ(J) (1997) · FR · 280 PS · 1510 kg · 5.39 kg/PS  ·  BoP 104% power  `supra_rz_97`
- **JDM Sports** · Mazda RX-7 Type RZ(J) (2000) · FR · 280 PS · 1270 kg · 4.54 kg/PS  ·  BoP 104% power  `rx7_rz_00`
- **JDM Sports** · HONDA NSX Type R(J) (1992) · MR · 280 PS · 1230 kg · 4.39 kg/PS  ·  BoP 104% power  `nsx_r_92`
- **JDM Sports** · NISSAN SKYLINE GT-R V・spec(R34,J) (1999) · 4WD · 280 PS · 1560 kg · 5.57 kg/PS  ·  BoP 104% power  `r34_gtr_v_99`
- **JDM Sports** · NISSAN SKYLINE GT-R V・spec II(R34,J) (2000) · 4WD · 280 PS · 1560 kg · 5.57 kg/PS  ·  BoP 104% power  `r34_gtr_v2_00`
- **American Muscle** · Ford Mustang SVT Cobra R (2000) · FR · 390 PS · 1628 kg · 4.17 kg/PS  ·  BoP 104% power  `mustang_svt_cobrar_00`
### Road A (performance)
34 cars, lap pace 0.963–1.004 of the median road car (lower is faster)

- **European GT** · Aston Martin DB7 Vantage Coupe (2000) · FR · 426 PS · 1775 kg · 4.17 kg/PS  ·  BoP +40 kg, 92% power  `db7_vantage_coupe_00`
- **JDM Sports** · Mazda RX-7 Type RS(J) (1998) · FR · 280 PS · 1280 kg · 4.57 kg/PS  ·  BoP +40 kg, 97% power  `rx7_rs_98`
- **Rally Homologation** · SUBARU IMPREZA 22B-STi Version(J) (1998) · 4WD · 280 PS · 1270 kg · 4.54 kg/PS  ·  BoP +40 kg, 92% power  `impreza_22b_98`
- **Concept Cars** · Nissan Z Concept (2001) · FR · 279 PS · 1320 kg · 4.73 kg/PS  ·  BoP +40 kg, 92% power  `z_detroitver_01`
- **Roadsters & Lightweights** · Lotus Motor Sport Elise (1999) · MR · 203 PS · 700 kg · 3.45 kg/PS  ·  BoP +30 kg, 96% power  `motersport_elise_00`
- **Tuner** · NISMO GT-R LM Road Car (1995) · FR · 305 PS · 1580 kg · 5.18 kg/PS  ·  BoP +40 kg, 92% power  `nismo_gtr_lm_00`
- **Concept Cars** · Mazda RX-8 (2001) · FR · 250 PS · 1200 kg · 4.80 kg/PS  ·  BoP +40 kg, 92% power  `rx8_01`
- **Tuner** · Spoon Civic Type-R(J) (1999) · FF · 218 PS · 820 kg · 3.76 kg/PS  ·  BoP +40 kg, 92% power  `spoon_civic_00`
- **European GT** · Jaguar XKR Coupe (1999) · FR · 375 PS · 1640 kg · 4.37 kg/PS  ·  BoP +30 kg, 98.5% power  `xkr_coupe_00`
- **American Muscle** · Chevrolet Corvette GRAND SPORT (1996) · FR · 335 PS · 1496 kg · 4.47 kg/PS  ·  BoP +40 kg, 92% power  `corvette_gs_96`
- **Roadsters & Lightweights** · Tommy kaira ZZS(J) (1999) · MR · 195 PS · 670 kg · 3.44 kg/PS  ·  BoP +40 kg, 94.5% power  `zzs_00`
- **JDM Sports** · NISSAN SKYLINE GT-R Vspec(R33,J) (1997) · 4WD · 280 PS · 1540 kg · 5.50 kg/PS  `r33_gtr_v_97`
- **Rally Homologation** · MITSUBISHI LANCER Evolution VI RS(J) (1999) · 4WD · 280 PS · 1260 kg · 4.50 kg/PS  `lancer_evo6_rs_99`
- **Sport Saloons & Coupes** · Mercedes-Benz CLK55 (2000) · FR · 352 PS · 1570 kg · 4.46 kg/PS  `clk55_00`
- **Rally Homologation** · MITSUBISHI LANCER Evolution VII RS(J) (2001) · 4WD · 280 PS · 1320 kg · 4.71 kg/PS  `lancer_evo7_rs_01`
- **Rally Homologation** · SUBARU IMPREZA WRX STi(J) (2000) · 4WD · 280 PS · 1430 kg · 5.11 kg/PS  `impreza_wrx_00`
- **Rally Homologation** · MITSUBISHI LANCER Evolution VI GSR T.M.E.(J) (2000) · 4WD · 280 PS · 1360 kg · 4.86 kg/PS  `lancer_evo6_tommi_gsr_00`
- **Rally Homologation** · MITSUBISHI LANCER Evolution VI GSR(J) (1999) · 4WD · 280 PS · 1360 kg · 4.86 kg/PS  `lancer_evo6_gsr_99`
- **Rally Homologation** · MITSUBISHI LANCER Evolution VII GSR(J) (2001) · 4WD · 280 PS · 1400 kg · 5.00 kg/PS  `lancer_evo7_gsr_01`
- **American Muscle** · Chevrolet Camaro SS (2000) · FR · 330 PS · 1560 kg · 4.73 kg/PS  `camaro_ss_00`
- **Rally Homologation** · SUBARU IMPREZA SEDAN WRX STi (1999) · 4WD · 280 PS · 1270 kg · 4.54 kg/PS  ·  BoP 102% power  `impreza_wrx_99`
- **Rally Homologation** · MITSUBISHI LANCER Evolution V GSR(J) (1998) · 4WD · 280 PS · 1360 kg · 4.86 kg/PS  ·  BoP 101.5% power  `lancer_evo5_gsr_98`
- **Hot Hatches & Compacts** · Renault Clio Sport V6 24V (2000) · MR · 230 PS · 1335 kg · 5.80 kg/PS  ·  BoP 103% power  `clio_sport_v6_00`
- **JDM Sports** · Acura NSX (1993) · MR · 280 PS · 1370 kg · 4.89 kg/PS  ·  BoP 104% power  `acura_nsx_93`
- **Tuner** · Tom's X540 CHASER(J) (2000) · FR · 320 PS · 1490 kg · 4.66 kg/PS  ·  BoP 104% power  `toms_chaser_00`
- **JDM Sports** · NISSAN SKYLINE GT-R Vspec II(R32,J) (1994) · 4WD · 280 PS · 1500 kg · 5.36 kg/PS  ·  BoP 104% power  `r32_gtr_v2_00`
- **Tuner** · MUGEN S2000(J) (2000) · FR · 250 PS · 1240 kg · 4.96 kg/PS  ·  BoP 104% power  `mugen_s2000_00`
- **Rally Homologation** · SUBARU IMPREZA SPORTS WAGON STi(J) (2000) · 4WD · 280 PS · 1430 kg · 5.11 kg/PS  ·  BoP 104% power  `impreza_wg_wrx_00`
- **Rally Homologation** · SUBARU IMPREZA WAGON WRX STi (1999) · 4WD · 280 PS · 1310 kg · 4.68 kg/PS  ·  BoP 104% power  `impreza_wg_wrx_99`
- **European GT** · Aston Martin V8 Vantage (1997) · FR · 558 PS · 1990 kg · 3.57 kg/PS  ·  BoP 104% power  `v8_vantage_00`
- **Roadsters & Lightweights** · Lotus Elise 190 (1998) · MR · 193 PS · 670 kg · 3.47 kg/PS  ·  BoP 104% power  `elise_190_00`
- **American Muscle** · Chevrolet Camaro Z28 (1997) · FR · 289 PS · 1561 kg · 5.40 kg/PS  ·  BoP 104% power  `camaro_z28_coupe_97`
- **Roadsters & Lightweights** · HONDA S2000 (1999) · FR · 250 PS · 1240 kg · 4.96 kg/PS  ·  BoP 104% power  `s2000_99`
- **Hot Hatches & Compacts** · Volkswagen New Beetle RSi (2000) · 4WD · 228 PS · 1156 kg · 5.07 kg/PS  ·  BoP 104% power  `beetle_rsi_00`
### Road B (sports)
36 cars, lap pace 1.004–1.057 of the median road car (lower is faster)

- **Roadsters & Lightweights** · HONDA S2000 Type V(J) (2000) · FR · 250 PS · 1260 kg · 5.04 kg/PS  ·  BoP +40 kg, 92% power  `s2000_typev_00`
- **JDM Sports** · MITSUBISHI 3000GT VR-4 (1999) · 4WD · 280 PS · 1680 kg · 6.00 kg/PS  ·  BoP +40 kg, 92% power  `gto_tt_99`
- **JDM Sports** · NISSAN SILVIA SPEC R AERO(J) (1999) · FR · 250 PS · 1240 kg · 4.96 kg/PS  ·  BoP +40 kg, 92% power  `s15_specr_aero_99`
- **JDM Sports** · Acura NSX (1997) · MR · 294 PS · 1392 kg · 4.73 kg/PS  ·  BoP +40 kg, 92% power  `acura_nsx_32l_97`
- **Sport Saloons & Coupes** · Mercedes-Benz CL600 (2000) · FR · 367 PS · 1955 kg · 5.33 kg/PS  ·  BoP +40 kg, 92% power  `cl600_00`
- **JDM Sports** · MITSUBISHI 3000GT VR-4 TURBO (1995) · 4WD · 280 PS · 1710 kg · 6.11 kg/PS  ·  BoP +40 kg, 92% power  `gto_tt_95`
- **JDM Sports** · NISSAN 300ZX (1998) · FR · 280 PS · 1520 kg · 5.43 kg/PS  ·  BoP +40 kg, 92.5% power  `z_s_2seat_tt_98`
- **JDM Sports** · TOYOTA SUPRA SZ-R(J) (1997) · FR · 225 PS · 1450 kg · 6.44 kg/PS  ·  BoP +40 kg, 92% power  `supra_szr_97`
- **JDM Sports** · NISSAN 300ZX (1998) · FR · 280 PS · 1580 kg · 5.64 kg/PS  ·  BoP +20 kg, 98.5% power  `z_r_2by2_tt_98`
- **Rally Homologation** · TOYOTA CELICA GT-FOUR(ST205,J) (1997) · 4WD · 255 PS · 1380 kg · 5.41 kg/PS  ·  BoP +40 kg, 92.5% power  `celica_gt_four_95`
- **Roadsters & Lightweights** · Vauxhall VX220 (2000) · MR · 147 PS · 850 kg · 5.78 kg/PS  ·  BoP +30 kg, 96.5% power  `vauxhall_vx220_00`
- **Sport Saloons & Coupes** · Audi S4 (1999) · 4WD · 265 PS · 1510 kg · 5.70 kg/PS  ·  BoP +40 kg, 92% power  `s4_00`
- **Roadsters & Lightweights** · Opel Speedster (2000) · MR · 147 PS · 850 kg · 5.78 kg/PS  ·  BoP +40 kg, 96% power  `opel_speedster_00`
- **Rally Homologation** · MITSUBISHI LANCER Evolution IV GSR(J) (1996) · 4WD · 280 PS · 1350 kg · 4.82 kg/PS  ·  BoP +25 kg, 98.5% power  `lancer_evo4_96`
- **Tuner** · CELICA TRD Sports M(J) (2000) · FF · 200 PS · 1140 kg · 5.70 kg/PS  ·  BoP +40 kg, 96.5% power  `trd_celica_sportm_00`
- **Roadsters & Lightweights** · TOYOTA MR2 GT-S(J) (1998) · MR · 245 PS · 1270 kg · 5.18 kg/PS  `mr2_gts_98`
- **Hot Hatches & Compacts** · HONDA INTEGRA Type R 98 spec(J) (1998) · FF · 200 PS · 1080 kg · 5.40 kg/PS  `integra_r_98`
- **Sport Saloons & Coupes** · Acura CL 3.2 Type S (2000) · FF · 264 PS · 1574 kg · 5.96 kg/PS  `acura_cl_types_00`
- **Rally Homologation** · SUBARU LEGACY B4 RSK(J) (1998) · 4WD · 280 PS · 1410 kg · 5.04 kg/PS  `legacy_b4_rsk_98`
- **Hot Hatches & Compacts** · MITSUBISHI FTO GP Version R(J) (1997) · FF · 200 PS · 1150 kg · 5.75 kg/PS  ·  BoP 101.5% power  `fto_gpr_97`
- **JDM Sports** · Mazda RX-7 INFINI III(FC,J) (1990) · FR · 215 PS · 1200 kg · 5.58 kg/PS  ·  BoP 104% power  `rx7_a3_90`
- **JDM Sports** · NISSAN 240SX K's AERO(J) (1996) · FR · 220 PS · 1250 kg · 5.68 kg/PS  ·  BoP 104% power  `s14_ks_aero_96`
- **Rally Homologation** · SUBARU LEGACY B4 BLITZEN(J) (2000) · 4WD · 280 PS · 1470 kg · 5.25 kg/PS  ·  BoP 102% power  `legacy_b4_blitzen_00`
- **Rally Homologation** · SUBARU LEGACY TOURING WAGON GT-B(J) (1996) · 4WD · 280 PS · 1430 kg · 5.11 kg/PS  ·  BoP 104% power  `legacy_gtb_96`
- **Roadsters & Lightweights** · Mercedes-Benz SLK 230 Kompressor (1999) · FR · 196 PS · 1325 kg · 6.76 kg/PS  ·  BoP 104% power  `slk230_komp_00`
- **Sport Saloons & Coupes** · TOYOTA ALTEZZA RS200(J) (1998) · FR · 210 PS · 1340 kg · 6.38 kg/PS  ·  BoP 104% power  `altezza_rs200_98`
- **Sport Saloons & Coupes** · Audi TT 1.8T quattro (2000) · 4WD · 225 PS · 1395 kg · 6.20 kg/PS  ·  BoP 104% power  `tt_00`
- **Concept Cars** · Acura RSX Type-S (2001) · FF · 203 PS · 1249 kg · 6.15 kg/PS  ·  BoP 104% power  `rsx_detroitver_01`
- **JDM Sports** · NISSAN SILVIA K's (S13 2000cc,J) (1991) · FR · 205 PS · 1170 kg · 5.71 kg/PS  ·  BoP 104% power  `s13_ks_91`
- **Hot Hatches & Compacts** · Fiat Coupe Turbo Plus (2000) · FF · 223 PS · 1330 kg · 5.96 kg/PS  ·  BoP 104% power  `coupe_turboplus_00`
- **Sport Saloons & Coupes** · HONDA ACCORD Euro-R(J) (2000) · FF · 220 PS · 1330 kg · 6.05 kg/PS  ·  BoP 104% power  `accord_euror_00`
- **Hot Hatches & Compacts** · TOYOTA CELICA SS-II(J) (1999) · FF · 190 PS · 1140 kg · 6.00 kg/PS  ·  BoP 104% power  `celica_ss2_99`
- **Hot Hatches & Compacts** · HONDA CIVIC Type R(EK,J) (1998) · FF · 185 PS · 1050 kg · 5.68 kg/PS  ·  BoP 104% power  `civic_r_98`
- **JDM Sports** · NISSAN SKYLINE GTS-t Type M(R32,J) (1991) · FR · 215 PS · 1260 kg · 5.86 kg/PS  ·  BoP 104% power  `r32_gtst_m_91`
- **Roadsters & Lightweights** · TOYOTA MR2 G-Limited(J) (1998) · MR · 200 PS · 1220 kg · 6.10 kg/PS  ·  BoP 104% power  `mr2_glimited_98`
- **JDM Sports** · NISSAN 240SX Fastback Type X(J) (1996) · FR · 205 PS · 1220 kg · 5.95 kg/PS  ·  BoP 104% power  `_180sx_x_96`
### Road C (light sports)
15 cars, lap pace 1.062–1.117 of the median road car (lower is faster)

- **Sport Saloons & Coupes** · Alfa Romeo 156 2.5 V6 24V (1999) · FF · 193 PS · 1320 kg · 6.84 kg/PS  ·  BoP +40 kg, 92% power  `_156_25v6_00`
- **Sport Saloons & Coupes** · BMW 328ci (1999) · FR · 193 PS · 1465 kg · 7.59 kg/PS  ·  BoP +40 kg, 92% power  `_328ci_00`
- **Roadsters & Lightweights** · TOYOTA MR-S S EDITION(J) (1999) · MR · 140 PS · 970 kg · 6.93 kg/PS  ·  BoP +40 kg, 93% power  `mrs_sedition_99`
- **Hot Hatches & Compacts** · TOYOTA CELICA SS-II(ST202,J) (1997) · FF · 200 PS · 1200 kg · 6.00 kg/PS  ·  BoP +40 kg, 93% power  `celica_ss2_97`
- **Hot Hatches & Compacts** · Acura INTEGRA Type R (1996) · FF · 200 PS · 1197 kg · 5.99 kg/PS  ·  BoP +40 kg, 95% power  `acura_integra_typer_00`
- **Hot Hatches & Compacts** · HONDA CIVIC SiR-II(EG,J) (1993) · FF · 170 PS · 950 kg · 5.59 kg/PS  ·  BoP +40 kg, 95% power  `civic_sir2_93`
- **Roadsters & Lightweights** · Mazda MX-5 Miata LS (2000) · FR · 160 PS · 1070 kg · 6.69 kg/PS  `roadster_rs_00`
- **JDM Sports** · NISSAN SILVIA K's (S13 1800cc,J) (1988) · FR · 175 PS · 1120 kg · 6.40 kg/PS  `s13_ks_88`
- **Sport Saloons & Coupes** · TOYOTA Lexus IS (1998) · FR · 160 PS · 1310 kg · 8.19 kg/PS  `altezza_as200_98`
- **Roadsters & Lightweights** · NISSAN SILVIA Varietta(J) (2000) · FR · 165 PS · 1330 kg · 8.06 kg/PS  `silvia_varietta_00`
- **Hot Hatches & Compacts** · Peugeot 206 S16 (1999) · FF · 140 PS · 1080 kg · 7.71 kg/PS  ·  BoP 103% power  `_206_s16_00`
- **Roadsters & Lightweights** · HONDA CR-X Del-Sol SiR(J) (1995) · FF · 170 PS · 1100 kg · 6.47 kg/PS  ·  BoP 104% power  `delsol_sir_95`
- **City & Kei** · Chrysler PT Cruiser (2000) · FF · 152 PS · 1270 kg · 8.36 kg/PS  ·  BoP 104% power  `pt_cruiser_00`
- **Roadsters & Lightweights** · Mazda MX-5 Miata 1.8 RS(J) (1998) · FR · 145 PS · 1030 kg · 7.10 kg/PS  ·  BoP 104% power  `roadster_18rs_98`
- **Roadsters & Lightweights** · Mazda MX-5 Miata(J) (—) · FR · 120 PS · 940 kg · 7.83 kg/PS  ·  BoP 104% power  `roadster_j_lim_91`
### Road D (city & kei)
10 cars, lap pace 1.124–1.215 of the median road car (lower is faster)

- **Rally Homologation** · Daihatsu STORIA X4(J) (1998) · 4WD · 120 PS · 840 kg · 7.00 kg/PS  ·  BoP +40 kg, 92% power  `storia_x4_98`
- **City & Kei** · TOYOTA VITZ RS 1.5(J) (2000) · FF · 110 PS · 940 kg · 8.55 kg/PS  ·  BoP +40 kg, 92% power  `vitz_rs15_00`
- **Roadsters & Lightweights** · Mazda MX-5 Miata(J) (—) · FR · 130 PS · 980 kg · 7.54 kg/PS  ·  BoP +40 kg, 92% power  `roadster_sr_lim_97`
- **City & Kei** · Volkswagen New Beetle 2.0 (2000) · FF · 117 PS · 1256 kg · 10.74 kg/PS  ·  BoP +40 kg, 94.5% power  `beetle_20_00`
- **JDM Sports** · TOYOTA SPRINTER TRUENO GT-APEX (1985) · FR · 130 PS · 925 kg · 7.12 kg/PS  ·  BoP +10 kg, 99% power  `trueno_gt_apex_85`
- **City & Kei** · MAZDA DEMIO GL-X(J) (1999) · FF · 100 PS · 960 kg · 9.60 kg/PS  `demio_glx_00`
- **City & Kei** · TOYOTA VITZ Euro Edition(J) (2000) · FF · 88 PS · 850 kg · 9.66 kg/PS  ·  BoP 104% power  `vitz_euro_00`
- **City & Kei** · Daihatsu MIRA TR-XX AVANZATO R(J) (1997) · FF · 64 PS · 700 kg · 10.94 kg/PS  ·  BoP 104% power  `mira_tr_xx_avar_97`
- **City & Kei** · Mini Cooper 1.3i (—) · FF · 62 PS · 720 kg · 11.61 kg/PS  ·  BoP 104% power  `mini_cooper_13i_00`
- **City & Kei** · SUZUKI ALTO WORKS (1997) · 4WD · 64 PS · 710 kg · 11.09 kg/PS  ·  BoP 104% power  `altoworks_sport_ltd_97`
### Formula Gran Turismo

- **Formula Gran Turismo** · Formula Gran Turismo (GT4, 2004) · MR · 900 PS · 550 kg · 0.61 kg/PS  `formula_gran_turismo_04_gt4`
### Formula Classic
6 cars

- **Formula Classic** · F090/S (1990) · MR · 701 PS · 540 kg · 0.77 kg/PS  `mclaren_mp4_5b`
- **Formula Classic** · F686/M (1986) · MR · 940 PS · 540 kg · 0.57 kg/PS  ·  BoP +40 kg, 92% power  `williams_fw11`
- **Formula Classic** · F687/S (1986) · MR · 901 PS · 540 kg · 0.60 kg/PS  ·  BoP +5 kg, 99.5% power  `lotus_99t`
- **Formula Classic** · F094/S (1994) · MR · 802 PS · 540 kg · 0.67 kg/PS  ·  BoP +40 kg, 92% power  `williams_fw16a`
- **Formula Classic** · F094/H (1994) · MR · 802 PS · 540 kg · 0.67 kg/PS  ·  BoP +40 kg, 93% power  `williams_fw16b`
- **Formula Classic** · F688/S (1988) · MR · 801 PS · 540 kg · 0.67 kg/PS  ·  BoP 104% power  `mclaren_mp4_4`
### Le Mans Prototypes & GT1
3 cars

- **Le Mans Prototypes & GT1** · TOYOTA GT-ONE Race Car(TS020) (1999) · MR · 608 PS · 900 kg · 1.48 kg/PS  `gt_one_race_99`
- **Le Mans Prototypes & GT1** · NISSAN R390 GT1 LM Race Car (1998) · MR · 550 PS · 900 kg · 1.64 kg/PS  `r390_race_98`
- **Le Mans Prototypes & GT1** · MAZDA 787B (1991) · MR · 700 PS · 830 kg · 1.19 kg/PS  ·  BoP +10 kg, 98.5% power  `_787b_91`
### GT500
13 cars

- **GT500** · TOYOTA Castrol Tom's SUPRA (2000) · FR · 470 PS · 1100 kg · 2.34 kg/PS  `castrol_supra_00`
- **GT500** · TOYOTA DENSO SARD SUPRA GT (2000) · FR · 470 PS · 1100 kg · 2.34 kg/PS  ·  BoP +15 kg, 98.5% power  `denso_supra_00`
- **GT500** · NISSAN CALSONIC SKYLINE (2000) · FR · 460 PS · 1100 kg · 2.39 kg/PS  ·  BoP 104% power  `calsonic_gtr_00`
- **GT500** · NISSAN LOCTITE ZEXEL GT-R (2000) · FR · 460 PS · 1100 kg · 2.39 kg/PS  ·  BoP 104% power  `loctite_gtr_00`
- **GT500** · HONDA RAYBRIG NSX (2000) · MR · 480 PS · 1150 kg · 2.40 kg/PS  ·  BoP 104% power  `raybrig_nsx_00`
- **GT500** · HONDA Castrol MUGEN NSX (2000) · MR · 480 PS · 1150 kg · 2.40 kg/PS  ·  BoP 103% power  `castrol_nsx_00`
- **GT500** · HONDA ARTA NSX (2000) · MR · 480 PS · 1150 kg · 2.40 kg/PS  ·  BoP 102.5% power  `arta_nsx_00`
- **GT500** · NISSAN PENNZOIL NISMO GT-R (1999) · FR · 500 PS · 1200 kg · 2.40 kg/PS  ·  BoP 104% power  `penzoil_gtr_99`
- **GT500** · MAZDA RX-7 LM Race Car (—) · FR · 580 PS · 1050 kg · 1.81 kg/PS  ·  BoP +40 kg, 92% power  `rx7_lm_race_00`
- **GT500** · HONDA S2000 LM Race Car (—) · FR · 595 PS · 1050 kg · 1.76 kg/PS  ·  BoP +40 kg, 92% power  `s2000_lm_race_00`
- **GT500** · TOYOTA ALTEZZA LM Race Car (—) · FR · 605 PS · 1150 kg · 1.90 kg/PS  ·  BoP +40 kg, 95% power  `altezza_lm_race_00`
- **GT500** · SUBARU IMPREZA LM Race Car (—) · 4WD · 580 PS · 1150 kg · 1.98 kg/PS  ·  BoP +10 kg, 99% power  `impreza_lm_race_00`
- **GT500** · MITSUBISHI FTO LM Race Car (—) · 4WD · 576 PS · 980 kg · 1.70 kg/PS  ·  BoP +40 kg, 93.5% power  `fto_lm_race_00`
### GT2 / GTS
8 cars

- **GT2 / GTS** · Chrysler Viper GTS-R Team Oreca (2000) · FR · 597 PS · 1150 kg · 1.93 kg/PS  ·  BoP +40 kg, 97% power  `viper_gtsr_oreca_00`
- **GT2 / GTS** · Dodge Viper GTS-R Team Oreca (2000) · FR · 597 PS · 1150 kg · 1.93 kg/PS  ·  BoP +40 kg, 97% power  `dodge_viper_gtsr_oreca_00`
- **GT2 / GTS** · Chevrolet Corvette C5R (2000) · FR · 629 PS · 1139 kg · 1.81 kg/PS  `corvette_cr5_00`
- **GT2 / GTS** · Gillet Vertigo Race Car (1997) · FR · 425 PS · 803 kg · 1.89 kg/PS  ·  BoP 104% power  `vertigo_97`
- **GT2 / GTS** · Pagani Zonda Race Car (—) · MR · 661 PS · 1150 kg · 1.74 kg/PS  ·  BoP +40 kg, 92% power  `zonda_race_00`
- **GT2 / GTS** · Chevrolet Camaro Race Car (—) · FR · 601 PS · 1160 kg · 1.93 kg/PS  ·  BoP 103.5% power  `camaro_race_00`
- **GT2 / GTS** · DIABLO (2000) · MR · 600 PS · 1200 kg · 2.00 kg/PS  ·  BoP +40 kg, 95% power  `diablo_gt_00`
- **GT2 / GTS** · Panoz Esperante GTR-1 (1998) · FR · 597 PS · 1150 kg · 1.93 kg/PS  ·  BoP 104% power  `panoz_esperante_race_98`  (from Le Mans Prototypes & GT1, 2026-12-21: 10% off that class's pace)
### GT2 / GTS B
3 cars (and from GT4 the BMW M3 GTR, +40 kg, 92% power, and the Amuse S2000 GT1, +40 kg, 97% power, 3.6% off the GT500 pace at 104%): the GT2 / GTS cars 4–8% off that class's pace at 104% power, moved to a class of their own (2026-12-21; within 1% of each other on Trial Mountain, Grand Valley, Laguna Seca, Seattle and Suzuka)

- **GT2 / GTS B** · Lister Storm V12 Race Car (1999) · FR · 602 PS · 1438 kg · 2.39 kg/PS  ·  BoP +40 kg, 94% power  `storm_v12_race_00`
- **GT2 / GTS B** · Dodge Viper GTSR Concept (2000) · FR · 505 PS · 1475 kg · 2.92 kg/PS  ·  BoP 104% power  `viper_gtsr_00`
- **GT2 / GTS B** · Jaguar XJ220 Race Car (1992) · MR · 550 PS · 1320 kg · 2.40 kg/PS  ·  BoP +40 kg, 93% power  `xj220_gt_race_00`  (from Le Mans Prototypes & GT1, 2026-12-21: 12% off that class's pace)
### GT300
4 cars

- **GT300** · TOYOTA SuperAutoBacs APEX MR-S (2000) · MR · 300 PS · 1125 kg · 3.75 kg/PS  ·  BoP +40 kg, 95% power  `mrs_autobacs_00`
- **GT300** · NISSAN C-WEST RAZO SILVIA (2001) · FR · 300 PS · 1150 kg · 3.83 kg/PS  ·  BoP +25 kg, 98% power  `razo_silvia_01`
- **GT300** · Renault Clio Sport Race Car (2000) · MR · 298 PS · 1150 kg · 3.86 kg/PS  ·  BoP 104% power  `clio_sport_race_00`
### Touring Cars
6 cars

- **Touring Cars** · Opel Astra Touring Car (2000) · FR · 460 PS · 1000 kg · 2.17 kg/PS  ·  BoP +10 kg, 99% power  `opel_astra_race_00`
- **Touring Cars** · Vauxhall Astra Touring Car (2000) · FR · 460 PS · 1000 kg · 2.17 kg/PS  `vauxhall_astra_race_00`
- **Touring Cars** · Mercedes-Benz CLK Touring Car (2000) · FR · 450 PS · 1000 kg · 2.22 kg/PS  `clk_race_00`
- **Touring Cars** · Opel Caribra Touring Car (1995) · 4WD · 456 PS · 1060 kg · 2.32 kg/PS  ·  BoP 104% power  `opel_calibra_race_95`
- **Touring Cars** · Vauxhall Caribra Touring Car (1995) · 4WD · 456 PS · 1060 kg · 2.32 kg/PS  ·  BoP 104% power  `vauxhall_calibra_race_95`
- **Touring Cars** · Tickford Falcon XR8 Race Car (—) · FR · 608 PS · 1350 kg · 2.22 kg/PS  `falcon_xr8_race_00`
### Classic Racers
4 cars

- **Classic Racers** · Ford GT40 Race Car (1969) · MR · 500 PS · 998 kg · 2.00 kg/PS  ·  BoP +40 kg, 92% power  `gt40_race_69`
- **Classic Racers** · Ford GT40 (1966) · MR · 310 PS · 998 kg · 3.22 kg/PS  ·  BoP +40 kg, 92% power  `gt40_66`
- **Classic Racers** · Shelby Cobra (1967) · FR · 492 PS · 1068 kg · 2.17 kg/PS  ·  BoP 104% power  `cobra_67`
- **Classic Racers** · Lancia Stratos (—) · MR · 188 PS · 980 kg · 5.21 kg/PS  ·  BoP 104% power  `stratos_00`
### WRC
10 cars

- **WRC** · Citroën Xsara Rally Car (1999) · FF · 299 PS · 960 kg · 3.21 kg/PS  ·  BoP +15 kg, 98.5% power  `xsara_wrc_99`
- **WRC** · TOYOTA CELICA Rally Car (—) · 4WD · 300 PS · 1200 kg · 4.00 kg/PS  ·  BoP 104% power  `celica_wrc_00`
- **WRC** · Peugeot 206 Rally Car (1999) · 4WD · 304 PS · 1230 kg · 4.05 kg/PS  `_206_wrc_99`
- **WRC** · Ford Escort Rally Car (1998) · 4WD · 304 PS · 1230 kg · 4.05 kg/PS  ·  BoP 104% power  `escort_wrc_00`
- **WRC** · Ford Focus Rally Car (1998) · 4WD · 304 PS · 1230 kg · 4.05 kg/PS  `focus_wrc_99`
- **WRC** · SUBARU IMPREZA Rally Car (1999) · 4WD · 304 PS · 1230 kg · 4.05 kg/PS  `impreza_wrc_99`
- **WRC** · TOYOTA COROLLA Rally Car (1999) · 4WD · 303 PS · 1230 kg · 4.06 kg/PS  ·  BoP 103.5% power  `corolla_wrc_99`
- **WRC** · MITSUBISHI LANCER Evolution VI Rally Car (1999) · 4WD · 302 PS · 1230 kg · 4.07 kg/PS  `evo6_wrc_99`
- **WRC** · MITSUBISHI LANCER Evolution VII Rally Car (2001) · 4WD · 305 PS · 1230 kg · 4.03 kg/PS  ·  BoP +15 kg, 99% power  `lancer_wrc_proto_01`
- **WRC** · SUBARU IMPREZA Rally Car prototype (2001) · 4WD · 305 PS · 1230 kg · 4.03 kg/PS  `impreza_wrc_prot_01`
### Historic Rally
2 cars

- **Historic Rally** · Lancia Delta HF Integrale Rally Car (—) · 4WD · 300 PS · 1120 kg · 3.73 kg/PS  `delta_hf_integrale_wrc_00`
- **Historic Rally** · Lancia Stratos Rally Car (—) · MR · 282 PS · 980 kg · 3.48 kg/PS  `stratos_wrc_00`
### One-make: Beetle Cup
1 cars

- **Beetle Cup** · Volkswagen New Beetle Cup car (2000) · FF · 204 PS · 1170 kg · 5.74 kg/PS  `beetle_cup_00`
### One-make: Lupo Cup
1 cars

- **Lupo Cup** · Volkswagen Lupo Cup car (2000) · FF · 125 PS · 840 kg · 6.72 kg/PS  `lupo_cup_00`
### One-make: S2000 Cup
1 cars

- **S2000 Cup** · Spoon S2000 Race Car(J) (2000) · FR · 315 PS · 1050 kg · 3.33 kg/PS  `spoon_s2000_race_00`
### One-make: BMW 320i Cup
0 cars + GT4's BMW 320i Touring Car `_320i_etcc_03_gt4` (GT4_CARS.md)
### Unlimited
1 cars

- **Unlimited** · SUZUKI ESCUDO Pikes Peak Version (1998) · 4WD · 995 PS · 800 kg · 0.80 kg/PS  `escudo_pikespeak_00`
