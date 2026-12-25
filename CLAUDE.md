# Freeciv 3DS

Open issues, decisions and how to test: `STATUS.md`. Build steps: `README.md`.

Build everything with `scripts/setup.sh`. After changing `game_loop.c` or the core patch, run
`scripts/check.sh`; it exits non-zero on failure.

- Read game state only while `!fc3ds_server_is_busy()` and write only through the `PendingCmd` ring,
  because the engine runs on another thread.
- Draw anything on top of the live map at z=0.9f, or terrain hides it.
- `freeciv/` is untracked, so record core changes in `port-patches/freeciv-core.patch`.
- Don't commit ripped Nintendo/Firaxis assets; the project is distributed publicly.
- Game logic, commands, menus and texts are confirmed by `scripts/check.sh` and a run in Azahar. Don't ask me
  to test those on the console.
- Azahar hides real bugs in graphics and textures, speed, memory, threads, sound and HOME suspend. A change
  there isn't confirmed until I've tested it on hardware. Before a release I play it once on the console.
- Check what you changed once. Go deeper for threading or hardware-only bugs.
- Do what I asked, and list other work at the end.
