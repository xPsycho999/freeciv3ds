# Status

_Last updated: 2026-12-25._ Current state only. Finished work before v0.3.0 and the old
long-form docs are in the history of the archived private repo `freeciv3ds-dev`.

The port is a complete single-player game: new/load game, map and unit control with multi-turn goto,
city management, research, government, diplomacy, save/load, sound, and AI turns. All of it is
confirmed on a New 3DS XL except where noted below. The latest release is v0.6.0.

The v0.3.0 hardware test on 2026-12-25 covered the X button and stacks (#1), terrain info
(#2), the top screen, message history, named saves, sound, HOME suspend/resume, and a game
with five AI civs to turn 31.

The isometric view passed a hardware test on 2026-12-25 on a New 3DS XL: scrolling in a turn 78 save,
switching the view in a game, moving units, tapping cities, ending turns, and HOME suspend and resume.
The frame rate was judged by eye, not measured. Moving fortified and working units with the D-Pad was
confirmed the same day. So were the end of a game with the scores, HOME on the end screen, 25 turns of a new
game from the setup screen, and the way back to the main menu: loading a save after a game, a new game after
that, HOME in it, and quitting right after leaving.

The animations passed a hardware test the same day: the start menu, turns, sliding panels, and HOME while the other
players move. Turns did not feel slower with them. The button labels at the right edge, the turn banner on the bottom
screen, and `perf.log` were confirmed after that. So was the load list on a thread of its own (`save_list.c`): 0.46 s for about 195
saves instead of 8.6 s, with the menu at 60 frames a second. HOME worked while the
list was read and while a save was loading. During loading the engine can't stop, so `freeciv_out.log` then says "APT
suspend timed out waiting for park".

## Open issues

- **Start of a game.** A new game takes 4.9 s on a New 3DS XL. It was 9.7 s, and half of that was the reading of 569
  nations, of which a game only uses 50. `scripts/trim_nations.py` leaves the rest out of the build. In Azahar a load
  went from 10.9 to 6.7 s. The load is not measured on hardware.
- **Turns.** New 3DS XL, five AI civs, new games: 1.7 s on average for turns 2 to 10 (v0.5.0: 3.7 s), and 2.4 s for turns
  16 to 22. The biggest parts of turn 22 (2.4 s): collecting the data of the save 0.7 s, AI technologies 0.4 s, AI
  cities 0.3 s. The rest of the save is on a thread of its own (`save_job.c`). HOME and START right after a turn left
  all saves whole. Drawing is not the limit: 60 frames a second all the time.
- **Fights are not tested on hardware.** Gliding units are. In Azahar a won and a lost fight looked right in both views.
- **Not in a release yet: treaties and unit targets.** Checked by `scripts/check.sh` and in Azahar: a ceasefire for maps and
  gold, a technology for gold, an airlift, a paradrop, sabotage of a chosen building. The texts of the new screens need
  one look on hardware, because the font of the console is wider.
- **An AI at war gives no answer** to a treaty without a ceasefire or peace, except for gifts. That is Freeciv
  (`dai_treaty_evaluate()`). The top screen says so.
- **Thin strip of map right after world generation.** Rare, cause unknown; SELECT or a restart clears
  it. The `POV DIAG` log line in `ui_map.c` exists to catch this and can go once it is understood.

Not verified on hardware:

- The X button fix on a New 2DS, the console in #1.
- The start menu text for a missing `dspfirm.cdc`.
- Whether pinning the server to core 2 improves performance. It runs without hangs, but was never
  measured.

## Ideas, not started

- **Multiplayer**, in this order:
  1. Hotseat is done: 2 to 4 people on one console (`ui_hotseat.c`). A saved game does not know whose turn it was, so
     the first person starts after loading. Not tested on hardware yet: HOME on the screen between two people.
  2. Several consoles work in Azahar (`multiplayer.c`, `host.c`, `guest.c`). The host runs the engine. A guest has none:
     the linker sends the calls of `remote_calls.h` to `guest.c`, which asks the host. `tests/test_remote.c` compares
     each answer with the engine. Not known until it runs on hardware: the search for hosts over Wi-Fi (Azahar drops
     broadcasts), local wireless while the socket service is open, HOME and sleep during a game, and the speed.
  3. Experimental: a small DS program as a viewer for a 3DS without custom firmware. It is not known yet if such a console
     can start it.

## Decisions

- **Two map views, isometric by default.** The isometric one uses `amplio2` scaled to 2/3 (64x32), which
  shows about as many tiles as the overhead one with `trident` (30x30). Both draw the same square map
  (`view.c`), so saves and the engine don't care. Trident has no blend sprites, so hard seams between
  different terrains are expected there.
- **Up on the D-Pad is north on the map in both views**, which is up and right on the isometric screen.
  Turning the D-Pad with the screen makes the four edge neighbours need a diagonal press. It is there as
  an option. Which one should be the default is open: the first report of odd controls on hardware
  was at least partly the D-Pad not moving busy units, which is fixed.
- **The minimap is drawn as rectangles, not a texture.** A texture built at runtime was sampled
  differently on hardware and in Azahar, and never rendered correctly on the console.
- **Saves ending in `-final` show the whole map.** That is stock Freeciv behaviour at game end. Use
  the SAV button to pause and resume a game.

## Testing

`scripts/setup.sh` builds everything. `scripts/check.sh` plays two short games through the real
`game_loop.c` on the PC; it doesn't cover drawing, input or threading.
`scripts/preview.sh` draws the client's screens into PNG files, with a showcase of every sprite kind.

Azahar has hidden bugs that only appeared on the console: draw order over the live map, texture byte
order, screen scaling, and anything that depends on having many saves. Treat it as a first pass.

- **Fast test game:** hold L+R while tapping New Game (`romfs/dev.serv`: tiny map, one AI, all techs).
- **Install path:** `sdmc:/3ds/3ds_port.3dsx`, usually sent over FTP with `ftpd`.
- **Logs:** `sdmc:/freeciv_out.log` and `sdmc:/freeciv_err.log`, overwritten at each launch.
- **Speed:** `sdmc:/3ds/freeciv/perf.log` (`perf_log.c`): the time of each turn and its autosave, frame rate, CPU and GPU
  time, and memory. It is written during long turns, on the way to the start menu, and at the end.
- **Saves:** `sdmc:/3ds/freeciv/saves/`, gzipped text. Comparing saves from before and after a bug has
  located several of them.
