#!/usr/bin/env python3
"""Gran Turismo 4 cars as a GT3 mod, made from the player's own GT4 disc.

    python3 tools/gt4_cars/make_gt4_cars.py <gt3tool> <gt4tool> <GT3 disc> <GT4 disc> <mods folder> [<gt3r>]

Writes <mods folder>/gt4_cars: per car a car file (cars/<label>.ini), its GT4 body (models/<label>.glb, the race's model
with the driver in; models/<label>_menu.glb, the showroom's) and its own rims (wheels/gt4_<disc model>.ini, a mod wheel only
it wears), models/<label>_lights.glb (the evening's and night's body, lights on), and makers/ for GT4 makers GT3's discs lack. Nothing of it
is kept with the game: the numbers, the torque curve, the lamps and the bodies are read from the disc each time
(gt4tool from GT4 Revisited: cardb, car, car-lamps; gt3tool gt4-car), the rest (suspension, steering, compounds, brakes,
sound) is the GT3 donor's (docs/MODDING.md "Adding cars"). The cars' classes are in src/game/race_classes.ini.

The cars are in CARS below, with what GT4's database does not say: the GT3 donor, drag, the paint, and the road-test
figures the car file keeps for `gt3tool modcar` (magazine tests of the time).
"""

import os
import re
import subprocess
import sys

MOD = "gt4_cars"
VERSION = "1.7"

# label (GT4's) -> what GT4's database lacks. The GT3 label is GT4's with "_gt4" (as its courses'). Donor: the Mustang SVT
# Cobra R (on the Camaro SS the Chevelle spun at Laguna Seca every lap: docs/race-edition/GT4_CARS.md).
CARS = {
    "chevelle_ss_454_ls6_70": dict(
        maker="Chevrolet", name="Chevelle SS 454", donor="mustang_svt_cobrar_00", grip=94, cd=0.45, area=2.05, paint=0,
        ref=dict(zero_to_60_s=6.1, quarter_mile_s=13.8, top_speed_kmh=210)),
    "roadrunner_superbird_70": dict(
        maker="Plymouth", name="Superbird", donor="mustang_svt_cobrar_00", grip=94, cd=0.30, area=2.15, paint=0,
        ref=dict(zero_to_60_s=5.5, quarter_mile_s=14.3, top_speed_kmh=240)),
    "charger_superbee_426_hemi_71": dict(
        maker="Dodge", name="Charger Super Bee 426 Hemi", donor="mustang_svt_cobrar_00", grip=94, cd=0.44, area=2.10, paint=0,
        ref=dict(zero_to_60_s=5.7, quarter_mile_s=13.7, top_speed_kmh=220)),
    "pontiac_gto_389_348_64": dict(
        maker="Pontiac", name="Tempest Le Mans GTO", donor="mustang_svt_cobrar_00", grip=94, cd=0.46, area=2.00, paint=0,
        ref=dict(zero_to_60_s=6.6, quarter_mile_s=14.8, top_speed_kmh=195)),
}

# The prototypes: Group C, the Le Mans prototypes of 1999-2004 and the Can-Am cars, on GT3's Group C car, the 787B (its
# suspension, compounds, brakes and downforce). Race cars have no road tests.
_PROTO = dict(donor="_787b_91", category="race", paint=0, ref={})
CARS.update({
    "xjr9_race_88": dict(_PROTO, maker="Jaguar", name="XJR-9", cd=0.38, area=1.70),
    "sauber_mercedes_c9_89": dict(_PROTO, maker="Mercedes-Benz", name="Sauber Mercedes C9", cd=0.36, area=1.70),
    "r89c_89": dict(_PROTO, maker="Nissan", name="R89C", cd=0.40, area=1.70),
    "r92cp_92": dict(_PROTO, maker="Nissan", name="R92CP", cd=0.40, area=1.70),
    "minolta_toyota_88cv_89": dict(_PROTO, maker="Toyota", name="MINOLTA 88C-V", cd=0.40, area=1.70),
    "_905b_evo1_exxon_92": dict(_PROTO, maker="Peugeot", name="905 Evo 1B", cd=0.38, area=1.65),
    "r8_race_01": dict(_PROTO, maker="Audi", name="R8", cd=0.40, area=1.65),
    "exp_speed8_03": dict(_PROTO, maker="Bentley", name="Speed 8", cd=0.38, area=1.70),
    "v12_lmr_99": dict(_PROTO, maker="BMW", name="V12 LMR", cd=0.40, area=1.65),
    "pescarolo_c60_03": dict(_PROTO, maker="Pescarolo", name="Courage C60 Peugeot", cd=0.40, area=1.65),
    "pescarolo_c60_lmp1_04": dict(_PROTO, maker="Pescarolo", name="Courage C60 Judd", cd=0.40, area=1.65),
    "toyota7_70": dict(_PROTO, maker="Toyota", name="Toyota 7", cd=0.42, area=1.55),
    "chaparral_2d_race_67": dict(_PROTO, maker="Chaparral", name="2D", cd=0.40, area=1.70),
    "chaparral_2j_race_70": dict(_PROTO, maker="Chaparral", name="2J", cd=0.45, area=1.75, height=1040),  # (GT4 has no height)
})

# GT1 and GT race cars, each on the GT3 race car nearest it: the GT1 cars on the R390 GT1, the Ford GTs on the Zonda race
# car (mid-engined GTS), the M3 GTR on the Corvette C5-R, the '63 Corvette on the Camaro race car (on the Cobra it spun every lap). (GT3 has the Zonda LM.)
_RACE = dict(category="race", paint=0, ref={})
CARS.update({
    "clk_gtr_race_98": dict(_RACE, donor="r390_race_98", maker="Mercedes-Benz", name="CLK-GTR", cd=0.38, area=1.85),
    "mclaren_f1_gtr_long_97": dict(_RACE, donor="r390_race_98", maker="BMW", name="McLaren F1 GTR", cd=0.38, area=1.85),
    # (GT4 gives the Ford GTs no dimensions, and their bodies' aerials stand above the roof: the road car's)
    "ford_gt_concept_gulf_02": dict(_RACE, donor="zonda_race_00", maker="Ford", name="GT LM", cd=0.36, area=1.90, length=4643, width=1953, height=1125),
    "ford_gt_lm_sp2_04": dict(_RACE, donor="zonda_race_00", maker="Ford", name="GT LM Spec II", cd=0.36, area=1.90, length=4643, width=1953, height=1125),
    "m3_gtr_alms_01": dict(_RACE, donor="corvette_cr5_00", maker="BMW", name="M3 GTR", cd=0.36, area=2.00),
    # DTM and ITC, on GT3's touring cars: the CLK DTM car, and for the four-wheel-drive Alfa the Calibra ITC car. (GT3 has
    # the Calibra.)
    "_190e_evo2_dtm_92": dict(_RACE, donor="clk_race_00", maker="Mercedes-Benz", name="190 E 2.5-16 Evolution II DTM", cd=0.36, area=1.95),
    "_155_v6ti_dtm_93": dict(_RACE, donor="opel_calibra_race_95", maker="Alfa Romeo", name="155 2.5 V6 TI", cd=0.36, area=1.95),
    "tt_dtm_02": dict(_RACE, donor="clk_race_00", maker="Audi", name="Abt Audi TT-R", cd=0.36, area=1.90),
    "a4_dtm_04": dict(_RACE, donor="clk_race_00", maker="Audi", name="A4 DTM", cd=0.36, area=1.95),
    "corvette_z06_race_63": dict(_RACE, donor="camaro_race_00", maker="Chevrolet", name="Corvette Z06 (C2) Race Car", cd=0.40, area=1.80),
    # Group B: on GT3's rally cars, the Delta Integrale's (4WD) and the Stratos's (MR, FR).
    "delta_s4_wrc_85": dict(_RACE, donor="delta_hf_integrale_wrc_00", maker="Lancia", name="Delta S4 Rally Car", cd=0.40, area=1.85),
    "_205_t16_wrc_ev2_86": dict(_RACE, donor="delta_hf_integrale_wrc_00", maker="Peugeot", name="205 Turbo 16 Evolution 2 Rally Car", cd=0.40, area=1.85),
    "_205_t16_rally_85": dict(_RACE, donor="delta_hf_integrale_wrc_00", maker="Peugeot", name="205 Turbo 16 Rally Car", cd=0.40, area=1.85),
    "rs200_rally_85": dict(_RACE, donor="delta_hf_integrale_wrc_00", maker="Ford", name="RS200 Rally Car", cd=0.40, area=1.85, length=4000, width=1764, height=1321),
    "starion_4wd_gpb_84": dict(_RACE, donor="delta_hf_integrale_wrc_00", maker="Mitsubishi", name="Starion 4WD Rally Car", cd=0.40, area=1.95),
    "_5_maxi_turbo_rally_85": dict(_RACE, donor="stratos_wrc_00", maker="Renault", name="5 Maxi Turbo Rally Car", cd=0.42, area=1.85),
    "_240rs_gpb_rally_85": dict(_RACE, donor="stratos_wrc_00", maker="Nissan", name="240RS Rally Car", cd=0.40, area=1.90),
})

# Later JGTC (GT500, GT300) and Super Taikyu cars, on GT3's JGTC cars: the Supras on the Castrol Supra, the GT-Rs and the Z on
# the Calsonic Skyline, the NSXs on the Castrol NSX, GT300's front-engined cars on the RAZO Silvia and the Garaiya on the
# Apex MR-S; the four-wheel-drive Falken GT-R (a Nurburgring 24 hours car) on the Impreza LM race car. (GT3 has the FTO and
# Impreza super touring cars, and the Apex MR-S.)
CARS.update({
    "xanavi_nismo_gtr_03": dict(_RACE, donor="calsonic_gtr_00", maker="Nissan", name="XANAVI NISMO GT-R (JGTC)", cd=0.38, area=1.90),
    "motul_pitwork_z_04": dict(_RACE, donor="calsonic_gtr_00", maker="Nissan", name="MOTUL PITWORK Z (JGTC)", cd=0.38, area=1.90),
    "takata_dome_nsx_03": dict(_RACE, donor="castrol_nsx_00", maker="Honda", name="TAKATA DOME NSX (JGTC)", cd=0.38, area=1.85),
    "mobil_nsx_01": dict(_RACE, donor="castrol_nsx_00", maker="Honda", name="Mobil 1 NSX (JGTC)", cd=0.38, area=1.85),
    "woodone_supra_03": dict(_RACE, donor="castrol_supra_00", maker="Toyota", name="WOODONE TOM'S SUPRA (JGTC)", cd=0.38, area=1.90),
    "au_supra_01": dict(_RACE, donor="castrol_supra_00", maker="Toyota", name="au CERUMO Supra (JGTC)", cd=0.38, area=1.90),
    "falken_gtr_nur_04": dict(_RACE, donor="impreza_lm_race_00", maker="Nissan", name="FALKEN GT-R Race Car", cd=0.36, area=2.00),
    "amemiya_aspara_rx7_04": dict(_RACE, donor="razo_silvia_01", maker="Mazda", name="AMEMIYA ASPARADRINK RX-7 (JGTC)", cd=0.38, area=1.80),
    "arta_garaiya_03": dict(_RACE, donor="mrs_autobacs_00", maker="ASL", name="ARTA Garaiya (JGTC)", cd=0.38, area=1.75),
    "wedssport_celica_03": dict(_RACE, donor="razo_silvia_01", maker="Toyota", name="WEDSSPORT CELICA (JGTC)", cd=0.38, area=1.85),
    "cusco_impreza_03": dict(_RACE, donor="razo_silvia_01", maker="Subaru", name="CUSCO SUBARU ADVAN IMPREZA (JGTC)", cd=0.38, area=1.90),
    # the European touring car championship's 320i, on the CLK DTM car
    "_320i_etcc_03": dict(_RACE, donor="clk_race_00", maker="BMW", name="320i Touring Car", cd=0.36, area=2.00),
})

# Road cars of makers (and a few cars) GT3 lacks, each on the GT3 road car nearest it in layout and size: rear-engined ones
# on the 911 GT3, the classic front-engined ones on the Tuscan, the mid-engined supercars on the XJ220, Esprit and Zonda.
_ROAD = dict(paint=0, ref={})
CARS.update({
    "lexus_sc430_us_01": dict(_ROAD, donor="cl600_00", maker="Lexus", name="SC430", cd=0.32, area=2.10),
    "alpine_a110_16s_73": dict(_ROAD, donor="_996_gt3", maker="Alpine", name="A110 1600S", cd=0.36, area=1.55),
    "e_type_coupe_61": dict(_ROAD, donor="tuscan_speed6_00", maker="Jaguar", name="E-Type Coupe", cd=0.40, area=1.75),
    "_300sl_coupe_54": dict(_ROAD, donor="tuscan_speed6_00", maker="Mercedes-Benz", name="300 SL Coupe", cd=0.38, area=1.80),
    "ctr_87": dict(_ROAD, donor="_996_gt3", maker="RUF", name='CTR "Yellow Bird"', cd=0.39, area=1.85),
    "cizeta_v16t_94": dict(_ROAD, donor="xj220_gt_road_00", maker="Cizeta", name="V16T", cd=0.36, area=2.00),
    # (GT4 leaves the C8's drive blank and its simulation runs it as FR: the car is mid-engined. On the Esprit it spun at
    # Laguna Seca; on the Zonda it runs clean.)
    "c8_laviolette_02": dict(_ROAD, donor="zonda_c12s_00", maker="Spyker", name="C8 Laviolette", cd=0.35, area=1.90, drive="MR"),
    "saleen_s7_02": dict(_ROAD, donor="zonda_c12s_00", maker="Saleen", name="S7", cd=0.33, area=1.95),
    "caterham_7_fb_02": dict(_ROAD, donor="s2000_99", maker="Caterham", name="Seven Fire Blade", cd=0.60, area=1.30),
    "_240_glt_estate_88": dict(_ROAD, donor="_328ci_00", maker="Volvo", name="240 GLT Estate", cd=0.46, area=2.10),
    "tiburon_gt_v6_01": dict(_ROAD, donor="celica_ss2_99", maker="Hyundai", name="Tiburon GT V6", cd=0.33, area=1.95),
    "monaro_cv8_04": dict(_ROAD, donor="camaro_z28_coupe_97", maker="Holden", name="Monaro CV8", cd=0.34, area=2.15),
    "_117_coupe_68": dict(_ROAD, donor="_328ci_00", maker="Isuzu", name="117 Coupe", cd=0.42, area=1.80),
    # Audi's 2003 show car (a road car, not a hill climb car: GT4 gives it no figures but its engine and gearbox, so its
    # weight is GT4's simulation's and its size its body's), on the four-wheel-drive CTR2
    "pikespeak_quattro_03": dict(_ROAD, donor="ctr2_00", maker="Audi", name="Pikes Peak quattro", cd=0.33, area=2.10, price=150000),
    "dmc12_stage2_04": dict(_ROAD, donor="_996_gt3", maker="DMC", name="DeLorean S2", cd=0.36, area=1.85),
})

# Classic sports cars (1954-82), on GT3's road cars nearest them: the light front-engined ones on the MX-5 (Roadster RS),
# the Japanese saloons and coupes on the 328ci, the 2000GT on the Tuscan, the American V8s on the Mustang Cobra R (as the
# muscle cars), the mid-engined ones on the MR2 and the Elise, the quattro on the S4. (GT3 has the Shelby Cobra 427, so
# GT4's AC 427 is left out.)
CARS.update({
    "_2000_gt_67": dict(_ROAD, donor="tuscan_speed6_00", maker="Toyota", name="2000GT", cd=0.38, area=1.65),
    "kpgc10_skyline_gtr_70": dict(_ROAD, donor="_328ci_00", maker="Nissan", name="Skyline Hard Top 2000GT-R (KPGC10)", cd=0.45, area=1.85),
    "kpgc110_skyline_gtr_73": dict(_ROAD, donor="_328ci_00", maker="Nissan", name="Skyline 2000GT-R (KPGC110)", cd=0.45, area=1.90),
    "s800_66": dict(_ROAD, donor="roadster_rs_00", maker="Honda", name="S800", cd=0.45, area=1.45),
    "bellett_1600_gtr_69": dict(_ROAD, donor="_328ci_00", maker="Isuzu", name="Bellett 1600 GT-R", cd=0.45, area=1.75),
    "stratos_73": dict(_ROAD, donor="mr2_gts_98", maker="Lancia", name="Stratos", cd=0.40, area=1.70),
    "quattro_82": dict(_ROAD, donor="s4_00", maker="Audi", name="quattro", cd=0.43, area=1.90),
    "elan_s1_62": dict(_ROAD, donor="roadster_rs_00", maker="Lotus", name="Elan S1", cd=0.42, area=1.45),
    "europa_special_71": dict(_ROAD, donor="elise_190_00", maker="Lotus", name="Europa Special", cd=0.33, area=1.55),
    "spider_duetto_66": dict(_ROAD, donor="roadster_rs_00", maker="Alfa Romeo", name="Spider 1600 Duetto", cd=0.42, area=1.70),
    "corvette_convertible_54": dict(_ROAD, donor="mustang_svt_cobrar_00", maker="Chevrolet", name="Corvette Convertible (C1)", cd=0.48, area=1.85),
    "corvette_l46_350_69": dict(_ROAD, donor="mustang_svt_cobrar_00", grip=94, maker="Chevrolet", name="Corvette Stingray L46 350 (C3)", cd=0.42, area=1.85),
    "camaro_ss_69": dict(_ROAD, donor="mustang_svt_cobrar_00", grip=94, maker="Chevrolet", name="Camaro SS '69", cd=0.45, area=2.00),
})

# Road cars of 1987-2005 GT3 never had, on the GT3 car nearest each; the Cadillac Cien and Audi's Le Mans quattro are show
# cars (GT4 gives the Cien no figures but its engine: weight from GT4's simulation, size its body's), and the Buick
# Special a 556 HP hot rod.
CARS.update({
    "ford_gt_05": dict(_ROAD, donor="zonda_c12s_00", maker="Ford", name="GT", cd=0.35, area=1.90),
    "slr_mclaren_03": dict(_ROAD, donor="vanquish_00", maker="Mercedes-Benz", name="SLR McLaren", cd=0.37, area=2.00),
    "viper_srt10_03": dict(_ROAD, donor="viper_gts_00", maker="Dodge", name="VIPER SRT10", cd=0.45, area=1.95),
    # (GT4 leaves the 350Z's drive blank)
    "_350z_03": dict(_ROAD, donor="z_s_2seat_tt_98", maker="Nissan", name="350Z", cd=0.30, area=2.00, drive="FR"),
    # (on the 300ZX the Z-tune spun at Laguna Seca; on the Supra RZ it runs clean)
    "nismo_fairlady_z_ztune_03": dict(_ROAD, donor="supra_rz_97", maker="NISMO", name="Fairlady Z Z-tune", cd=0.30, area=2.00),
    "lancer_evo8_mr_gsr_04": dict(_ROAD, donor="lancer_evo7_gsr_01", maker="Mitsubishi", name="Lancer Evolution VIII MR GSR", cd=0.34, area=2.05),
    "m3_04": dict(_ROAD, donor="_328ci_00", maker="BMW", name="M3", cd=0.33, area=2.05),
    "m5_05": dict(_ROAD, donor="cl600_00", maker="BMW", name="M5", cd=0.31, area=2.25),
    "rs6_02": dict(_ROAD, donor="s4_00", maker="Audi", name="RS 6", cd=0.32, area=2.25),
    "lemans_quattro_03": dict(_ROAD, donor="ctr2_00", maker="Audi", name="Le Mans quattro", cd=0.33, area=1.95, price=200000),
    "mustang_gt_05": dict(_ROAD, donor="mustang_svt_cobrar_00", maker="Ford", name="Mustang GT", cd=0.38, area=2.20),
    "corvette_zr1_90": dict(_ROAD, donor="corvette_z06_00", maker="Chevrolet", name="Corvette ZR-1 (C4)", cd=0.33, area=1.85),
    # (GT4 runs the Carbon R, an R34 GT-R, as FR: 512 HP on the rear wheels spun at Laguna Seca on every donor tried. The
    # car is four-wheel drive, as the Mine's R34 its donor.)
    "amuse_carbonr_04": dict(_ROAD, donor="mines_r34_00", maker="Amuse", name="CarbonR (R34)", cd=0.36, area=2.00, drive="AWD"),
    "cien_dmv_02": dict(_ROAD, donor="xj220_gt_road_00", maker="Cadillac", name="CIEN", cd=0.33, area=1.95, price=300000),
    "buick_gnx_87": dict(_ROAD, donor="camaro_z28_coupe_97", maker="Buick", name="GNX", cd=0.42, area=2.10),
    "buick_special_62": dict(_ROAD, donor="mustang_svt_cobrar_00", maker="Buick", name="Special", cd=0.45, area=2.05),
})

# Race cars: the NSX-R and 350Z Le Mans concepts on GT3's GT500 NSX and Skyline, the Amuse S2000 GT1 on the Spoon S2000
# race car, the S800 race car on it too.
CARS.update({
    "nsx_r_proto_lm_01": dict(_RACE, donor="castrol_nsx_00", maker="Honda", name="NSX-R Prototype LM Race Car", cd=0.38, area=1.85),
    "_350z_lm_us_02": dict(_RACE, donor="calsonic_gtr_00", maker="Nissan", name="350Z Concept LM Race Car", cd=0.38, area=1.95),
    "amuse_s2000_gt1_04": dict(_RACE, donor="spoon_s2000_race_00", maker="Amuse", name="S2000 GT1", cd=0.38, area=1.80),
    "s800_rsc_68": dict(_RACE, donor="spoon_s2000_race_00", maker="Honda", name="S800 RSC Race Car", cd=0.42, area=1.40),
})

# GT4 makers no GT3 disc dealer sells: a dealer each on the US page (docs/MODDING.md "Dealers and makers").
MAKERS = {  # maker -> (region, the region page's text)
    "Plymouth": ("us", "Plymouth was Chrysler's low-priced brand, and in the muscle car years its loudest: the Road Runner, the 'Cuda and the winged Superbird built for NASCAR's superspeedways."),
    "Pontiac": ("us", "Pontiac put a big V8 in its mid-size Tempest in 1964, called it the GTO and started the muscle car era."),
    "BMW": ("gr", "BMW won Le Mans outright once, in 1999, with the open V12 LMR built with Williams."),
    "Bentley": ("uk", "Bentley won Le Mans five times between 1924 and 1930, and came back in 2003 to win it again with the Speed 8."),
    "Chaparral": ("us", "Jim Hall's Chaparral cars from Midland, Texas, brought the high wing, the automatic gearbox and the fan car to sports car racing."),
    "ASL": ("jp", "ASL is Autobacs Sports car Laboratory, the car parts chain's own maker: its Garaiya raced in JGTC's GT300 class."),
    "Lexus": ("jp", "Lexus is Toyota's luxury brand, launched in 1989; the SC430 is its folding hard top coupe."),
    "Alpine": ("fr", "Jean Redele's Alpine built light rear-engined Renault-powered cars at Dieppe, and the A110 won the first World Rally Championship in 1973."),
    "Cizeta": ("it", "Claudio Zampolli's Cizeta built the V16T, a supercar with a transverse sixteen-cylinder engine, at Modena from 1991."),
    "Spyker": ("bel", "Spyker of the Netherlands built cars and aeroplanes in the early 1900s; the name came back in 2000 with the C8."),
    "Saleen": ("us", "Steve Saleen's company in California tuned Mustangs before building America's own mid-engined supercar, the S7."),
    "Caterham": ("uk", "Caterham bought the rights to the Lotus Seven in 1973 and has built it ever since."),
    "Volvo": ("bel", "Volvo of Gothenburg built its name on safety; the 240 estate stayed in production for almost twenty years."),
    "Hyundai": ("jp", "Hyundai of Korea started building cars in 1967; the Tiburon is its sports coupe."),
    "Holden": ("aus", "Holden was General Motors' Australian maker, and its Monaro its big V8 coupe."),
    "Isuzu": ("jp", "Isuzu built trucks and a few fine cars, the Giugiaro-styled 117 Coupe the best known."),
    "Amuse": ("jp", "Amuse of Tokyo tunes Skylines and S2000s, from street cars to its own GT1 race car."),
    "Cadillac": ("us", "Cadillac, General Motors' luxury make since 1909, showed the mid-engined V12 Cien for its hundredth year."),
    "Buick": ("us", "Buick, General Motors' oldest make, ended the 1980s turbo era with the black Grand National GNX."),
    "DMC": ("us", "John DeLorean's DMC built the stainless steel DMC-12 in Northern Ireland from 1981 to 1982; the S2 is a modern rebuild."),
    "Pescarolo": ("fr", "Henri Pescarolo won Le Mans four times as a driver, then ran his own team there with Courage chassis."),
}

FT_LB = 1.3558179483  # N m


def run(*args):
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"{' '.join(args[:3])}...: {r.stderr.strip() or r.stdout.strip()}")
    return r.stdout


def specs(gt4tool, disc, label):
    """GT4's spec sheet of a car (gt4tool cardb <car> specs) as a dict of its lines."""
    out = {}
    for line in run(gt4tool, "cardb", disc, label, "specs").splitlines():
        m = re.match(r"\s{3}(\S.*?)\s{2,}(.*)$", line)
        if m:
            out[m.group(1)] = m.group(2).strip()
    return out


def curve(gt4tool, disc, label):
    """GT4's torque curve: [(rpm, N m)], and its rev limit."""
    pts, limit = [], None
    for line in run(gt4tool, "cardb", disc, label, "curve").splitlines():
        m = re.match(r"\s+(\d+) rpm\s+([\d.]+)\s+([\d.]+)", line)
        if m:
            pts.append((int(m.group(1)), float(m.group(3)) * FT_LB))
        m = re.search(r"rev limit (\d+)", line)
        if m:
            limit = int(m.group(1))
    if len(pts) > 16:  # (GT3's curve holds at most 16 points: evenly spread ones, the peak's kept)
        peak = max(range(len(pts)), key=lambda i: pts[i][1])
        keep = {round(i * (len(pts) - 1) / 14) for i in range(15)} | {peak}
        while len(keep) > 16:
            keep.discard(min(keep - {0, len(pts) - 1, peak}, key=lambda i: abs(i - peak)))
        pts = [pts[i] for i in sorted(keep)]
    return pts, limit


def model_of(gt4tool, disc, label):
    m = re.search(r"\(car/lod/(\w+)\)", run(gt4tool, "car-lamps", disc, label))
    return m.group(1) if m else None


def lamps(gt4tool, disc, label):
    """The car's [lamps] (gt4tool car-lamps: its points are on GT3's frame already, the ground under the body at its
    ride height)."""
    out = []
    for line in run(gt4tool, "car-lamps", disc, label).splitlines():
        if line and not line.startswith(";"):
            out.append(line)
    return "\n".join(out)


def wheel_room(glb, ini_text):
    """The room over the front and rear tyres in a body's arches (mm), from its race model: the lowest point of the body
    over each tyre's tread (within 12 cm of the axle along the car) less the tyre's top, the body standing on the ground
    as built. The game draws the wheels no further up into the arches than this ([body] wheel_room_mm), where the springs
    compress further (the Motul Z's tyres came up through its arches' tops). Bodywork over the tyre (a spat) gives none."""
    import json, struct
    d = open(glb, "rb").read()
    n = struct.unpack("<I", d[12:16])[0]
    j = json.loads(d[20:20 + n])
    b = d[20 + n + 8:]
    pts = []
    for me in j["meshes"]:
        for p in me["primitives"]:
            if "environmentMap" in json.dumps(j["materials"][p["material"]].get("extras", {})):
                continue
            a = j["accessors"][p["attributes"]["POSITION"]]
            bv = j["bufferViews"][a["bufferView"]]
            off, st = bv.get("byteOffset", 0) + a.get("byteOffset", 0), bv.get("byteStride", 12)
            ia = j["accessors"][p["indices"]]
            ib = j["bufferViews"][ia["bufferView"]]
            io = ib.get("byteOffset", 0) + ia.get("byteOffset", 0)
            fmt = {5121: "B", 5123: "H", 5125: "I"}[ia["componentType"]]
            sz = struct.calcsize(fmt)
            for i in set(struct.unpack_from("<" + fmt, b, io + k * sz)[0] for k in range(ia["count"])):
                pts.append(struct.unpack_from("<3f", b, off + i * st))
    num = lambda k: float(re.search(k + r" = ([\d.]+)", ini_text)[1]) / 1000
    wb, tracks = num("wheelbase_mm"), (num("front_track_mm"), num("rear_track_mm"))
    out = []
    for axle, key in ((0, "front"), (1, "rear")):
        m = re.search(key + r" = (\d+)/(\d+)R(\d+)", ini_text)
        width, radius = int(m[1]) / 1000, (int(m[3]) * 25.4 / 2 + int(m[1]) * int(m[2]) / 100) / 1000
        z, x = (wb / 2 if axle == 0 else -wb / 2), tracks[axle] / 2  # (glTF: the nose towards +z)
        over = [p[1] for p in pts if abs(abs(p[0]) - x) < width / 2 - 0.03 and abs(p[2] - z) < 0.12 and p[1] > radius]
        room = round((min(over) - 2 * radius) * 1000) if over else 999
        # (bodywork already below the tyre's top as built is an inner liner or a spat the tyre is drawn through anyway,
        # not an arch's top: no limit)
        out.append(max(0, room - 5) if room >= 0 else 999)  # (a little in hand)
    return out


def ride_heights(gt4tool, disc):
    """Every car's stock ride height (SUSPENSION +0x04 front, +0x0A rear, mm) by its label: GT4's body frame has y = 0 at
    the body's underside at this height (GT4 Revisited's docs/formats/model.md "Frame"), GT3's at the ground."""
    out = {}
    for line in run(gt4tool, "db", disc, "SUSPENSION", "100000").splitlines():
        w = line.split()
        if len(w) > 13 and w[1].startswith("su_") and w[1].endswith("_a"):
            b = [int(x, 16) for x in w[2:14]]
            out[w[1][3:-2]] = (b[4] | b[5] << 8, b[10] | b[11] << 8)
    return out


def sim(gt4tool, disc, label):
    """The car as sold in GT4's simulation (gt4tool car): its weight and its gear ratios (a race car's gearbox has none
    stored: GT4 makes them from its top-speed slider)."""
    for line in run(gt4tool, "car", disc, label).splitlines():
        m = re.match(re.escape(label) + r"\s+(\d+) kg.*?kgfm @\s+\d+\s+(\S+)\s+\d+ gears ([\d. ]+?) x ([\d.]+)", line)
        if m:
            return int(m.group(1)), m.group(3).strip(), m.group(4), m.group(2)
    sys.exit(f"{label}: not in gt4tool car")


def model_size(glb):
    """A body's length, width and height in mm, from its glTF positions' bounds (for a car GT4 gives no dimensions)."""
    import json, struct
    with open(glb, "rb") as f:
        data = f.read()
    n = struct.unpack_from("<I", data, 12)[0]
    j = json.loads(data[20:20 + n])
    lo, hi = [1e9] * 3, [-1e9] * 3
    for mesh in j["meshes"]:
        for p in mesh["primitives"]:
            a = j["accessors"][p["attributes"]["POSITION"]]
            lo = [min(x, y) for x, y in zip(lo, a["min"])]
            hi = [max(x, y) for x, y in zip(hi, a["max"])]
    return {"length": round((hi[2] - lo[2]) * 1000), "width": round((hi[0] - lo[0]) * 1000), "height": round(hi[1] * 1000)}


def num(s):
    return float(re.search(r"[\d.]+", s.replace(",", "")).group(0))


def car_file(label, extra, sp, pts, limit, lamp_text, ride, rim, simcar, size):
    gt3 = label + "_gt4"
    year = int(re.search(r"(\d{4})", sp["Year"]).group(1))
    price_text = sp.get("List price", sp["Price"]).replace("Cr.", "")
    price = int(num(price_text)) if re.search(r"\d", price_text) else extra["price"]  # (a car the dealers sell: its price alone)
    length, width, height = (int(v) if v.strip().isdigit() else extra.get(k, size[k])
                             for v, k in zip(sp["Dimensions"].split("x"), ("length", "width", "height")))
    weight = int(num(sp["Weight"])) if re.search(r"\d", sp["Weight"]) else simcar[0]
    front_pct = int(num(sp["Weight on the front"]))
    tread_f, tread_r = (int(num(v)) for v in sp["Tread F / R"].split("/"))
    m = re.match(r"(\d+)-speed, final ([\d.]+)", sp["Gearbox"])
    final = m.group(2)
    gears = sp.get("Ratios") or simcar[1]
    engine_type = sp["Type"].split(":")[0] if sp["Type"].endswith(":-") else sp["Type"].replace(":", " ")
    drive = extra.get("drive") or (sp["Drivetrain"] if sp["Drivetrain"] not in ("--", "-") else simcar[3])  # (blank on some: the simulation's)
    drive = {"4WD": "AWD"}.get(drive, drive)
    # (GT4 leaves some race cars' power blank: the curve's peak, in HP)
    peak_hp = num(sp["Power"]) if re.search(r"\d", sp["Power"]) else max(r * nm for r, nm in pts) / 7120.9
    ref = "\n".join(f"{k} = {v}" for k, v in extra["ref"].items())
    ref = f"\n[reference]\n{ref}\n" if ref else ""
    curve_text = " ".join(f"{r}:{nm:.0f}" for r, nm in pts)
    return f"""; Made by tools/gt4_cars/make_gt4_cars.py from the player's own Gran Turismo 4 disc ({label}).
[car]
label = {gt3}
name = {extra['name']}
tag = GT4
maker = {extra['maker']}
year = {year}
price = {price}
category = {extra.get('category', 'production')}
donor = {extra['donor']}

[body]
weight_kg = {weight}
front_weight_pct = {front_pct}
length_mm = {length}
width_mm = {width}
height_mm = {height}
wheelbase_mm = {int(num(sp['Wheelbase']))}
front_track_mm = {tread_f}
rear_track_mm = {tread_r}
cd = {extra['cd']}
frontal_area_m2 = {extra['area']}
ride_height_mm = {(ride[0] + ride[1]) // 2}
scale_suspension = yes
scale_brakes = yes

[powertrain]
type = engine
curve = {curve_text}
max_rpm = {limit}
idle_rpm = 700
output_pct = {extra.get('output_pct', 100)}
layout = {engine_type}
aspiration = {sp.get('Aspiration', 'NA')}
displacement = {sp['Displacement']}

[drivetrain]
drive = {drive}
gears = {gears}
final_drive = {final}

[tires]
front = {sp['Tires, front']}
rear = {sp['Tires, rear']}
{f"grip_pct = {extra['grip']}" + chr(10) if extra.get('grip') else ''}
[model]
race = models/{gt3}.glb
menu = models/{gt3}_menu.glb
eve = models/{gt3}_lights.glb
night = models/{gt3}_lights.glb
wheel = {rim}

{lamp_text}

[dealer]
for_sale = yes
description = From Gran Turismo 4: {peak_hp:.0f} HP from a {sp['Displacement']} {engine_type.split()[0]}.
icon = images/{gt3}_icon.png

[arcade]
class = auto
{ref}"""


def main():
    if len(sys.argv) not in (6, 7):
        sys.exit(__doc__)
    gt3tool, gt4tool, gt3disc, gt4disc, mods = sys.argv[1:6]
    root = os.path.join(mods, MOD)
    for d in ("cars", "models", "makers", "wheels"):
        os.makedirs(os.path.join(root, d), exist_ok=True)
    with open(os.path.join(root, "mod.ini"), "w") as f:
        f.write(f"""[mod]
name = Gran Turismo 4 cars
version = {VERSION}
author = made on this machine from your Gran Turismo 4 disc (tools/gt4_cars/make_gt4_cars.py)
description = Cars from Gran Turismo 4 that Gran Turismo 3 lacks, read from your own GT4 disc.
priority = 5
""")
    makers_needed = set()
    rides = ride_heights(gt4tool, gt4disc)
    for label, extra in CARS.items():
        sp = specs(gt4tool, gt4disc, label)
        pts, limit = curve(gt4tool, gt4disc, label)
        model = model_of(gt4tool, gt4disc, label)
        if not model or not pts:
            sys.exit(f"{label}: no model or curve on the disc")
        gt3 = label + "_gt4"
        ride = rides.get(label)
        if not ride:
            sys.exit(f"{label}: no ride height on the disc")
        lift = (ride[0] + ride[1]) / 2
        # the races' body with the lights off, the evening's and night's with them on (lit lenses), the showroom's
        for folder, out, lights in (("lod", gt3 + ".glb", "off"), ("lod", gt3 + "_lights.glb", "on"), ("menu", gt3 + "_menu.glb", "off")):
            run(gt3tool, "gt4-car", gt3disc, gt4disc, model, os.path.join(root, "models", out), folder, str(extra["paint"]), str(lift),
                lights)
        # its own rims (a mod wheel only it wears)
        rim = "gt4_" + model  # (a wheel's label is at most 32 characters: the disc's model name, not the car's label)
        for folder, out in (("lod", rim + ".glb"), ("menu", rim + "_menu.glb")):
            run(gt3tool, "gt4-wheel", gt3disc, gt4disc, model, os.path.join(root, "models", out), sp["Tires, front"], folder)
        with open(os.path.join(root, "wheels", rim + ".ini"), "w") as f:
            f.write(f"[wheel]\nlabel = {rim}\nfor_sale = no\nrace = models/{rim}.glb\nmenu = models/{rim}_menu.glb\n")
        text = car_file(label, extra, sp, pts, limit, lamps(gt4tool, gt4disc, label), ride, rim, sim(gt4tool, gt4disc, label),
                        model_size(os.path.join(root, "models", gt3 + "_menu.glb")))
        room = wheel_room(os.path.join(root, "models", gt3 + ".glb"), text)
        if min(room) < 100:  # (roomy arches need no limit)
            text = text.replace("scale_brakes = yes\n", f"scale_brakes = yes\nwheel_room_mm = {min(room[0], 400)} {min(room[1], 400)}\n", 1)
        with open(os.path.join(root, "cars", gt3 + ".ini"), "w") as f:
            f.write(text)
        if extra["maker"] in MAKERS:
            makers_needed.add(extra["maker"])
        print(f"{gt3}: {sp['Power']}, {sp['Weight']}, model {model}, {model_size(os.path.join(root, 'models', gt3 + '_menu.glb'))}")
    for maker in sorted(makers_needed):
        with open(os.path.join(root, "makers", maker.lower() + ".ini"), "w") as f:
            region, text = MAKERS[maker]
            f.write(f"[maker]\nname = {maker}\nregion = {region}\ndescription = {text}\n")
    print(f"wrote {root}")
    if len(sys.argv) == 7:  # the car lists' pictures, rendered by the game (car_icons.py)
        subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "car_icons.py"), sys.argv[6],
                        gt3disc, mods], check=True)


if __name__ == "__main__":
    main()
