#pragma once

// Race Edition (this fork): a quick-race-only game built on GT3 Revisited. One place for what
// makes it its own app: its name, its user data folder, its bundle identifier, and the parts of
// GT3 Revisited it leaves out (the update check asks GT3 Revisited's relay server about GT3
// Revisited's releases, so it is off here).

namespace gt3r::edition {

inline constexpr const char* kName = "Gran Turismo 3: Race Edition"; // working name (private builds)
inline constexpr const char* kDataFolder = "GT3RaceEdition";        // SDL_GetPrefPath's org and app
inline constexpr const char* kBundleId = "io.github.veganpizza40.gt3raceedition";
inline constexpr bool kUpdateCheck = false;

} // namespace gt3r::edition
