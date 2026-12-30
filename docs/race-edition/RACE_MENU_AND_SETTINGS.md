# Race menu, sound, resolution and menu scenes (2026-12-27)

- **Race menu first, always.** Every custom race and championship round (`RaceScreen::custom_race`) opens on the yellow race
  menu, whatever its tyres and with or without qualifying; Restart and the result menu's START go there too
  (`race_again`). Split screen still starts at once.
- **SETTING with set tyres.** Controlled, no tyre wear and dirt: Transmission, ASM and TCS can be changed; the tyre rows are
  shown greyed ("Controlled", "Standard", "Dirt") with the reason in the help line.
- **Qualifying's pause list** has no exit to the menu: End qualifying, then the race menu's EXIT. Untimed qualifying is
  a `Session::Qualifying` too (it was named "Free run"), and it can be run again on the qualifying set.
- **Race music and other music** (Settings > Audio): `[audio] race_music_volume` is the gain of `bgm::kRace` streams (the
  disc's songs and the player's own), `music_volume` of every other piece. Without the new key it starts at `music_volume`.
  The Jukebox's slider sets the one of what plays.
- **3D resolution** is a height in pixels: `render_scale = 1440p`, turned into a scale on the window's height
  (`App::configured_render_scale`) and again when the window changes. Old fractions still work.
- **Menu scenes** are drawn and recorded at most 1080 lines high (`App::scene_render_scale`), and one recording is kept for
  each window shape (`menu_scenes/<name>-<shape>`, the last 3), so changing screens doesn't record them again. At
  3600x2260 with 125% resolution the first 28 s went from 793 frames over 25 ms to 3 (the scenes' loads).

## Customise camera (pause menu)

The camera editor (`app/camera_editor.h`) over the player's own paused race, in the Sport look (`open_in_race`, `draw_sport`).
In the pause list of races, practice, qualifying, time trials and track days; a split race has one row per player, and player 2's
own pad works in it as well as the menus'. Not in replays or online.

- `open_race_editor` / `close_race_editor` / `update_editor_view` (`screen_race_camera_editor.cpp`): nothing of the race moves.
  The row EDITING picks a saved camera or a new one; each keeps its changes while another is edited.
- Save & use writes every changed camera to `[custom_camera<n>]`, puts the player on the one in view (remembered for the next
  race) and returns to the pause menu. Cancel puts back the view they had, asking first when something changed.
- Settings -> Cameras keeps its own editor and look.

## Car search

Square (or a click on the box) in the car picker, on the groups page and on a group's cars. `CarPicker::find_cars`
(`online_pickers.cpp`): every word typed must be in the car's name, maker, class or mod, in any order; the results are
a page of their own. The game's keyboard opens for a controller. Not in the online lobby, where Square switches a car's
allowed mark. Tests by hand: `GT3R_QUICKRACE="page=cars" GT3R_CAR_SEARCH=<text>`.

## Update notice

`src/app/updates.*`, `net::VersionCheck::start_github` (`edition::kUpdateCheck`, `kReleaseApi`): at startup the game asks
GitHub for this project's latest release and shows a notice on the home menu, once per release, that opens the
release's page in the browser. Nothing is downloaded. The request carries `GT3-Race-Edition/<version>` and nothing else.
Off in Settings, under Updates. `GT3R_RELEASE_API` points it elsewhere (tests: `github_release_answer`).

## Scrolling the points

- **After a race** (`RaceScreen::draw_sport_results`): results, points and standings with more cars than the panel's nine
  rows scroll with Up / Down or the mouse wheel. The list follows the player's row until it is scrolled, and scrolling
  starts the page's timer again (`race::ResultPanelFlow::keep_open`).
- **The championship page** (`render_champ`): every driver, class by class in multiclass, scrolled a page at a time with
  L1 / R1, or by the wheel or a drag over the list. The player's row stays at the bottom while it is out of sight.
