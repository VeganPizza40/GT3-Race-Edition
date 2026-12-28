# GT3: Race Edition

**Gran Turismo 3, rebuilt as a racing sim.** Up to 32 cars, AI that laps about 9% quicker than the original, tire strategy,
multiclass racing and full day and night cycles, using the cars and tracks from your own copy of the game.

![GT500 cars nose to tail at Suzuka at dawn](pictures/suzuka-dawn.jpg)

[Download](../../releases/latest) · [Installing](#installing) · [Questions](#questions) · [Credits](#credits)

**You need your own disc image of Gran Turismo 3.** Nothing from the game is included. *Gran Turismo 4* is optional and
adds more cars and tracks.

This is a fan project. It is not affiliated with, or endorsed by, Sony Interactive Entertainment or Polyphony Digital.

## What is it?

GT3: Race Edition takes Gran Turismo 3's driving physics and builds a racing sim around them: full grids, race weekends,
rivals that fight for position, and races you can win or lose on strategy. Pick any car and any track, set the race up how
you want it, and go racing.

It's built on [GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited), an open-source remake of the GT3 engine.

## Rebuilt AI: 9% faster and far more alive

The AI drivers are new, not a tuned version of the old ones.

- **They practice.** While the race loads, each car drives laps of the track to learn how fast it can take every corner and
  which kerbs cost it time.
- **They race.** They overtake, defend, and let faster cars through when they're being lapped.
- **They're cleaner.** Cars hit each other only 25% as often as with the original AI.
- **They don't all drive the same.** There are four levels, from Easy to Professional. On the lower ones they make small
  mistakes, such as braking early or running wide.

| Same car, same track | New AI's lap time |
|---|---|
| Average | **9% quicker** |
| Smallest gain | 3% quicker |
| Biggest gain | 16% quicker |

*Dirt and snow tracks still use GT3's AI.*

## Tire wear and strategy

Tires lose grip as they wear, so when to stop and what to fit can decide the race.

| Wear model | What it does |
|---|---|
| **Realistic** | Real distances: softs last about 50 km, mediums 90 km and hards 140 km |
| **Proportionate** | Wear is scaled to your race, so tire strategy matters in a short one too (up to 30 laps) |
| **GT3 original** | The wear rates from the original game |

- Choose your starting tires and what to fit at each stop, or follow a neutral, aggressive or conservative strategy worked
  out for you.
- Your rivals plan their own races, some aggressive and some conservative, so strategies differ across the field.
- Some tracks are harder on tires than others.

**Controlled tires** take the choice away for a more even race. Every car runs the same standard tires, road or racing to
suit the car, so nobody wins by picking a better set. Their grip sits between softs and mediums, and they last longer than
hards: about 175 km on Realistic, or the whole race on Proportionate.

## Multiclass racing

![Le Mans prototypes and GT2 / GTS cars fighting for the same corner at Twin Ring Motegi](pictures/motegi-multiclass.jpg)

Race up to four classes at once, such as Le Mans prototypes, GT500, GT2 / GTS and GT300.

- Each class has its own qualifying order, positions and results, and you race for the class win.
- Faster classes start in front, so expect traffic when the leaders come round to lap you.
- An optional balance of performance keeps the cars in a class close, with small changes to weight and power.

## Day and night

![Le Mans cars at night, seen from the trackside](pictures/sarthe-night.jpg)

- Start at any time of day, or let the clock run and race from daylight into the night.
- You choose how fast time passes, so even a short race can go through a sunset.
- Headlights light the road, and the floodlights at Circuit de la Sarthe and Twin Ring Motegi come on after dark.

Most tracks have the full cycle. Some, such as Hong Kong and Seattle, keep their original lighting.

## Gran Turismo 4 cars and tracks

![An Alfa Romeo 155 DTM car at Infineon](pictures/infineon-alfa.jpg)

Add your own Gran Turismo 4 disc image and the game brings in **59 more track layouts and 96 more cars**, ready to race
alongside everything from GT3.

- **Famous circuits:** the Nürburgring Nordschleife, Circuit de la Sarthe, Suzuka, Fuji Speedway, Twin Ring Motegi, Infineon
  and Tsukuba
- **City streets:** New York, Hong Kong, Seoul, Paris and the Côte d'Azur
- **Dirt and snow:** Grand Canyon, Cathedral Rocks, Ice Arena and Chamonix
- **Race cars:** Le Mans winners such as the Audi R8 and Sauber Mercedes C9, Japanese GT cars, DTM cars, Group B rally cars and
  the Formula Gran Turismo
- **Road cars:** from the Dodge Charger and Jaguar E-Type to the McLaren SLR and Ford GT, many in several of their GT4 colors

They work like the rest of the game: the GT4 cars are sorted into the same classes, and the new AI races on every GT4 tarmac
track. GT4 is optional, and the game works fully without it.

## Room for modded tracks

![Touring cars at a modded Adelaide street circuit, seen from the trackside](pictures/adelaide-touring.jpg)

The game can load tracks that were never in Gran Turismo. The picture shows touring cars on a test version of the Adelaide
street circuit. **It's here to show what's possible: the track isn't included and isn't being released.**

The rebuilt AI makes new tracks far easier to race on:

- **The original AI** follows a line and speeds stored in the track, so a new track needs them tuned by hand, corner by corner.
- **The rebuilt AI** only needs a basic line to start from. It finds the edges of the road, works out its own racing line, then
  practices to learn how fast each car can go.

At Adelaide, the same touring car lapped 14% quicker with the rebuilt AI. The original hit the walls about three times a lap;
the rebuilt one didn't touch them.

If you'd like to make one, see [Modding](docs/MODDING.md). Only share tracks you have permission to share.

*Adelaide test track converted from the GTR2 version by RacerM and KHAN1670, originally by Redcart and Flaux.*

## Also included

- **Race weekends:** practice, qualifying and the race
- **Championships:** put together your own, with points and standings
- **Track days:** an open track and open pits, where you can change car, tires and traffic as you go
- **Time trials:** race against your own best lap
- **Split screen:** two players, with AI cars
- **Camera editor:** build your own views, even in the middle of a race
- **Replays, a car database, a music jukebox and mods**

Online racing isn't ready yet. The menu shows it as coming soon.

## Pictures

| | |
|---|---|
| ![A full field at Laguna Seca from the trackside](pictures/laguna-trackside.jpg) | ![Road cars crossing the harbor bridge at Hong Kong at night](pictures/hongkong-road.jpg) |
| ![Rally cars on snow at Ice Arena](pictures/ice-rally.jpg) | ![A pack of road cars at Tokyo R246](pictures/r246-road.jpg) |

Most of the pictures on this page use cars or tracks from Gran Turismo 4.

## What you need

- A Mac with an Apple chip (M1 or later) and macOS 12 or later
- A disc image (`.iso` or `.chd`) of your own copy of Gran Turismo 3 A-Spec
- Optional: a disc image of your own copy of Gran Turismo 4, and about 1.5 GB of free space for its cars and tracks

The game was made and tested with the US versions of both games. European and Japanese discs may work, but haven't been
tested.

## Installing

1. Download the Mac zip from the [latest release](../../releases/latest) and open it.
2. Drag **GT3 Race Edition** into your Applications folder and open it.
3. The first time, macOS says it can't check the app, because the app isn't registered with Apple. Choose **Done**, not
   Move to Trash.
4. Open **System Settings > Privacy & Security**, scroll down, and choose **Open Anyway** next to GT3 Race Edition. You
   only have to do this once.
5. Press **Choose disc image** and pick your Gran Turismo 3 image.

The game then asks once if you have Gran Turismo 4. You can add it there, or later in **Settings > Disc & saves**. Leave the
disc images where they are, because the game reads them every time it runs.

## Questions

**Can I get the disc images here?** No. You need to make them from your own discs. Please don't ask for them or link to
them here.

**Do I need a PS2 BIOS?** No. This isn't an emulator.

**Does it work without Gran Turismo 4?** Yes. You just won't see the GT4 cars and tracks.

**Is there a Windows version?** Not yet.

**Does it work on Intel Macs?** No, only on Macs with an Apple chip.

**Which controllers work?** Most controllers and many wheels work when you plug them in, and so does the keyboard. You can
change everything in **Settings > Controls**.

**Where are my saves?** In `~/Library/Application Support/GT3RaceEdition`.

**I found a problem. Where do I report it?** Open an [issue](../../issues) here and say which car and track you were using.
Please don't report it to GT3 Revisited, which is a separate project.

## Building it yourself

You need CMake 3.21 or later and a C++20 compiler, such as the one in Xcode's Command Line Tools. SDL is downloaded and
built if you don't have it.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```
```bash
cmake --build build -j
```

This makes `build/gt3r.app`. For adding your own cars and tracks, see [Modding](docs/MODDING.md).

## Credits

- **[GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited)**, by Matthew Pulsipher and contributors: the engine
  this game is built on.
- **[GT4 Revisited](https://github.com/matt-pulsipher/GT4-revisited)**, by Matthew Pulsipher and contributors: the code that
  reads Gran Turismo 4 discs.
- Everything else it uses is listed in [third-party notices](THIRD-PARTY-NOTICES.md) and on [GT3 Revisited's own
  page](docs/GT3_REVISITED.md#third-party-components).

The code is under the [MIT License](LICENSE). That covers the code only, not anything on the game discs.

Gran Turismo is a trademark of Sony Interactive Entertainment. Car, track and brand names belong to their owners.
