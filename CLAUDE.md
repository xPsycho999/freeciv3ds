# Freeciv 3DS

Open issues, decisions and how to test: `STATUS.md`. Build steps: `README.md`.

Build everything with `scripts/setup.sh`. After changing `game_loop.c` or the core patch, run
`scripts/check.sh`; it exits non-zero on failure.

- Read game state only while `!fc3ds_server_is_busy()` and write only through the `PendingCmd` ring,
  because the engine runs on another thread.
- Draw anything on top of the live map at z=0.9f, or terrain hides it.
- `freeciv/` is untracked, so record core changes in `port-patches/freeciv-core.patch`.
- Don't commit ripped Nintendo/Firaxis assets; the project is distributed publicly.
- Azahar hides real bugs, so a fix isn't confirmed until I've tested it on hardware.
- Check what you changed once. Go deeper for threading or hardware-only bugs.
- Do what I asked, and list other work at the end.
