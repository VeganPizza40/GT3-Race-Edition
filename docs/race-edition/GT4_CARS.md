# Race Edition: Gran Turismo 4's cars

GT4 cars that GT3 lacks, added as an ordinary car mod (`mods/gt4_cars`) made on the player's machine from their own
GT4 disc. Nothing of GT4 is kept with the game: the converter reads the disc each time.

```bash
python3 tools/gt4_cars/make_gt4_cars.py <gt3tool> <gt4tool> <GT3 disc> <GT4 disc> <mods folder>
```

`gt4tool` is GT4 Revisited's tool, `gt3tool` this repository's.

## What comes from where

| Part | From |
|---|---|
| Name, year, price, dimensions, weight and balance, tracks, tyre sizes | GT4's spec sheet (`gt4tool cardb <car> specs`) |
| Torque curve, rev limit | GT4's curve (`gt4tool cardb <car> curve`), ft.lb to N m |
| Gearbox and final drive | GT4's spec sheet |
| Stock ride height | GT4's `SUSPENSION` row (`su_<car>_a` +0x04 front, +0x0A rear) |
| Lamp glows | `gt4tool car-lamps` (its points already stand on GT3's ground) |
| Body: race model (driver in, lights off), evening and night model (lights on) and showroom model | `gt3tool gt4-car`: the car's CAR4 file through GT4 Revisited's car model code (`src/gt4r/formats/model/car_model.*`) |
| Rims | `gt3tool gt4-wheel`: the car file's own wheel set, as a mod wheel only that car wears (`gt4_<disc model>`: a wheel's label is at most 32 characters) |
| Suspension geometry, steering, compounds, brakes, aids, sound | The GT3 donor (docs/MODDING.md "Adding cars") |
| Drag (cd, frontal area), paint, road-test figures | `CARS` in the converter |

Two things differ between GT4's car files and GT3's:

- **The body's height.** GT4's y = 0 is the body's underside at its ride height (GT4 Revisited: docs/formats/model.md
  "Frame"); GT3's is the ground. `gt4-car` lifts the body by the stock ride height.
- **The brake discs and calipers.** GT4 draws them in each wheel's frame, so in a still body they sit together under
  its middle; `gt4-car` leaves them out (GT3 draws the wheels).

- **The lamps.** GT4 draws a lamp's lens in a switch of its draw program: callback 7 the lamp level (case 1: the lit
  head and marker lenses), callback 0 the brake (case 1: the lit brake lens, case 0 the unlit one; GT4 Revisited:
  docs/formats/model.md "Callbacks"). GT3's mod bodies have no switches, so `gt4-car` builds the body with the brake's
  cases compared: the lights' case it chooses (`off` for `race` and the showroom, `on` for `eve` and `night`, whose lit
  lenses become self-lit "lamp" materials), and both brake cases kept, the lit lens marked `brakeon` (drawn only in
  GT3's brake-lamp body: while braking, and as a tail lamp after sunset) and the unlit one `brakeoff` (only outside it). The lights-on model keeps only the lit lens, self-lit, as the tail
  lamp (GT4 lights a tail lamp by its glow alone; GT3's evening and night models have lit lenses), brighter while braking.
- **See-through texels.** GT4 draws some shapes without a blend state whose textures have empty texels (an emblem's
  surround, a trim's middle); GT3 drew those texels black, so `gt4-car` cuts them out. A solid shape's partial alpha is
  otherwise its reflection's (body panels, grilles: blending them made the Chevelle see-through and the GTO's grille
  clear), so only a small shape lying over a lamp's lens whose texture has no whole texel (a gloss over a tail lamp) is
  blended. Only evenly see-through blended shapes are windows ("glass": GT3 adds a reflection over a window's whole
  shape, which showed as squares over GT4's decals).

GT4's wheel set needs no turning: its outer face is at x = 0 facing +x, as GT3's rims are. `gt4-wheel` scales it to
GT3's rim unit: the tyre's radius less three quarters of its sidewall.

Each car has one paint: GT4 paints a car by patching its textures, where GT3's mod cars tint their paint materials.

## The cars (2026-12-15)

The four classic muscle cars, all **Road A, American Muscle**:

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
