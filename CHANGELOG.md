# Changelog

## Unreleased: multiplayer (experimental)

New:

- **Several consoles in one game:** "Multiplayer" in the start menu. One console is the host, up to three join. All need the
  same version of the game. It was tested with two emulators, not yet with two real consoles.
- **Two kinds of connection:** Wi-Fi through a router, or local wireless from console to console. Local wireless is
  **experimental and not tested on real hardware**.
- **Rules for the turns:** all together (as in Freeciv) or one after the other, a time limit, and a rest for units, so
  that nobody moves the same unit at the end of one turn and at once at the start of the next.
- Who loses the connection can join again and goes on with the same nation. The others do not wait for them.
- Only the host saves. The host can start a saved game in the lobby.

## Unreleased: hotseat

New:

- **Several people at one console:** New Game has a row "Players" for one to four people, with or without AI opponents, up to
  six in total. Each person chooses a nation and has their own map, camera, messages and treaties. **A** ends the turn
  of one person. A screen then shows only who is next, until that person taps Ready. The AI moves after the last one.
- **Treaties between two people:** accept your offer and close it. The other person sees it on their turn, marked
  "Offer" in the list, and accepts or refuses it. It stays over the end of a turn and in a saved game.
- **An advisor:** a button "!" on the map counts what needs attention, and is red if it is urgent: riots, enemies near a
  city, hunger, no defender, an empty treasury, no research, no production, a building that a city needs to grow, a
  better government, and units without orders. Tap it, choose a line, and the game goes there.
- Who is out of the game is skipped. The game goes on until nobody of you is left or somebody wins.

## Unreleased

New:

- **Treaties in both directions**: "You give..." and "They give..." open a list of technologies, maps, shared vision,
  embassies and gold. An alliance is a button next to ceasefire and peace. The amount of gold is free, it was always 50.
  You need an embassy to see the technologies and the gold of the others.
- **The top screen of a treaty** shows how an AI player feels about you and its last answer.
- **Spies choose their target**: "Sabotage Building..." and "Steal Chosen Tech..." in the menu of a Spy open a list. The list
  of technologies needs an embassy. A chosen technology is harder to steal than any one.
- **Airlifts**: a unit in a city with an airport can fly to another city, once per turn and airport.
- **Paradrops**: Paratroopers in a city or on an airbase can jump up to 10 tiles. Tap the tile to land on. The game says
  why a tile is not possible, and asks first if you can't see it.

## v0.6.0 (2026-12-25)

New:

- **Units move:** they glide from tile to tile, also the units of others that you can see. Before, they jumped.
- **Fights:** the attacker strikes, the loser goes up in a small explosion, and a number shows the hit points that the
  winner has left: green if it is yours, red if it is not. With "Animations" off, only the number shows.

Faster:

- **Turns:** the autosave is written while you play on. Old autosaves are deleted at the same time. The game waits
  0.7 s for a save, and not 1.3 to 2.2 s.
- **Turns of the AI:** it rates technologies in half the time, with the same result.
- **New Game and Load Game:** the game does not read 519 nations any more that no game uses.
- `perf.log` shows which part of a turn or a start takes how long.

Fixed:

- While a saved game loads, the text says so. It was "Generating world...".

## v0.5.0 (2026-12-25)

New:

- **City pages:** Build, Citizens and Buildings. Tap a tile to put a citizen on it or take it off, tap the city to let
  the game arrange them, and change specialists. Sell a building, one each turn and city, after a question. The top
  screen shows happy, content, unhappy and angry citizens.
- **Spaceship:** finished parts are placed by themselves. The Spaceship button on the Scores panel shows your ship and
  the ships of others, with the chance of success and the arrival year, and launches it after a question.
- **Start menu:** a landscape with cities, units and ships moves slowly behind the menu.
- **Turns:** the map stays on the screen while the other players move, with a small strip below it. The number
  and the year of the new turn follow in the same place.
- **Animations:** panels, buttons and short messages slide in. "Animations" in the options turns all movement off.
- **Options:** bigger rows show both choices of each option. The top screen explains the selected one, and the D-Pad
  works too. In a game, Main menu is a button of its own.
- **Autosaves:** the game keeps the last 20 and deletes older ones, up to 10 each turn. **This also applies to the
  autosaves you already have.** To keep them all, set "Autosaves" in the options to "All" before you play on.
  Saves made with SAV are never deleted.
- **Performance log:** `sdmc:/3ds/freeciv/perf.log` lists how long each turn and its autosave took, and the frame rate.
  `perf-old.log` is the one of the run before. Attach them if you report that the game is slow.

Fixed:

- The labels of the buttons at the right edge were cut off, above all GOTO.
- Load Game stopped the menu for seconds with many saves: 8.6 s with 194 of them. Now the menu goes on while it reads
  them, which is also much faster. SAV read them too, twice for each save.

## v0.4.0 (2026-12-25)

New:

- **Isometric map** with sprites from Freeciv's amplio2 tileset: soft edges between terrains, coasts,
  deep water, city names, and cities that look different by size, style and walls.
- **Options** on the start menu and as OPT on the action bar. They switch between the isometric and the
  overhead map, and are kept in `sdmc:/3ds/freeciv/options.txt`.
- **D-Pad option** for the isometric map: up is north on the map, as before, or straight up on the screen.
- **New game setup:** choose your nation, the number of opponents, their skill, the size of the map and the kind
  of land. The defaults are the game of before.
- **End of the game:** a screen for victory or defeat with the reason and the scores of all players. The Scores
  button in the messages shows them during the game. You see an opponent's score only with an embassy.
- **Main menu:** OPT and the end screen lead back to it. So you can load a save or start another game without
  starting the app again.
- **Unit menu:** X lists everything a unit can do, and X again does the first of it. New are every job of
  Workers by choice, automatic Workers and Explorers, trade routes and wonders for Caravans, embassies,
  sabotage and more for Diplomats and Spies, upgrades, and a new home city. A Diplomat or a Caravan that moves
  into a foreign city gets the menu there.
- **Ships:** X boards a ship in the same city, or leaves it. The top screen shows the cargo of a ship, and
  which ship a unit is aboard.
- **Declare war:** a button in the treaty screen ends peace, a ceasefire or an alliance, after a question.

Fixed:

- After a victory or a defeat the game stayed on the busy screen forever.
- The D-Pad didn't move units that were fortified, on sentry or working, though Goto did. It now wakes
  them first. A unit without moves left says so.
- A move or Goto that isn't possible now says so, such as "The Trireme is full" or "No route there".
- B did nothing on ships and Workers. It now puts them on sentry.
- Y disbanded a unit at once. It now asks first.
- Closing a panel with a tap also selected the map tile below it, which deselected the unit.

For developers: `scripts/preview.sh` draws the client's screens into PNG files on a PC.

## v0.3.0 (2026-12-25)

New:

- **Sound:** music and sound effects from Freeciv. This needs `sdmc:/3ds/dspfirm.cdc`; the start menu
  says so if it is missing, and how to create it.
- **Top screen:** gold and income, current research and turns left, the selected tile's terrain, food,
  shields, trade and features ([#2](https://github.com/xPsycho999/freeciv3ds/issues/2)), what the
  selected unit is doing, and Freeciv's newest messages.
- **Message history:** MSG on the action bar shows the last 200 lines.
- **Named saves:** SAV asks for a name.
- **Stacks:** tap a stack again to select the next unit in it.

Fixed:

- X did nothing in a new game, because it started with a unit that can't found cities, and never said
  why ([#1](https://github.com/xPsycho999/freeciv3ds/issues/1)). A new game now starts with the
  Settlers selected, and X always says what it did or why it couldn't.
- Starting a new game is faster.
- On New 3DS, button presses could clash with the engine running on the other core.

For developers: `scripts/setup.sh` builds everything from a fresh checkout, and `scripts/check.sh`
plays short games through the client's code on a PC.

## v0.2.0 (2026-07-15)

- Minimap on the top screen.
- On New 3DS, the engine runs on a spare CPU core, so drawing doesn't stall during turns.
- Faster text drawing.
- Name, author and icon in the Homebrew Launcher.

## v0.1.0 (2026-07-14)

First release.
