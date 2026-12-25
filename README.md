# Freeciv 3DS

A New Nintendo 3DS homebrew port of [Freeciv](https://www.freeciv.org/), the open-source
Civilization-style strategy game.

The Freeciv **server core** — the full game engine, rulesets, map generator and AI, with no desktop
client — is cross-compiled to the 3DS's ARM11 processor. A custom `libctru`/`citro2d` client renders
the game across the console's two screens and reads the engine's state **in-process** (there is no
network client): the whole thing runs as a single ~18 MB `.3dsx` homebrew app. It runs on the
[Azahar](https://azahar-emu.org/) emulator and on real 3DS hardware with custom firmware (developed and
tested on a New 3DS — see [Hardware](#hardware)).

> **Status:** playable end-to-end. You can start or load a game, explore, found and manage cities,
> research tech, change government, conduct diplomacy with the AI, and play turns through to a
> decision — all on the handheld. Some of Freeciv's commands are still missing: see
> [What is missing](#what-is-missing).

<p align="center">
  <img src="docs/screenshots/map.png" width="24%" alt="The isometric map with an Explorer selected, and gold, research and minimap on the top screen">
  <img src="docs/screenshots/map-overhead.png" width="24%" alt="The overhead map, the other view in the options">
  <img src="docs/screenshots/city.png" width="24%" alt="A city: its output and garrison on the top screen, what it can build on the bottom screen">
  <img src="docs/screenshots/diplomacy.png" width="24%" alt="A ceasefire treaty with another nation">
</p>

This page describes the current source. The latest release is v0.3.0. What is new since then is under
"Unreleased" in the [CHANGELOG](CHANGELOG.md), such as the isometric map.

## Features

- **Real, playable game loop** — start menu (New Game / Load Game), a generated map with one
  human civ and one to five AI opponents, and turn advancement (**A** = End Turn) with the AI taking its
  turns, founding cities and waging war.
- **Your game** — choose the nation, the opponents and their skill, the map size and the kind of land. At the
  end, a screen shows who won, why, and the scores.
- **Two map views** — an isometric map with Freeciv's `amplio2` art, and an overhead map with its
  `trident` art. **OPT** on the action bar or Options in the start menu switches between them, also in
  a running game. Both show coastlines, rivers, roads, resources, borders and fog of war. The
  isometric one also has soft edges between terrains, and cities that differ by size, style and walls.
- **Two-screen UI** — the bottom screen shows the map (`citro2d`). The top screen is a HUD: gold,
  research, the selected tile's terrain and yields, minimap, and Freeciv's
  newest messages, with a scrollable history.
- **Unit control** — D-Pad / Circle-Pad pan; touch selects a tile 1:1; touch your own unit to arm it,
  D-Pad moves it (8 directions, corner = diagonal) and wakes it if it is fortified or working, moving into an enemy attacks/conquers. **Multi-turn
  goto**: arm a unit, tap **GOTO**, tap a destination — the engine's own pathfinder routes it and
  continues across turns until it arrives.
- **Unit menu** — **X** lists what the selected unit can do: found a city, build, clean, work or explore
  automatically, trade, help a wonder, set up an embassy, spy, upgrade. **X** again does the first row. Whatever
  is hostile or costs the unit asks first.
- **Ships** — a unit boards by moving onto a ship next to the coast, or with **X** when both are in the
  same city. Move the ship, tap it again to select a passenger, and move the passenger ashore.
- **City & civilization management** — tap a city for its production / buy / worklist / garrison
  screen; a touch action bar opens Research (with a tech-tree view), tax rates, Government (with
  revolutions), and Diplomacy (treaties with the AI, and declaring war).
- **Save / Load** on demand to the SD card under a name you choose, plus autosaves, with a
  newest-first load picker.
- **Audio** — background music plus sound effects for movement, combat, and your own civ's events.
- **HOME suspend/resume safe** — the app parks the engine before the OS freezes it.
- **Dev quick-game preset** — hold **L+R** while tapping New Game for a tiny, fast-starting test world
  (small map, one AI nearby, tech pre-granted).

## What is missing

These parts of Freeciv have no controls in this client yet:

- **Units:** airlifts, paradrops, and the actions of Spies that need a second choice, such as which
  building to sabotage or which technology to steal.
- **Cities:** selling buildings, and choosing which tiles the citizens work.
- **Diplomacy:** treaties about technologies, maps or alliances.
- **Game:** the spaceship, loading a save or starting another game without a restart, and multiplayer.

## How it works

Two design invariants keep the in-process client and the full Freeciv engine coexisting safely on a
single console:

- **Cooperative-coroutine server.** The engine runs as one gated coroutine that keeps its own stack
  across yields, runs only when the main loop ticks it, and parks at a single yield point. Exactly one
  of {UI thread, engine} is runnable at a time — this is what makes HOME/suspend safe and every read of
  game state race-free.
- **One read path, one write path.** The UI reads engine state only while the engine is parked
  (snapshotting into plain structs); all UI actions go through a small command ring drained on the
  engine thread into Freeciv's own self-validating handlers. The only other channel is a one-way
  queue that carries sound events from the engine to the UI. Freeciv's game rules are unmodified: the
  core patch is build and headless-server glue plus the hooks that emit those sound events (see
  `port-patches/`).

## Repository layout

| Path | Contents |
|---|---|
| `3ds_port/` | The custom 3DS client — source (`source/`: `main.c` runs the frame, `ui_*.c` the screens, `render*.c` draw, `game_loop.c` talks to the engine), Makefile, sprite art (`gfx/`), and server config (`romfs/*.serv`). **This is the port.** |
| `port-patches/` | What's applied to upstream Freeciv: `freeciv-core.patch` (build / headless glue, sound-event hooks) and the ARM configure script. |
| `scripts/`, `3ds_port/crop.sh` | Asset pipeline: slices sprite art out of Freeciv's GPL `trident` and `amplio2` tilesets (`extract_tiles.py`, `extract_iso_tiles.py`) and converts its sounds to WAV. Also `setup.sh` (build everything), `check.sh` (tests in `tests/`) and `preview.sh` (pictures of the screens). |

The upstream `freeciv/` source clone and all build artifacts are not tracked (see `.gitignore`).

## Building

On Debian or Ubuntu (x86-64), one command builds everything from a fresh checkout, including the
[devkitPro](https://devkitpro.org/) toolchain if it isn't installed:

```sh
scripts/setup.sh     # builds 3ds_port/3ds_port.3dsx; about ten minutes the first time
scripts/check.sh     # plays short games through the client's code on your PC, no 3DS needed
scripts/preview.sh   # draws the client's screens into tests/build/preview/*.png (--help for options)
```

After changing the client, `scripts/setup.sh` again only rebuilds what changed. Elsewhere, install
devkitPro's `3ds-dev` (on Arch, `setup_dkp.sh` does that) and `3ds-portlibs`, and follow the steps in
`scripts/setup.sh`. Changing the sprite art also needs ImageMagick and Python with Pillow, and the audio pipeline needs `ffmpeg`.

- **Freeciv core:** `port-patches/freeciv-core.patch` is made against upstream commit `691fe4d`
  (2026-07-02) and doesn't apply to newer checkouts as is.
- **Two builds of Freeciv:** the native one in `freeciv/build-native/` provides `tolua`, which the
  ARM build in `freeciv/build-3ds/` has to run, and the libraries `scripts/check.sh` tests against.
- **Sounds** are Freeciv's own, converted by `scripts/extract_audio.py`, which `scripts/setup.sh`
  runs. They aren't in the repo; without them the game builds and runs silently.

## Running

- **Emulator:** `azahar -w 3ds_port/3ds_port.3dsx`
- **Hardware:** copy the `.3dsx` to `sdmc:/3ds/` and launch it from the Homebrew Launcher (see
  [Hardware](#hardware) for which consoles are supported).
- **Sound** needs `sdmc:/3ds/dspfirm.cdc`, on hardware and in the emulator. Dump it from your own
  console with Luma3DS: L + Down + SELECT, "Miscellaneous options", "Dump DSP firmware". The start
  menu says so if it is missing.

## Hardware

This is unsigned homebrew, so it needs a console running **custom firmware** (e.g.
[Luma3DS](https://github.com/LumaTeam/Luma3DS)); it launches from the Homebrew Launcher. There is no
New-3DS-only dependency in the code. On a New 3DS it enables the CPU clock boost and pins the engine
thread to a spare core; on older hardware both are skipped.

- **New 3DS / New 3DS XL / New 2DS XL** — developed and tested here. The faster ARM11 (with the clock
  boost) and the larger 256 MB RAM comfortably run the engine, AI and a full-size map.
- **Old 3DS / 3DS XL / 2DS** — expected to work (nothing in the port is New-3DS-only), but **currently
  untested**. Without the clock boost, world generation and AI turns will be noticeably slower, and the
  smaller 128 MB RAM may require a smaller map — the L+R "dev" quick-game preset (tiny map) is a good
  starting point there.

## Controls

| Input | Action |
|---|---|
| Touch | Select a tile / your unit; tap a city to open it; drive all menus |
| D-Pad / Circle Pad | Move the armed unit / pan the camera. Up is north on the map; Options can make it straight up on the screen |
| A | End Turn |
| B / X / Y | Fortify-Sentry / unit menu (found city, build road, board a ship…) / disband, after a question |
| L / R | Research / tax-rate panels |
| SELECT | Re-center on your units |
| Action bar (touch) | Research, Rates, Government, Diplomacy, Messages, Save, Options, Goto |
| START | Quit to the Homebrew Launcher |

## License

Freeciv is licensed under the GNU General Public License, version 2 or later. This port links the
Freeciv engine and uses its sounds and art derived from its `trident` and `amplio2` tilesets, so it is
distributed under the **GPL-2.0-or-later** as well (see `3ds_port/LICENSE`).

## Acknowledgements

- The [Freeciv](https://www.freeciv.org/) project and its contributors — the engine, rulesets, AI, and
  the sounds, and the `trident` and `amplio2` tilesets this port's art is sliced from.
- [devkitPro](https://devkitpro.org/) — `devkitARM`, `libctru`, and `citro2d`.
