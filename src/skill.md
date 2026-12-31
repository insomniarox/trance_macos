---
name: trance
description: Write, check, render and switch presets for Trance, the music visualizer for Linux and Windows. Use when asked to make or change a visualizer preset, to match the visualizer to a theme or a song, to render a preset to an image, or to control a running Trance (next preset, lock).
---

# Trance

Trance is a music visualizer. A preset is a JSON file: feedback settings that
bend last frame's picture, layers drawn on top (waves, bars, shapes, terrain,
wireframes, meshes, particles, vectors), and post effects. Any number can be
a formula of the music (`"1.02 + 0.05*bass_att"`).

Read the manual before writing a preset. It is the source of truth: every
setting, what it does and why, how settings behave together and the traps
they hold, and a preset built step by step. Start with section 4
(*Formulas*), 5 (*Code blocks*), the parts of 8 (*Layers*) for the layer
types you use, and 13 (*When it looks wrong*):

```sh
trance help manual
```

## Working on a preset

```sh
trance list --json                     # every preset (its file, color family, layers, ranges) and your lists
trance show "Neon Tunnel"              # a preset's JSON, to learn from
trance new "Night Drive" --from Horizon   # prints the new file's path
trance check "Night Drive" --json      # every problem, by setting
trance render "Night Drive" -o look.png --sheet 6 --seconds 8
```

- The user's presets are in `~/.config/trance/presets/`
  (`%LOCALAPPDATA%\trance\presets` on Windows). Built-in presets can't be
  changed; `new --from` copies one.
- Always run `check` after editing; it exits 1 on errors and names the
  setting (`layers.0.color`). Then `render` and look at the picture.
  `--sheet N` tiles N moments so motion is visible in one image, `--audio
  file` reacts to a real track, `--palette name` tries another palette.
- Prefer `palette(...)` and theme color names over fixed hex colors, so the
  preset follows the desktop theme.
- To make the layers of a preset move apart, give each a different range:
  `sub`, `low`, `lowmid`, `highmid`, `presence`, `air` (and `_att` for the
  smoothed ones) sit beside `bass`, `mid` and `treb`. `trance show Strata`
  and `trance show Clockwork` do this with one layer per range.
- `wireframe` and `mesh` layers are the things in three dimensions, and they
  read the sound differently from every other layer (even steps of pitch
  between `low` and `high`, no decibels), so they are the quickest way to
  make a preset that doesn't look or move like the rest. A wireframe shows
  the last few seconds as a sheet; a mesh is a solid the sound pushes out
  now. Sparks fly in the same space with `depth` over 0. Give `yaw` a formula
  such as `time*0.2` or it all reads as flat. `trance show Whitecaps` is the plain
  sheet, `trance show Scroll` morphs two forms, `trance show Ribbon` bends
  one with `point` code, and `trance show Borehole` puts the camera inside.
- For ground running to a horizon, set `pitch` to 0 and lay the sheet out
  in `point` code (`z = (1 - i)*20` brings the rows toward you). Draw hills
  from `travel`, not `time`, or the ground slides under them, and give it
  `"speed": "count*drive"` (`drive` in lengths of the sheet a second) so
  changing `rows` changes how fine the ground is, not how fast: `trance show
  Apogee`.
- To give each range of the sound a wireframe of its own, set its `low` and
  `high` to the range's Hz (sub 20-60, low 60-200, lowmid 200-600, highmid
  600-2000, presence 2000-6000, air 6000-16000) and drive its height or
  size with the matching `_att`. `trance show Terraces` and `trance show
  Moons` do it six times over.
- `add` layers (the default for waves, particles, terrain, wireframes, meshes
  and vectors) with a `decay` near 1 and a `zoom` above 1 pile up into flat
  patches at the full strength of their color.
  `render --json` reports `clipped`, the share of the picture at the top;
  over about 0.15 it reads as blown out. Lower `alpha` or `decay`, or give
  dense layers `"blend": "max"`, which never grows past the layer's color.
- `render --json` also reports `ms`, the middle frame's drawing time, and
  `vertices`, how much is drawn a frame. The built-in presets stay under
  about 65000 vertices and take 2 to 11 ms a frame at 1920x1080 on a laptop's
  integrated graphics. Vertices add up fastest in shapes with many copies,
  many sides and a border; shapes far larger than the screen cost time
  without vertices, so watch `ms` too.
- The best presets combine the parts: a flow in `pixel`, a `background`, a
  wave or bars, particles born on them (`"emit": "wave"`) that ride the flow
  (`"flow": 1`), and one palette coloring all of it. `trance show Tidewater`
  and `trance show "Ember Drift"` are short examples.
- `render A --then B --seconds 10 --sheet 12` shows how two presets change
  over: the change begins halfway and takes 4 seconds.
- `frame` code runs once a frame, and screens run at 60 to 240 frames a
  second. Step a value by `dt` (`spin = spin + dt*(0.2 + bass_att)`) and
  ease or decay one by a power of it (`peak = max(peak*pow(0.9, 60*dt),
  beat)`), or the preset runs four times as fast at 240 Hz; `render --fps
  240` shows it.
- For picture frames, give a `shape` `"sides": 4`, `"radius":
  1.38`, `"stretch": 1`, `"alpha": 0` and an outline, last among the layers,
  with a `zoom` just under 1: the outline is pulled in, frame inside frame.
  `sharpen` and `lightFlow` work on the trail itself: `trance show Lacework`
  and `trance show Marbling`; `trance show Proscenium` has the frames.
- For full, shining pictures, fill the screen and light it: a
  `decay` of 0.99 or 1 with `"drain": 0.004` so trails still end at black,
  a warp or light flow for soft gradients, and `"relief": 0.8` in `post`,
  which lights the picture as a surface (metal, lacquer, wet glass).
  `"edges"` below 0 draws dark veins on a bright picture, above 0 bright
  outlines. `trance show Patina`, `trance show Enamel` (with the banded
  `lacquer` palette under `colorize`) and `trance show Venation`.

## Steering a running Trance

```sh
trance next | previous | random
trance preset "Night Drive"
trance mashup          # a new preset from parts of others
trance lock            # hold the current preset, or release it
trance current         # the preset it shows; --json: {preset, source, locked}
trance sources         # what there is to listen to
trance source Spotify  # follow one application's sound only (or: system, microphone, demo)
trance quit            # close it
trance version         # this trance's version and the running window's
```

These reach the open window. While it has unsaved changes to the preset it shows,
the ones that change preset, and quit, refuse and say so rather than throw them away.
