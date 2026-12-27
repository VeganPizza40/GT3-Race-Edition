# Extras: Car database, Jukebox and Mods

The Extras tab's pages in Gran Turismo 3: Sport's look (2026-12-27).

- **Car database, Jukebox:** `src/app/screen_sport_extras.cpp`, screens `database` and `jukebox`. The older pages (GT Mode
  data and exports; sequences and reverb) stay as developer tools, `database_full` and `jukebox_full`.
  - Race this car / Time trial open the race pages with `page=custom,car=` / `page=tt,car=`; a Same class or By class
    field follows the car. The page keeps its tab and car while the game runs.
  - The power figure is the catalogue's. The curve's own peak can differ by a few PS, so it carries no figure.
  - Race music = `bgm/race_*` streams; Menu music = `music.seq` plus the other streams. The bars are the music's real
    levels (`AudioEngine::music_bands`). Leaving stops a chosen song and the menu's music returns.
- **Mods:** `src/app/screen_mods.cpp` (`render_sport*`), the same actions as before; New livery, Save textures and PCSX2 pack
  are under More tools. Touch screens keep the older page.
- **Shared pieces** (tabs, buttons, dialogs, switches): `src/app/sport_widgets.h`.
