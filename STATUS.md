# Status

_Last updated: 2026-12-25._ Current state only. Finished work before v0.3.0 and the old
long-form docs are in the history of the archived private repo `freeciv3ds-dev`.

The port is a complete single-player game: new/load game, map and unit control with multi-turn goto,
city management, research, government, diplomacy, save/load, sound, and AI turns. All of it is
confirmed on a New 3DS XL except where noted below. The latest release is v0.4.0.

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
saves instead of 8.6 s, with the menu at 60 frames a second.

## Open issues

- **Starting a new game is slow.** v0.3.0 no longer loads Freeciv's default ruleset first
  (`srvarg.ruleset` in `fc3ds_server.c`), which cut it from 17 s to 10 s in Azahar. It felt faster on
  hardware but was not timed. Map size hardly matters.
- **Turn processing is a bit slow.** Measured on a New 3DS XL with five AI civs, turns 16 to 31: 3.2 s growing to about
  5 s, 4.3 s on average. The autosave takes 1.25 to 1.3 s of every turn, about 30 %. Drawing is not the limit: 60 frames
  a second all the time, with 5 ms of CPU and 7 ms of GPU time per frame. Loading the save took 11.4 s.
- **Thin strip of map right after world generation.** Rare, cause unknown; SELECT or a restart clears
  it. The `POV DIAG` log line in `ui_map.c` exists to catch this and can go once it is understood.

Not verified on hardware:

- Deleting old autosaves (`saves_after_autosave()`): how much longer a turn takes on the console. `freeciv_out.log` has
  "Deleted ... old autosaves in ... ms", and `perf.log` counts it as part of the save.
- HOME in the half second in which the load list is read. The test hit the loading of the save instead.
- HOME while a save is loading: it works, but `freeciv_out.log` said "APT suspend timed out waiting for park" once,
  because the engine can't stop during loading. The FS call that this is meant to prevent could still hang.
- The X button fix on a New 2DS, the console in #1.
- The start menu text for a missing `dspfirm.cdc`.
- Whether pinning the server to core 2 improves performance. It runs without hangs, but was never
  measured.

## Ideas, not started

- Local multiplayer. Large, because it needs the client/server protocol this port bypasses.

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
