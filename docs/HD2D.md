# HD-2D and stereoscopic VR: development document

This file carries the work from session to session: what was found, what was decided, how far it is, what is next. Keep it current.

- **Branch:** `hd2d`. **Baseline to go back to:** tag `v0.2.2` (`31a93fe`), also the tip of `main` when this began.
- **Status:** phase 2. HD-2D runs in all 35 places; place 00 (CrossTown High) is described by hand, the other 34 use the automatic version. **No stereo and no VR code yet** (phases 3 and 4).
- **Tried by the user on a real card** (RTX 5070, Windows). Everything else was checked on software graphics (Mesa llvmpipe, Apple's), Linux and Windows under Wine. Older cards are not verified: see section 9.

Words used for how sure something is: *measured* (read out of the running game or its ROM), *compiled*, *simulated* (ran without the real hardware), *tested on hardware*. Nothing here has been tested on a PSVR2.

---

## 1. Findings

### 1.1 How the picture is made today

| Part | Where | What it does |
|---|---|---|
| Machine | nesrecomp cycle runtime | the recompiled 6502 and the PPU, 256x240, 60.0988 Hz, game logic normally every second frame |
| Scene capture | `src/rcr_scene.c`, hooks at `$ED0E` and `$DFE2` | copies each finished step: people, sprites, which sprite belongs to whom, tile banks, camera. Never writes to the machine |
| Compositor | `src/rcr_scene.c` | paints a 240-line ARGB picture in plain C: no flicker, motion between steps, widescreen |
| Bars and numbers | `src/rcr_hud.c` | painted into the same picture |
| Output | `cyc_sdl.c` | SDL renderer, OpenGL where a game asks for it (ours does) |
| CRT filter | `src/rcr_crt.c` | our own shaders in that OpenGL context, through the host's `draw_picture` |
| Menus | recomp-ui | ImGui on the SDL renderer, over the picture |

Everything is flattened to one picture in the compositor. **Before that point all the meaning is still there**: who, which tiles, where in the street.

### 1.2 The game is three-dimensional inside (measured)

River City Ransom keeps three separate coordinates for everybody, each with its own speed, and tests blows on all three.

| Axis | Memory (low, high; one byte per person 0-8) | Range seen |
|---|---|---|
| X, along the street | `$83`, `$8C` | 0 to the width of the place (256-1024) |
| Z, depth from the viewer | `$9E`, `$A7` | 48-137 for people in 35 places |
| Y, height above the ground | `$B9`, `$C2` | 0 on the ground, up to about 100, negative in a pit |

On the picture, a point is at column `X - camera` and line **`237 - Z - Y`**. So the original view is exactly a parallel (oblique) projection: no perspective, nobody gets smaller in the distance.

Checked on 15,395 logged steps across all places:

- 1,113 steps in the middle of a jump: depth changed in **none** of them.
- Somebody or something carried is at its carrier's depth in 91-100 % of steps, depending on who carries (pick-up and throw make the rest), and 16 or 32 higher.
- The game itself sorts people by depth, then height, before drawing (`$EFF6`).

Thrown people and objects use the same three axes and the same gravity (`$D649`).

### 1.3 The cartridge holds a 3D map of every place (measured)

This is the most important find. For each of the 35 places there is a list of boxes (`PRG $10000`, pointers at `$A822`, tested at `$A379`), 4 to 17 a place: top height, near and far depth, left and right edge, and how far each edge leans with depth. They include pits, ledges that carry you from above, slopes, and stacks of steps. `tools/street_boxes.py` lists them from your own ROM.

Drawn over the real screens of all 35 places, they sit on the walls, fences, benches, pipes, crates, stairs and river banks that are painted there.

How much of the street picture they explain, over all 35 places (74 screens of 256 columns):

| Seen | Share | Depth known? |
|---|---|---|
| Ground | 36.1 % | exactly |
| Fronts of boxes | 14.0 % | exactly |
| Tops of boxes | 1.6 % | exactly |
| House fronts and everything beyond them | 44.9 % | only where it starts; its layers are not in the game |
| Nothing (floors of pits, side edges) | 3.4 % | no |

### 1.4 What has to be made by hand

1. **Layers of the backdrop:** hedge, trees, houses, skyline, sky are one flat picture in the game. Somebody has to say which tiles are which and how far away. 74 screens, many built from the same tiles.
2. **What is not painted:** the console has one background layer. Behind a fence post or under an awning there is nothing. In the trial below 0.2 % of the picture is uncovered from one eye's position, about 1 % when the head moves 15 cm. Backdrop layers need their hidden parts continued.
3. **Walls painted in perspective:** side walls, stairs and the underpass are drawn slanted in the picture (places 05, 07, 08, 0B, 15, 16, 22 and others). They need slanted surfaces, or they look like cardboard.
4. **Materials and lights:** what is glass, water, metal, a lamp, a shop window.
5. **Shops, menus, title, ending:** no street, no depth. They stay flat on one plane unless designed one by one.

### 1.5 Limits worth knowing now

- The art stays 8-bit art. Better light, depth and materials make it look like a miniature stage; they do not add the hand-painted detail of a big-budget HD-2D game. That would take new art.
- Ordinary depth testing against the scenery would hide parts of people that the console shows. People must keep the original order against each other and the scenery in front of or behind them as the console had it, whatever the depth buffer says.
- The existing **Widescreen** option changes play a little (people also act at the wider edges). HD-2D must not switch it on by itself: with it off, play stays exactly the console's.

---

## 2. Recommended architecture

### 2.1 Graphics interface: stay with OpenGL

An own OpenGL 3.3 core context on the existing window, behind the host's `draw_picture` hook. SDL keeps its own context for the menus.

- Everything needed is in 3.3: off-screen HDR targets, shadow maps, instancing, several outputs.
- One renderer for Windows, macOS (stops at 4.1, no compute shaders) and Linux. Direct3D 12 or Vulkan would mean a second or third backend for a scene of a few thousand quads.
- SteamVR's OpenXR runtime accepts OpenGL. **Risk:** Blender met driver trouble on exactly this path (pink picture on AMD) and goes through Direct3D 11 as a way out. Plan: OpenGL binding first, and the same renderer handing its finished eye pictures to Direct3D 11 swapchains (`WGL_NV_DX_interop2`) if the user's card needs it.

To be proven first in phase 2: two contexts on one window, on all three systems.

### 2.2 Data flow

```
machine --hooks--> scene snapshot --> enhanced scene --> desktop view
 (one step)        people X,Y,Z        quads, lights      or left + right eye
                   sprites, palette    (rebuilt per place)
                   camera, place
```

- **Snapshot:** an immutable copy of what `rcr_scene.c` already captures, plus Y and Z kept apart (today they are added together). The last two are kept, so any refresh rate can show a moment between them. Three buffers, no locks held while drawing.
- **Nothing flows back.** HD-2D code may read the machine only in the existing hooks. It gets no access to the functions that write.
- **Both eyes draw the same snapshot.**

### 2.3 Projection

The stage is a box behind a window. A point's place **on the window** is the original one, `(X - camera, 237 - Z - Y)`. Its distance **behind** the window grows with depth only. Each point is then pushed back along the line from the neutral eye:

`P = E0 + (S - E0) * (1 + d / D)` with S the point on the window, d its depth behind it, D the viewing distance, E0 the neutral eye.

Consequences:

- From the neutral position the picture **is** the original composition, whatever the depth settings are. Nobody shrinks with distance.
- Any other eye position, left eye, right eye or a moved head, gives true parallax from ordinary off-axis projection with the runtime's own eye poses. No vertical disparity is added.
- "Diorama depth", "background depth" and so on only change d. The runtime's eye distance is never touched.
- The desktop view is the same with a small, optional drift of the eye.

With D = 1.5 m, a window 1.2 m wide, the street 35 cm deep and the skyline about 75 cm back, the eyes' angles differ by less than one degree between window and skyline, which is cautious.

**Trial (simulated, offline script, three places):** neutral view, 48, 92 and 2,011 dots of a 768x160 street differ from the original picture. All are parts of people: in the first two the scenery covered them (the rule in 1.5), in the third the recording had Y and Z added together, so people up on ledges were placed wrongly. The distance of the backdrop was one invented number per place.

### 2.4 Scenery from data

On entering a place: ground, box fronts, tops and sides from the cartridge's boxes; textures from the cartridge's tiles and the current palette; backdrop layers from our own description files. Unknown tiles fall back to the nearest known surface, so an undescribed place still works, only flatter.

Description files are text, one per place plus shared rules per tile set, read again when they change on disk (no rebuild): layer, distance, height, material, geometry (flat, box, slanted, leaves, water), casts/receives shadow, light, wind. **They contain numbers only, never tiles or pictures**, so they can be in this repository.

### 2.5 People

One upright plane per person, made of the sprites the game assembled, feet at (X, Z), lifted by Y. Dots stay whole: sampled at texel centres with edges smoothed only across the last screen pixel. The soft contact shadow stays on the surface below (the boxes say how high that is) and shrinks as Y grows. Light is a gentle tint on top of the original colours, with a floor on brightness. Order between people: the game's.

### 2.6 Light

Linear HDR target, one directional light with a soft shadow map, a handful of point lights, ambient occlusion worked out once per place, fog by depth, bloom, tone mapping tuned so that an evenly lit surface returns the original NES colour. Presets for time of day are text too. Depth of field and tilt-shift on the desktop only, off in VR.

### 2.7 VR

- OpenXR loader linked in, runtime looked for only when the VR mode is chosen. Modes A and B never touch it.
- A separate thread with its own context runs `xrWaitFrame` / `xrBeginFrame` / `xrEndFrame` at 90 or 120 Hz and draws the newest snapshots. The game keeps its own clock and its own controller input.
- World-anchored window, recentre by key and button, fade at the edges of the window, menus and bars on their own flat plane at the window.
- Window of the PC: one eye's picture as spectator view.
- Session lost, headset off, no runtime: back to mode B with a message, the game pauses and goes on.
- PSVR2 on a PC: 2000 x 2040 per eye, 90 or 120 Hz. Sony lists HDR, eye tracking and headset feedback as not available there, so none is used.

### 2.8 Reused, changed, new

| Reused as it is | Changed | New |
|---|---|---|
| machine, hooks, rules, achievements, netplay, saves, input, sound, launcher | `rcr_scene.c` (publish a snapshot with Y and Z apart), `rcr_hud.c` (draw to its own layer), `rcr_extras.c` (modes, settings) | `src/hd/`: snapshot, scene builder, renderer, lights, effects, VR, debug views |

Mode A stays the present code path, untouched.

Netplay compares a hash of the sources. `src/hd/` and the description files cannot change what the game does, so they stay out of that hash, and a player in VR can play one in mode A.

---

## 3. What can be tested where

| Question | How | State |
|---|---|---|
| Does HD-2D change the game? | the same recorded input with mode A and B, compare memory at every step | tools exist, to be run for every change |
| Does the picture line up? | neutral view against the original frame, dot by dot | trial done, see 2.3 |
| Does it draw? | software OpenGL here, real graphics drivers only on the user's PC | |
| Does the VR code build for Windows? | OpenXR loader 1.1.67 cross-built with MinGW | **compiled**; needs `-DWINAPI_PARTITION_SYSTEM=0` |
| Does a PC without VR cope? | small probe under Wine: the loader answers "runtime unavailable" | **simulated** |
| Does a session run without a headset? | Monado's simulated headset is found, but its sample crashes (OpenGL) or cannot start (Vulkan) on software graphics | needs our own small mock runtime |
| Comfort, scale, sharpness, SteamVR, frame rate | **only on the user's PC and PSVR2** | open |

Cost today: 1.25 ms per machine frame, scene capture included, on the 2-core development machine. At 120 Hz a VR frame has 8.3 ms, on another thread.

---

## 4. Plan

| Phase | Result | Done when |
|---|---|---|
| 2 | One place in full: geometry, people, light, shadows, air. Modes A and B in the settings | playable from start to the next street; memory identical to mode A; lines up with the original |
| 3 | Left and right eye side by side, red/cyan view, depth settings, debug views | the same snapshot in both eyes, no vertical difference |
| 4 | OpenXR, window in space, recentring, mirror, loss of session | runs on the mock runtime, **then on the user's PSVR2** |
| 5 | Light and material presets, live reload, guide for describing places | a second place made from description files alone |
| 6 | All 35 places, shops, menus, bosses, ending | every entrance toured in mode B without a fallback |
| 7 | Speed, quality presets, release | measured on the user's PC |

Proposed first place: **00, the street before CrossTown High.** Every new game begins there, and it has wall, gate, hedge, school, skyline, kerb and road. Second, as the hard case: **04**, with the stacked pipes, benches and trees.

## 5. Risks

1. **Hand work in phase 6.** 35 places is the bulk of the whole project. Rules shared per tile set keep it bearable.
2. **Hidden parts of the backdrop** show when the head moves far. Limits: a cautious depth, fading the edge, continued layers.
3. **SteamVR with OpenGL** on some cards. Way out in 2.1.
4. **No headset here.** Every VR build needs the user's eyes before it counts as working.

## 6. Open decisions

- Modes B on macOS and Linux as well (planned: yes), mode C on Windows only (planned: yes).

Settled: first place 00. The user has an RTX 5070; mode B must also be playable on a GTX 1060 or RX 580.

## 7. Log

- **Phase 2, after the user's first try** (RTX 5070, 3840 x 2160, High: **2.1 ms** a picture; full screen works; likes the look):
  - The console's black bars are back. Filling them with made-up scenery looked wrong to the user; it stays as an option, off. Only scenery stops at the bars: somebody jumping high still shows over them, as in the original.
  - Time of day and weather are a mod of their own (`weather`), off by default. Without it the light is `[plain]` in `lights.txt`: daylight, no clouds, leaves or weather, and the game's own sky colours line by line.
  - Automatic places: thin cracks in the ground and between neighbouring buildings closed. Lying surfaces are cut into strips of 8 lines (the way into the picture is not straight on the screen), and every building is a layer of its own. All 78 saved spots were scanned for holes: none.
- **Phase 2, first version:** renderer, description files, settings, author tools. What was checked:
  - *Game unaffected:* complete saved machine state (processor, memory, video, sound) compared every 30 frames over 900 frames of an automatic two-player fight: identical with HD-2D off, on (low) and on (medium, rain, strong depth).
  - *Original mode unaffected:* 40 pictures each in widescreen and 4:3, identical to 0.2.2.
  - *Every entrance:* all 73 toured with HD-2D on; no crash, every place drawn.
  - *Windows program under Wine:* draws the same scene; machine state identical with HD-2D on and off (300 frames).
  - *Shaders and OpenGL:* `tools/hd_test.c` draws a made-up street at every quality and light and checks for errors; GitHub runs it on Windows, macOS and Linux for every push to this branch. Passed on Windows and Linux (Mesa) and on an Intel Mac (Apple's OpenGL 4.1), all software drawing; the Apple Silicon job got no machine, so that system is unchecked.
  - *Window:* resizing wider and taller, 4:3, 16:9, 21:9, 1080p and 4K, F9, F10, pause menu, password screen (falls back to the normal picture).
  - *No pinholes* between surfaces at Low and High in place 00.
  - Not checked: full screen (the test machine has no window manager), any real graphics card, a long session.
- **Phase 1:** audit, coordinates and boxes measured in all places, projection tried offline, OpenXR loader built for Windows. Added `tools/street_boxes.py` and this file.

## 8. How it is built, and how to enhance a place

### 8.1 Files

| File | What |
|---|---|
| `src/rcr_scene.c` `publish*` | fills the snapshot `RcrHdScene` after each picture: street tiles, people with X, Z, Y apart, bars and words on their own layer |
| `src/hd/hd_place.c` | makes geometry from the cartridge's boxes and the description file |
| `src/hd/hd_gl.c` | draws it, in an OpenGL 3.3 core context of its own |
| `mods/preloaded/packages/rcr.hd2d/1.0.0/` | settings, `lights.txt`, `materials.txt`, `places/XX.txt`, shaders. All read from disk: nothing here needs a rebuild |

Order of drawing: shadow map, mirror image (wet ground only), scene in HDR (sky, street, people, dust), ambient occlusion, light in the air, glow, finish (blur, grading, bars and words).

**How a dot finds its place.** Every dot of the street moves only along the line of sight (Z + Y stays the same), so lines on the picture never shift. Sideways, things further back scroll less; "Depth when scrolling: None" switches that off and is exactly the console's layout. People are always drawn over the scenery, in the game's own order.

### 8.2 Author tools

Switch on **Author tools** in the HD-2D settings. Then:

- F10 steps through depth, normals, light alone, occlusion, layers, wireframe.
- The bottom line shows the graphics card's time per picture and the quality in use.
- Description files and shaders are read again about every three quarters of a second.

### 8.3 Describing a place

`tools/street_boxes.py` lists the boxes of a place. Make `places/XX.txt` (hexadecimal number). Columns are world X, lines are lines of the console's picture (street: 32-191).

| Command | Meaning |
|---|---|
| `light NAME` | the place's own time of day from `lights.txt`, used when "Each place its own" is chosen |
| `road Z` | a kerb and a road nearer than this depth (only seen with the black bars filled) |
| `lamp X Y Z R G B REACH` (Y: height) | a light that shines at dusk, at night and in rain |
| `front Z  X0 LINE0 X1 LINE1` | these dots stand upright at depth Z |
| `floor Y  X0 LINE0 X1 LINE1` | these dots lie flat at height Y |
| `sky X0 LINE0 X1 LINE1` | see-through to the sky |
| `paint X0 LINE0 X1 LINE1` | keeps the shape, changes the material |
| `copy X0 LINE0 X1 LINE1 TO_X TO_LINE [ACROSS DOWN]` | fills dots the console never showed with others of the same street, repeated ACROSS and DOWN times |

One rectangle a line. Options: `only=` and `not=` choose by colour number, `lift=` raises single colours, `thick=` depth of the edge, `rough=`, `name=` (one layer per name), `mat=` from `materials.txt`. Later lines win over earlier ones.

An undescribed place uses the boxes alone, daylight, and the painted sky as a backdrop.

## 9. Graphics cards

| | Low | Medium | High | Ultra |
|---|---|---|---|---|
| Edge smoothing | none | 2x | 4x | 8x |
| Shadow map | 1024 | 2048 | 2048 | 4096 |
| Drawn at | 75 % | 100 % | 100 % | 100 % |
| Occlusion, light in the air, reflections | no | yes | yes | yes, finer |

**Automatic** (default) starts at High and goes one step down whenever the card needs more than 11.5 ms a picture for a second and a half. It never goes up again by itself until the setting is changed or the game restarts.

Target for mode B: 60 pictures a second at 1080p on a GTX 1060 or RX 580. *Estimated*, **not measured** on those cards; the RTX 5070 needs 2.1 ms for four times as many dots (4K, High). The author tools show the real figure.

Mode C (VR) cannot run on those two cards: Sony's minimum for PSVR2 on a PC is a GTX 1650 or any newer NVIDIA card of the Turing generation or later, or a Radeon RX 5500 XT or RX 6500 XT or later; recommended RTX 3060 or RX 6600 XT.

## 10. Next steps

1. Phase 3: left and right eye from one snapshot, side by side and red/cyan, with real off-axis projection as in 2.3.
2. Known gaps in phase 2: F12 pictures save the flat picture, not the HD-2D one; no overlay view against the original (F9 switches instead); combat effects such as impact light are not started; with the CRT filter on, HD-2D wins in the street and the filter is used in menus.

## Sources

- Features of PSVR2 on PC: <https://www.playstation.com/en-gb/support/hardware/ps-vr2-console-pc-difference/>, <https://blog.playstation.com/?p=392612>, refresh rates: <https://uploadvr.com/playstation-vr2-pc-adapter-review>
- OpenXR extensions of SteamVR: <https://steamcommunity.com/app/250820/discussions/8/3121550424355682585/>
- Blender, SteamVR and OpenGL: <https://developer.blender.org/rBfe492d922d6d2f13bd04369c8a349c87e0b59233>
