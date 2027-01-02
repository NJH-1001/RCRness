# Changes

## Unreleased (branch `hd2d`)

- **HD-2D** (Mods, off by default, work in progress): the street as a lit stage with real depth, shadows, haze and glow, drawn from your own cartridge, with the game's own sky, colours and black bars. Time of day and weather (golden hour, twilight, night, rain and more) are a mod of their own, off by default. The street before CrossTown High is worked out by hand, the other places use a simpler automatic version. Only the picture changes: the game plays exactly the same. F9 compares it with the original. Needs OpenGL 3.3. See `docs/HD2D.md`.

## 0.2.2

- One button for a jump (A+B) and for a run to the left or right (double-tap). Choose them in the launcher under Configure, for the keyboard and the controller; they start out unbound. Hold a run button to keep running.
- They only press the normal buttons for you, so the moves are the game's own and work in an online match too.
- The launcher says so when a button you choose for them is already a shortcut, such as the right shoulder button (Menu).
- Both players of an online match need the same version: 0.2.2 does not connect to 0.2.1.

## 0.2.1

- No health bar on a coin or a passer-by any more. One could flash up for a moment when the next enemy arrived just as a coin was picked up.
- Updating keeps your achievements, save states and settings: setup brings them along from the version before.
- Both players of an online match need the same version: 0.2.1 does not connect to 0.2.0.

## 0.2.0

A complete rewrite. Everything from 0.1 is in `archive/`.

- Cycle-accurate NESRecomp backend, launcher and in-game menu, save states, rewind, SDL3 controllers.
- No sprite flicker, glitched tiles or slowdown; motion at 60 pictures a second with unchanged physics.
- New widescreen renderer up to 32:9: characters and things no longer shake while the street scrolls or vanish beside the old 4:3 picture, and opened gates stay open.
- Enemy HP bars with names and gangs, damage numbers, combo counter.
- 48 achievements kept on your computer.
- Optional gang captains and 13 cheats.
- Rollback netplay, between Windows, macOS and Linux too.
- Sony Trinitron and JVC CRT filters from MiSTer's presets.
- Setup accepts any good copy of the game, whatever its file header. On macOS it no longer needs Homebrew, and on no system SDL's development package.

## 0.1.0 to 0.1.7

See the [releases](https://github.com/NJH-1001/RCRness/releases) and `archive/VERIFICATION.md`.
