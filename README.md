# GT3: Race Edition

**Gran Turismo 3, rebuilt as a racing sim.** Up to 32 cars, AI that laps about 9% quicker than the original, tire strategy,
multiclass racing and full day and night cycles, using the cars and tracks from your own copy of the game.

[![GT500 cars nose to tail at Suzuka at dawn](pictures/suzuka-dawn.jpg)](https://www.youtube.com/watch?v=oaFy0bL_s1o)

**[▶ Watch the 1.2 trailer: The Mod Update](https://www.youtube.com/watch?v=oaFy0bL_s1o)** · [First trailer](https://www.youtube.com/watch?v=K5gNczLp86k)

[Download](../../releases) · [Installing](#installing) · [Questions](#questions) · [Credits](#credits)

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

Add your own Gran Turismo 4 disc image for **58 more track layouts and 96 more cars**, in the same classes and with the same
new AI on tarmac. It only adds what GT3 doesn't have, so there are no duplicate tracks. GT4 is optional, and the game works
fully without it.

- **Tracks:** the Nürburgring Nordschleife, Circuit de la Sarthe, Suzuka, Fuji, New York, Hong Kong, Grand Canyon and more
- **Cars:** Le Mans winners such as the Audi R8, DTM and Japanese GT cars, Group B rally cars, the Formula Gran Turismo, and
  road cars from the Dodge Charger to the McLaren SLR

## Mods, and the Mod Shop

![Modern GT3 cars from mods racing at Twin Ring Motegi](pictures/mods-gt3.jpg)

Race cars and tracks made by other players. The **Mod Shop** in the main menu lists them, shows what each one is, and
installs, updates or removes it without leaving the game.

- The list and the downloads come live from [gtmods.site](https://gtmods.site), the home of sxdot's
  [GT Mod Manager](https://github.com/sxdot/GT-Mod-Manager), with sxdot's OK. Mods made for GT3 Revisited work, and so do
  many made for GT4 Revisited.
- Every mod gets its own class and its own place in the car lists, so you can race a whole pack against itself.
- **Choose opponents** fills the grid for you. Tick the classes and mods you want to race and it mixes them.
- The AI practices on modded tracks too, and keeps to the racing line their maker drew.

Mods are made by players, and we don't host or test them. If one doesn't work, you can remove it in **Mod Shop > Installed**.

![Touring cars at a modded Adelaide street circuit, seen from the trackside](pictures/adelaide-touring.jpg)

*Adelaide test track converted from the GTR2 version by RacerM and KHAN1670, originally by Redcart and Flaux. It isn't
included or being released.*

If you'd like to make a car or track, see [Modding](docs/MODDING.md). Only share work you have permission to share.

## Also included

- **Race weekends:** practice, qualifying and the race
- **Championships:** put together your own, with points and standings for the whole field
- **Track days:** an open track and open pits, where you can change car, tires and traffic as you go
- **Time trials:** race against your own best lap
- **Split screen:** two players, with AI cars
- **Camera editor:** build your own views, even in the middle of a race
- **Car search:** type part of a name, a maker, a class or a mod to find a car
- **Replays, a car database and a music jukebox**

Online racing isn't ready yet. The menu shows it as coming soon.

## Pictures

| | |
|---|---|
| ![A full field at Laguna Seca from the trackside](pictures/laguna-trackside.jpg) | ![Road cars crossing the harbor bridge at Hong Kong at night](pictures/hongkong-road.jpg) |
| ![Rally cars on snow at Ice Arena](pictures/ice-rally.jpg) | ![A pack of road cars at Tokyo R246](pictures/r246-road.jpg) |

## What you need

- One of these:
  - **Windows:** a 64-bit PC with Windows 10 or 11 and a graphics card that supports Vulkan (most from the last ten years do)
  - **Mac:** an Apple chip (M1 or later) and macOS 12 or later
- A disc image (`.iso` or `.chd`) of your own copy of Gran Turismo 3 A-Spec
- Optional: a disc image of your own copy of Gran Turismo 4, and about 1.5 GB of free space for its cars and tracks

The game was made and tested with the US versions of both games. European and Japanese discs may work, but haven't been
tested.

## Installing

Download the zip for your computer from the [releases page](../../releases).

**Windows**

1. Unzip it into a folder of its own.
2. Open **GT3 Race Edition**. If Windows says it protected your PC, choose **More info**, then **Run anyway**. That's because
   the app isn't signed.

**Mac**

1. Open the zip, drag **GT3 Race Edition** into your Applications folder and open it.
2. The first time, macOS says it can't check the app, because the app isn't registered with Apple. Choose **Done**, not
   Move to Trash.
3. Open **System Settings > Privacy & Security**, scroll down, and choose **Open Anyway** next to GT3 Race Edition. You
   only have to do this once.

**Then, on either one**

Press **Choose disc image** and pick your Gran Turismo 3 image.

The game then asks once if you have Gran Turismo 4. You can add it there, or later in **Settings > Disc & saves**. Leave the
disc images where they are, because the game reads them every time it runs.

## Questions

**Can I get the disc images here?** No. You need to make them from your own discs. Please don't ask for them or link to
them here.

**Do I need a PS2 BIOS?** No. This isn't an emulator.

**Does it work without Gran Turismo 4?** Yes. You just won't see the GT4 cars and tracks.

**Which computers does it run on?** 64-bit Windows PCs and Macs with an Apple chip. It doesn't run on Intel Macs.

**Which controllers work?** Most controllers and many wheels work when you plug them in, and so does the keyboard. You can
change everything in **Settings > Controls**.

**How do I update?** Download the new version and replace the old app with it. Your saves, settings and mods stay. From
version 1.2, the game tells you when there's a new one.

**Does the game go online?** Only for two things. It asks GitHub for the newest version when it starts, which you can turn
off in **Settings**, under **Updates**. The Mod Shop reads gtmods.site when you open it.

**A mod doesn't work, or the game won't start with it.** Remove it in **Mod Shop > Installed**. If the game crashed while
starting, it offers to start with mods off.

**Where are my saves?** On Windows, in `%APPDATA%\GT3RaceEdition`. On a Mac, in `~/Library/Application Support/GT3RaceEdition`.

**I found a problem. Where do I report it?** Open an [issue](../../issues) here and say which car and track you were using.
Please don't report it to GT3 Revisited, which is a separate project.

## Building it yourself

You need CMake 3.21 or later and a C++20 compiler, such as Visual Studio 2022 on Windows or Xcode's Command
Line Tools on a Mac. SDL is downloaded and built if you don't have it.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```
```bash
cmake --build build -j
```

On a Mac this makes `build/gt3r.app`. On Windows, add `--config Release` to the second command.

For adding your own cars and tracks, see [Modding](docs/MODDING.md).

## Credits

- **[GT3 Revisited](https://github.com/matt-pulsipher/GT3-revisited)**, by Matthew Pulsipher and contributors: the engine
  this game is built on.
- **[GT4 Revisited](https://github.com/matt-pulsipher/GT4-revisited)**, by Matthew Pulsipher and contributors: the code that
  reads Gran Turismo 4 discs.
- **[GT Mod Manager](https://github.com/sxdot/GT-Mod-Manager)**, by sxdot: the site the Mod Shop gets its mods from.
- **mercurious**: the package for ROCKNIX handhelds.
- Everything else it uses is listed in [third-party notices](THIRD-PARTY-NOTICES.md) and on [GT3 Revisited's own
  page](docs/GT3_REVISITED.md#third-party-components).

The code is under the [MIT License](LICENSE). That covers the code only, not anything on the game discs.

Gran Turismo is a trademark of Sony Interactive Entertainment. Car, track and brand names belong to their owners.
