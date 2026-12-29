# The Mod Shop

A tab of the home menu (after Extras) that shows the cars and tracks on [gtmods.site](https://gtmods.site), the site of
sxdot's GT Mod Manager, and installs, updates and removes them. Approved as a mockup on 2026-12-29.

- **Live.** The lists are read from the site each time the game first opens the shop. Nothing is hosted, copied or
  tested by this project, and the page says so. A mod that does not work is the player's to remove.
- **Cars and tracks only**, for GT3 Revisited and GT4 Revisited (`game=gt3r|gt4r`, `category=cars|tracks`). PCSX2
  repaints are left out. A car uploaded for both games shows once, as the GT3 one.
- **Downloads** come straight from the site, one at a time (its rule), over HTTPS, and must match the size and SHA-256
  it lists. They then go through the same checks as a .zip installed by hand.
- **Installed** is the Mods page: on and off, remove, install a .zip.

| Part | File |
|---|---|
| HTTPS (libcurl; WinHTTP on Windows) | `src/net/web.*` |
| The site's lists, details, pictures and downloads | `src/net/mod_site.*` |
| What is installed: the shop's records (`[modshop]` in config.ini), GT Mod Manager's (read only), else the name | `src/net/mod_ledger.*` |
| Installing and removing, across pages | `src/app/mod_shop.*` |
| The page | `src/app/screen_mod_shop.cpp`, `src/app/screen_mods.cpp` |
| Starting with mods off after a crash | `src/app/mod_guard.*` |

**After a crash while starting** (the `.mods-starting` file is still in the data folder), the game asks whether to start
with mods off. That lasts for the run; the choices on the Installed page are kept.

Tests: `mod_shop_*`, `mod_guard_*`; `GT3R_MOD_SHOP`, `GT3R_MOD_SITE` and `GT3R_MODS_OFF` (`--help`).

"Supported by GT Mod Manager" (`src/app/supported_by.h`) is on the three tabs and the home menu card. Its lettering is
set in Inter (SIL OFL 1.1) to look like the manager's own header.
