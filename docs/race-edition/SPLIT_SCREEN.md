# Split screen (Race Edition)

Two players on one screen in a custom race, against 0 to 30 CPU cars. One-player races are unchanged.

- **Setup** (`screen_quick_race.cpp`): the PLAYERS section (Players, Screen), player 2's car card, both players' rows in the
  grid (`OpponentGrid::set_players`; player 2 starts on the place after player 1's). Saved with the race: `players`, `split`,
  `car2`, `paint2`, `gearbox2`, `aids1`, `aids2`. A championship is always one player's.
- **Who's driving?** (`Page::Drivers`): each player presses a button on their device, sets gearbox and aids, says ready.
  `InputManager::set_seats` holds the devices until the race is left; the Controls settings are not touched. Both can share
  the keyboard (player 2 on its I J K L layout).
- **The race** runs under GT3's single-race rules (`ExactFieldOptions::split`, `Conductor::SinglePlayer`) with player 2 as
  entry 1, not under the 2P battle's: the battle hands both cars to the AI when the leader finishes. `race::split_race`
  knows such a record; `RaceScreen::split_race_` is the screen's flag.
- **HUD**: places past 12th, the tyre gauge, and the 3-2-1 in the top and bottom layout (GT3 has none there).
- **Results**: one table once both have finished. Either player's Start pauses.
- **Left out**: practice and qualifying, championships, time trials, track days; the yellow pre-race menu (with free tyres
  each player gets their car's best plan).
- **Tests**: `split_race_of_two`; `GT3R_QUICKRACE="page=custom,players=2,car2=<label>,split=0|1,start=1"`, `page=drivers`
  with `GT3R_POINTER_SCRIPT="key:Return;wait:60;key:I"`.
