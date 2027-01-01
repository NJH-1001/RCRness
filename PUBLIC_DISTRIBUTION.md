# What may be published

This repository and its releases may contain hand-written source, settings, build scripts, documentation, patches to the open-source engine, source kits, and the setup apps, which are a source kit with a window around it.

They must not contain:

- a River City Ransom image, or program or picture data taken from one;
- code translated from the game (`cycle-RiverCityRansom` in a build folder), or a playable RCRness program, its object files or symbols: a finished build contains the game's code;
- saves, achievements, screenshots, recordings or diagnostic logs of play;
- analysis databases, personal paths, credentials or private logs.

Everybody builds the playable program from a copy of his own and keeps it to himself.

The automatic builds on GitHub use a made-up cartridge (`tools/make_test_rom.py`). It has the right size and mapper, a few lines of original code, and the few bytes `game.toml` already lists at each hook. What is built from it is started once and thrown away with the machine.

`tools/package_source.py` packs only files that Git tracks and refuses the kinds listed above. `tools/audit_release.py` checks the finished files again and writes `SHA256SUMS.txt`.
