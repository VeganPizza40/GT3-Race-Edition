#pragma once

// Race Edition (this fork): a quick-race-only game built on GT3 Revisited. One place for what
// makes it its own app: its name, its user data folder, its bundle identifier, and the parts of
// GT3 Revisited it leaves out.

#include <cstring>
#include <initializer_list>

namespace gt3r::edition {

inline constexpr const char* kName = "GT3: Race Edition"; // (no logo of Sony's: the user, 2026-12-27)
inline constexpr const char* kDataFolder = "GT3RaceEdition";        // SDL_GetPrefPath's org and app: as it was, for the saves in it
inline constexpr const char* kBundleId = "io.github.veganpizza40.gt3raceedition";
// The update check asks GitHub for our own newest release (kReleaseApi), not GT3 Revisited's relay server about its releases.
inline constexpr bool kUpdateCheck = true;
inline constexpr const char* kReleaseApi = "https://api.github.com/repos/VeganPizza40/GT3-Race-Edition/releases/latest";
inline constexpr const char* kReleasePages = "https://github.com/VeganPizza40/GT3-Race-Edition/releases/"; // (where a release's page must be)
inline constexpr const char* kTitleBar = "GT3: RACE EDITION"; // the old home menu's title bar (Developer options)
// The home menu is our own (app/screen_sport_home.cpp: tabs Race, Championship, Time Trial, Track Day, Settings,
// Extras over a scene), not GT3 Revisited's grid of screens.
inline constexpr bool kSportHome = true;

// Race Edition is a race game only: it opens on the home menu (no opening movie, no GT3 title menu),
// and these home-menu screens of GT3 Revisited are left off it. Their code stays (GT3 Revisited's
// updates keep merging), and `--screen <id>` and Developer options still reach them for testing.
//   boot          the opening movie and GT3's title menu (Arcade, GT Mode, licences)
//   online        GT3 Revisited's relay and lobby (Race Edition's online play is for later)
//   eventcreator  GT Mode events
//   movies        the game's movies
//   saveeditor    the GT Mode save
inline constexpr bool kGameEvents = false; // Quick race lists the game's own events (GT Mode, licences, arcade)
inline constexpr bool kGameStart = false;
// The car picker's arcade classes page (and the arcade versions of cars only it lists): off, the race classes instead.
inline constexpr bool kArcadeClasses = false; // the opening movie and GT3's title menu at startup
inline bool hidden_screen(const char* id) {
    for (const char* h : {"boot", "online", "eventcreator", "movies", "saveeditor"})
        if (std::strcmp(id, h) == 0) return true;
    return false;
}

} // namespace gt3r::edition
