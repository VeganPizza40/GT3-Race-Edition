# Repository Guidelines

## Project Overview

**GT3: Race Edition** (built on **GT3 Revisited**) is a C++20 reimplementation of the Gran Turismo 3 engine, extended into a
racing sim: larger grids, race weekends, GT4 cars and courses, online play. It ships no game data; everything is read at run
time from the player's own disc image (`.iso` / `.chd`). Code and CMake use the older names: `gt3r`, `GT3Revisited`, `GT3R_*`.

### Hard rules (from `CONTRIBUTING.md`)

- **Never commit the original program**: no code, disassembly or instruction words, in code, docs, comments, issues or PRs.
  Routine locators store hashes of masked code (`src/sim/exact/program_locate.h`).
- **Never commit game data**: no disc files, extracted assets, hex dumps, or fixtures cut from a disc. Keep `gt3tool`
  output, logs and screenshots outside the repo.
- Facts are fine: file layouts, constants, table values, algorithms in prose, observed behaviour.

## Architecture & Data Flow

```
disc image -> disc/ (ISO9660, CORE.GT3, GT3.VOL) -> vfs/ (mods layered over GT3.VOL) -> formats/ (decoders)
           -> sim/ track/ race/ scene/ menu/ game/ -> render/ audio/ text/ -> app/ (screens)
```

- `gt3r_engine` is a static library of everything in `src/` except `src/app/`. The game, `gt3tool`, `gt3r_tests` and
  `gt3r_diffharness` link it. Engine code must not include `app/`.
- **Entry**: SDL3 callbacks in `src/app/main.cpp` -> `App::init` / `iterate` / `event` / `shutdown` (`src/app/app.cpp`).
- **Screens**: `App` owns a stack of `Screen`s (`update`, `render`, `on_event`; `src/app/app.h`). Pushes and pops are
  deferred to `App::apply_screen_changes`.
- **Assets**: load through `Vfs` (app) or `Volume` (tools), never straight from the disc, so mods can override them.
- **Input**: game logic sees only a virtual DualShock 2 (`PadState`). Remapping and device quirks stay in `src/input/`.
- **Simulation**: `src/sim/exact/` reproduces the original bit for bit (vehicle tick, AI, race flow).
- **Platform**: SDL3 (3.4+) is the platform layer; OS-specific helpers live in `src/platform/`. SDL is used well beyond
  `app/`, so an SDL include in the engine is not itself a violation.
- **Threads**: input, logic and rendering run on the main thread. Audio, movie decoding, online receive and loading use
  others. GPU uploads from loader threads wait for the main thread (`render::DeferredUploads`).

See `docs/ARCHITECTURE.md`. `docs/GT3_REVISITED.md` is the upstream project's front page, kept for reference: its paths and
feature list are not Race Edition's.

## Key Directories

| Path | Purpose |
|---|---|
| `src/base/` | bytes, files, INI, logging, PS2 float (`ee_float.h`), the original's RNG (`game_random.h`) |
| `src/sim/exact/` | exact physics, AI and race step |
| `src/race/` | race engine side: field, HUD, cameras, replays, effects |
| `src/app/` | screens; the race screen is split over `screen_race_*.cpp` sharing `screen_race_impl.h` |
| `src/menu/`, `src/game/` | the original's menu system and flow; GT Mode rules, saves, mod cars |
| `src/gt4r/` | GT4 disc reader (namespace `gt4r`, its own `LICENSE`) |
| `src/gt4/` | turns GT4 cars and courses into GT3 ones (`gt3r::gt4`) |
| `src/net/` | online sessions, wire protocol, relay server code |
| `tools/` | `gt3tool`, `diffharness`, `re` (analysis scripts), relay, release scripts |
| `docs/behaviour/`, `docs/formats/` | how the original behaves; its file formats |
| `docs/dev/`, `docs/race-edition/` | how our code implements it; Race Edition's own features |
| `docs/specs/` | the underlying research, with program addresses |

## Development Commands

```bash
# Build (always pass a build type: CMake sets no default)
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j                          # or --target gt3r | gt3tool | gt3r_tests | gt3r-relay | gt3r_diffharness

# Test
ctest --test-dir build --output-on-failure      # one CTest entry ("unit"); no disc needed
./build/gt3r_tests ai_                          # tests whose name contains "ai_"
GT3R_DISC=/path/game.iso ./build/gt3r_tests ai_ # disc tests too

# Run (macOS binary: build/gt3r.app/Contents/MacOS/gt3r)
./build/gt3r game.iso
./build/gt3r --help                             # flags, screen ids, GT3R_* variables
./build/gt3r game.iso --screen settings --shot /tmp/out.png   # windowless, repeatable screenshot

# Before sending changes, with your own disc (exit 3 = findings)
python3 -I tools/check_program_code.py . game.iso

# Android
android/fetch-sdl.sh && (cd android && ./gradlew assembleDebug)   # Quest: --xr, and -Pquest
```

There is no lint or format command. iOS, Windows, MinGW and packaging: `docs/dev/PLATFORMS.md`, `docs/dev/RELEASE.md`.

## Code Conventions & Common Patterns

- **Style**: 4-space indent, about 120 columns, `#pragma once`, includes relative to `src/` (`"base/bytes.h"`). `snake_case`
  functions and files, `PascalCase` types, `trailing_underscore_` private members, `kPascalCase` constants. Match nearby code.
- **Warnings**: keep the build clean under `-Wall -Wextra` and MSVC `/W4`; nothing enforces it (no `-Werror`).
- **Comments** explain why. Behaviour references look like `[physics §4.2]`; "Ours:" marks deliberate departures from the
  original; bare `0x1D8FB8`-style addresses name the original routine.
- **Sources are globbed** (`CONFIGURE_DEPENDS`): add a `.cpp` in the right directory, no CMake edit.
- **Self-registration** instead of central lists:
  - screens: `GT3R_REGISTER_SCREEN` and its `PLAYER` / `NO_DISC` variants (`src/app/screen_registry.h`)
  - `gt3tool` commands: `GT3TOOL_COMMAND` (`tools/gt3tool/tool.h`)
  - tests: `TEST` (`tests/test_framework.h`)
- **Errors**: malformed data throws `FormatError` (`src/base/bytes.h`); an absent file is usually `std::optional`; screens
  catch `std::exception`. Read bytes with the bounds-checked `read_le`.
- **Logging**: `LOG_DEBUG/INFO/WARN/ERROR`, printf-style (`src/base/log.h`).
- **Dependencies** are passed explicitly (`App&`, `Vfs&`, `Disc&`); there is no DI framework.
- **Async**: `std::thread` / `std::async`, or `parallel_for` (`src/base/parallel_for.h`), whose work must not throw.
- **State**: settings in `config.ini` through `IniDocument`; saves are versioned text (`src/game/gt_save.h`).
  `GT3R_DATA_DIR` moves the user data folder; set it when experimenting so real saves stay untouched.

### Easy to break

- **Exact simulation**: use `ee::F`, keep the operation order, and don't simplify arithmetic. Preserve the NTSC-U, PAL
  (50 steps/s) and NTSC-J rule variants.
- **Shaders**: `src/render/shaders/generated/` is committed. After editing a shader, run
  `python3 src/render/shaders/compile_shaders.py` (needs glslang, spirv-tools, spirv-cross). Never edit the headers by hand.
- **Network**: `kProtocolVersion` (`src/net/protocol.h`) has been raised for wire changes and for online race rule changes.
- **GT4 courses**: converted files are cached against `kConverterVersion` (`src/gt4/gt4_courses.h`); raise it when the
  converter's output changes.
- **SDL version** is pinned in both `cmake/Dependencies.cmake` and `android/fetch-sdl.sh`; change them together.

## Important Files

- `CMakeLists.txt`: targets, options, and the only version number (`project(... VERSION x.y.z)`; Android parses this line)
- `cmake/Dependencies.cmake`, `cmake/patches/`: dependency pins and SDL patches
- `src/app/app.h`, `src/app/launch_help.cpp`: app and screen API; CLI flags and environment variables
- `src/vfs/vfs.h`, `src/disc/disc.h`: asset access
- `src/sim/exact/race.h`, `src/sim/exact/tick.h`, `src/base/ee_float.h`: simulation core
- `src/game/race_classes.ini`, `src/gt4/gt4_cars.ini`: data embedded in the build
- `.github/workflows/build.yml`: CI, nightly and release

## Runtime/Tooling Preferences

- CMake 3.21+ and a C++20 compiler, extensions off. No package manager: an installed SDL3 / zlib is used if found, otherwise
  fetched; libchdr is always fetched, so a first configure needs network.
- `-DGT3R_FETCH_SDL=ON` forces the pinned, patched SDL. Other options: `GT3R_XR`, `GT3R_GLES`, `GT3R_FUZZ`.
- Android: NDK 27.0.12077973, JDK 21 in CI. iOS requires `-G Xcode`.
- Python 3 is only for developer tools (3.10+ for `tools/re`); the build doesn't need it.
- Use `build*/` for build trees; they are git-ignored.

## Testing & QA

- Home-grown framework: `tests/test_framework.h`, one binary, files named `tests/test_<area>.cpp`.

```cpp
TEST(car_model_loads) {
    Disc* disc = test_disc();              // NTSC-U only; any_region_disc() for tests that work on every region
    if (!disc) SKIP("needs GT3R_DISC");
    CHECK(disc->volume().find("..."));     // records a failure and continues: guard before dereferencing
}
```

- Prefer no-disc tests on invented data (`tests/*_synth.h`, `tests/*_fixtures.h`). Write files only through
  `test::temp_path` / `test::temp_dir`.
- **A green run without `GT3R_DISC` proves little for formats, physics, AI, menus or GT Mode**: those disc tests skip,
  in CI too. Report the skips.
- `*_platform_hash` tests pin results across platforms. A changed hash means changed behaviour: find the cause before
  re-pinning.
- Physics and race changes also need the diff harness, which runs the original's routines from your disc against ours:
  `./build/gt3r_diffharness game.iso [filter]` (`docs/dev/DIFF_HARNESS.md`; a full run takes about 20 minutes).
- What to run for each kind of change: `docs/dev/TESTING.md`.
- CI builds and runs the no-disc tests on Linux, Windows and macOS, and builds Android and iOS. It triggers on pull requests
  and on pushes to `main`. There is no coverage target.
- Pull requests: one topic, state how it was verified, add or update tests, and update the docs for the area.
