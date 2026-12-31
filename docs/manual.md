# Making effects for Trance

An effect in Trance is a **preset**: one JSON file that says how the picture
moves, what is drawn on it, and how it is finished. This manual explains
every setting a preset can have, what it does, and why it is there, and then
builds a preset from nothing.

Every setting has two names. The **editor name** is what the preset editor
shows (`E` in the window); resting the pointer on it gives a short
explanation. The **file name** is what goes in the JSON and never changes.
Both are given throughout.

Contents:

1. [How a picture is made](#1-how-a-picture-is-made)
2. [Where to work](#2-where-to-work)
3. [Listening to the music](#3-listening-to-the-music)
4. [Formulas](#4-formulas)
5. [Code blocks](#5-code-blocks)
6. [Where things are on screen](#6-where-things-are-on-screen)
7. [Motion: the feedback settings](#7-motion-the-feedback-settings)
8. [Layers](#8-layers)
9. [Colors and palettes](#9-colors-and-palettes)
10. [Background](#10-background)
11. [Finish: the post settings](#11-finish-the-post-settings)
12. [Building one from nothing](#12-building-one-from-nothing)
13. [When it looks wrong](#13-when-it-looks-wrong)

## 1. How a picture is made

Trance never draws a frame from scratch. Sixty times a second it does four
things, in this order:

1. **It listens.** The sound is measured: how loud each range of it is,
   whether a beat just landed, and the shape of the waveform.
2. **It bends the last frame.** The picture that was on screen a moment ago
   is zoomed, turned, slid and faded a little. This is the *feedback* step,
   and it is where all the motion comes from.
3. **It draws the layers on top**, in the order they are listed: waves,
   bars, shapes, a terrain, a wireframe, a mesh, particles, vectors.
4. **It finishes the picture** on its way to the screen: mirrors, glow,
   color changes, and a background wherever the picture is dark.

Step 2 is the idea everything else rests on. Because each frame starts from
the one before, anything a layer draws is still there next frame, moved a
little and a little dimmer. Draw a single dot with a zoom above 1 and you
get a line streaming outward. Add a slight rotation and the line curls into
a spiral. Raise the decay and the spiral lasts longer. A layer only has to
say *where the new light goes*; the feedback decides *what happens to it
afterwards*.

So a preset has three parts that do different jobs:

| Part | In the file | Its job |
|---|---|---|
| Motion | `feedback`, and the `pixel` code | What happens to light already on screen |
| Layers | `layers`, and the `init` and `frame` code | Where new light is put each frame, and the numbers of your own it is worked out from |
| Look | `palette`, `background`, `post`, and the `shade` code | The colors, and the finish |

A preset is at its best when the three work on each other: a wave gives
particles somewhere to be born, the motion carries the particles along with
the picture, and one palette colors all of it.

## 2. Where to work

**In the window.** `E` opens the editor on the preset that is showing. Its
tabs are the three parts above, plus the whole file as JSON. Every change
shows at once and nothing is written until you save. What you type in a box is
applied when you leave it or press Enter, code and JSON a moment after you
stop typing; Esc puts back what was there. JSON with a mistake in it stays as
you typed it while the preset runs on, and has to be put right, or undone,
before the preset can be saved. Saving one of your presets under a name you
have changed in the Name box renames it; Save as (`Ctrl+Shift+S`) leaves it as
it was and saves a copy. A preset pasted over it in the JSON tab, under a name
of its own, is saved beside it. A new preset (`Ctrl+N`) opens on that tab
with its text selected, ready for one copied elsewhere; right-click a preset in
the list to copy it. None of these writes over another of your
presets, and a file changed
on disk since you opened it is written over only if you save twice. A setting with a
bar beside its name has been changed since the last save; a dot on a tab, a
layer or a code box says something inside it has.
Double-click a name to put that setting back to its default. Problems are
listed at the foot of the editor, each with where it is, and clicking one
goes there. A name in red has an error, which stops the preset loading; in
yellow, a warning, which loads but probably isn't what you meant. A layer
with either shows a mark beside its name. In code of more than one line, an
error says which line.

**In a file.** Your presets are in `~/.config/trance/presets/`
(`%LOCALAPPDATA%\trance\presets` on Windows), one `.json` each. Built-in
presets can't be changed, but saving one makes your own copy under the same
name, which shows in its place (marked with the person icon in the list,
whose tip says it is your copy) until you delete it and the built-in comes
back.

**From the command line**, which is the quickest way to see what a change
did without waiting for the music:

```sh
trance new "Night Drive"                 # start one (add --from Strata to copy)
trance show Strata                       # print a preset, to learn from
trance check "Night Drive"               # every problem, by setting
trance render "Night Drive" -o look.png --sheet 6 --seconds 8
```

`render --sheet 6` tiles six moments into one picture, so motion shows in a
still. `--audio song.mp3` renders against real music instead of the built-in
test loop. To see it move for real, `--frames dir --start 4` writes every
frame after the first four seconds as `dir/00001.png` and on, and
`ffmpeg -framerate 60 -i dir/%05d.png look.mp4` makes a video of them. The
sound still starts at 0, so with `--audio song.mp3` start the song four
seconds in as well, or the picture runs four seconds behind it:
`ffmpeg -framerate 60 -i dir/%05d.png -ss 4 -i song.mp3 -shortest look.mp4`.

In a script, note that `trance check` writes its errors to standard error, so
a search through them needs `2>&1`.

The smallest preset that does something:

```json
{
  "name": "First",
  "feedback": { "decay": 0.95, "zoom": 1.02 },
  "layers": [ { "type": "wave", "shape": "circle" } ]
}
```

Anything left out takes its default, so a preset only needs to say what is
different about it.

## 3. Listening to the music

These are the numbers a preset can read. Each is recomputed every frame.

| Name | What it is |
|---|---|
| `bass` `mid` `treb` | How loud the low, middle and high thirds of the sound are |
| `vol` | The three together |
| `sub` | 20–60 Hz: rumble, the bottom of a kick |
| `low` | 60–200 Hz: the kick and the bass line |
| `lowmid` | 200–600 Hz: warmth, low strings, toms |
| `highmid` | 600–2000 Hz: voices and leads |
| `presence` | 2000–6000 Hz: snares, the bite of a guitar |
| `air` | 6000–16000 Hz: cymbals and hiss |
| `beat` | Jumps to 1 when a beat lands and falls back to 0 in about half a second |
| `beats` | How many beats there have been |

Every loudness has a smoothed twin with `_att` on the end: `bass_att`,
`sub_att`, `air_att` and so on.

**What the numbers mean.** A loudness is not a volume. It is how loud that
range is *compared with its own average over the last few seconds*. So **1 is
normal**, 2 is a hard hit, 0 is silence, and the same preset reacts alike to
a quiet track and a loud one. It also means that a quiet passage reads 1 again
once it has gone on for some ten seconds: a loudness tells a hit from what is
around it, not a verse from a chorus. This is why nearly every formula in a
preset has the shape

```
resting value + how much it moves * loudness
```

for example `"zoom": "1.01 + 0.02*bass_att"`: a zoom of 1.03 on an ordinary
bar, a little more on a hit, 1.01 in a pause.

**When the music stops.** Every loudness falls to 0, and motion that is only
multiplied by one falls to 0 with it: the picture freezes, or goes empty. It is
easy to miss, because a preset is always tried with music on. A resting value
is the first cure. Where that leaves too little moving, add a slow
swell that is there only in silence:

```json
"frame": "idle = idle + (below(vol_att, 0.05) - idle)*min(1, dt*(vol_att < 0.05 ? 1.2 : 8))\nlow_s = min(low_att, 2) + idle*(0.45 + 0.45*sin(time*0.9))\nair_s = min(air_att, 2) + idle*(0.45 + 0.45*sin(time*0.9 - 2))"
```

`idle` climbs to 1 within a few seconds of silence and drops as soon as the
sound is back, and at 0 it adds nothing, so with music playing the picture is
the one you made. The layers then read `low_s` and `air_s` instead of the
loudness; give each range its own delay (the `- 2`) and the swell passes from
one to the next. A quiet passage is not silence and doesn't set it off. To see
it, pause the music and wait a few seconds, or render against a file that ends
in silence with `--audio`.

**Plain or smoothed.** The plain ones (`bass`) jump: use them for things
that should flash, such as brightness or thickness. The smoothed ones
(`bass_att`) glide: use them for things that should move, such as size,
position and speed. Motion driven by a plain loudness jitters.

**Six ranges or three.** `bass`, `mid` and `treb` are wide and always have
something in them. The six narrow ranges tell the instruments apart, which
is what lets each layer of a preset move to a different part of the music.
A narrow range can be empty for a while and then leap when something sounds
in it, so cap it where a leap would look wrong: `min(air_att, 2)`.

**On the beat.** `beat` is the simplest way to make something happen in
time: `"rate": "50 + 1500*beat"` bursts particles on every beat, and
`above(beat, 0.9)` is true for a frame or two right as it lands.

## 4. Formulas

**Any number in a preset may be a formula in quotes instead.** `0.3` is a
fixed size; `"0.3 + 0.1*bass_att"` is a size that breathes. A formula is
worked out again every frame. It works out its own setting and nothing
else: it can't set a variable (`check` says `A box works out one value and
sets nothing`, and the preset doesn't load), and it holds one formula, not
several split by `;`. A value several formulas share is worked out once in
`frame` ([section 5](#5-code-blocks)).

Besides the music, a formula can read:

| Name | What it is |
|---|---|
| `time` | Seconds since the preset started (a preset left running for 18 hours starts again from 0) |
| `dt` | Seconds since the last frame (about 0.0167) |
| `frame` `fps` | Frames since the preset started, and frames a second |
| `aspect` | The screen's width divided by its height (1.78 on a wide screen) |
| `progress` | 0 to 1 through the time before the next automatic preset change |
| `pi` `tau` | 3.14159…, 6.28318… |

Arithmetic is `+ - * / %` and `^` for powers. Comparisons (`<`, `>`, `==`)
give 1 or 0, `&&` `||` `!` combine them, and `condition ? a : b` chooses.
Dividing by zero gives 0 rather than an error. A statement can chain up to
256 operations, as a long sum does. What runs out first when parts go inside
one another is the room a formula has for values waiting on the rest of
their operation: 48, where each operation still waiting takes one and a
`? :` or `if()` two. So a chain of choices, `k == 0 ? a : k == 1 ? b : …`,
holds 22 (`choose(k, a, b, …)` says the same and holds 64), a nest that opens on the right, `min(a, min(b, …))` or
`(a + (b + …))`, 45, and one that opens on the left, `min(min(a, b), c)`,
64, as deep as brackets and functions may go at all. Past it, check says "Expression is nested too deeply"; work part
of it out in frame instead. One formula or block of
code holds up to 2048 numbers, names and operations in all, and the check says
so if one goes past. Only a `shade` that draws a whole scene comes near it:
work out in `frame` whatever is the same for every pixel, and when it draws
several things alike, find which one the pixel is on first and color it once.

Functions:

| | |
|---|---|
| `sin cos tan asin acos atan atan2(y, x)` | Trigonometry, in radians |
| `abs sign floor ceil fract int sqrt sqr exp log pow(x, y)` | The usual |
| `min(a, b) max(a, b) clamp(x, low, high) mod(x, y)` | Limits and wrapping |
| `mix(a, b, t)` | From `a` to `b` as `t` goes 0 to 1 |
| `step(edge, x)` `smoothstep(a, b, x)` | A hard and a soft switch from 0 to 1 |
| `if(c, a, b) above(a, b) below(a, b) equal(a, b)` | Choosing, and comparing |
| `choose(n, a, b, c, …)` | The one numbered `n`, from 0 and up to 64 of them: below 1 it is `a`, below 2 `b`, and past the end the last |
| `band(a, b) bor(a, b) bnot(a)` | And, or, not |
| `rand()` `rand(n)` | A random number from 0 to 1, or 0 to `n`, new each time |
| `noise(x)` `noise(x, y)` | A smooth random number from 0 to 1: nearby inputs give nearby results |
| `length(x, y)` | Distance from the middle |
| `palette_r(x)` `palette_g(x)` `palette_b(x)` | How much red, green and blue the [palette](#9-colors-and-palettes) has at `x`, each from 0 to 1 |
| `tri(x)` | A triangle wave |

Three shapes of formula cover most of what presets do:

- **Breathing:** `rest + amount*loudness`.
- **Swaying:** `amount*sin(time*speed)`. A slow sine on a rotation or a
  position keeps a picture from ever standing still.
- **Travelling:** `fract(time*speed)` runs from 0 to 1 again and again, for
  rings that keep spreading or anything that loops.

## 5. Code blocks

A formula gives one setting a value. A code block is several statements,
one to a line (or separated by `;`), and it can make **variables of your
own** that every later formula can read. There are four, each a top-level
entry in the file. A preset may have up to 384 variables of its own, across
all its code and its layers'; past that, check reports "Too many variables".

| Block | Runs | Reads | May change |
|---|---|---|---|
| `init` | Once, when the preset starts | | Your own variables |
| `frame` | Every frame, after the Motion boxes and before anything is drawn | Everything in sections 3 and 4 | Your own variables, and any Motion setting but Edge |
| `pixel` | For every pixel of the feedback step | `x` `y` `rad` `ang`, and everything else as `frame` leaves it | Flow: `zoom` `zoomexp` `rot` `cx` `cy` `dx` `dy` `warp` `warpScale` `sx` `sy` `lightFlow` `rippleFlow`; Trail: `decay` `blur` `drain` `sharpen` `hueshift` `colorFade`; and `x` `y` |
| `shade` | For every pixel on the way to the screen | `x` `y` `rad` `ang` `lum`, and everything else as the layers leave it | `r` `g` `b` |

**Where a variable lives.** A name that `init` or `frame` gives a value is
the preset's own: it keeps its value from frame to frame, and every formula
and every code block can read it, the `pixel` and `shade` code and each
layer's point code included. A name that only per-pixel or per-point code
makes (`pixel`, `shade`, or a layer's point, bar or copy code) is scratch: it
holds a value for that one pixel or point while the code runs, and nothing
else should read it. Nothing else sees a name the `pixel` or `shade` code
makes. A layer's code works on the preset's own names, so elsewhere a name
it makes holds whatever some other point left there; the layer's own color
is worked out before its code, so even the color sees the point before.
`check` warns when something else reads one. To carry a value from point to point on purpose,
such as a running total along a wave, give it a value in `frame` first:
`sum = 0` there, and `sum = sum + v` in the point code.

In the editor, `init` and `frame` are at the top of the **Layers** tab, as
the layers read most of what they make; `pixel` is at the end of Flow on the
**Motion** tab, and `shade` is on the **Look** tab, before Background.

**How variables flow.** Each frame is worked out in one order, which the
editor's tabs follow, but for `pixel` (on Motion) and `shade` (on Look):

1. `init`, on the first frame only.
2. The **Motion** boxes. All of them read the variables as the last frame
   left them, so a box that reads another's setting (`zoom` in Rotation's
   box) gets last frame's value, whatever order the rows are in.
3. `frame`. It reads this frame's Motion values and may change them:
   `zoom = zoom + 0.02*bass_att` starts from the Zoom box. One it sets
   without reading (`zoom = 1.05`) throws its box away, and `check` says so
   on the box's row.
4. The **Look** and **Background** boxes.
5. `pixel`, for every pixel of the feedback step.
6. The **layers**, top to bottom: each layer's boxes, then its code, point
   by point.
7. `shade`, for every pixel on the way to the screen, after the layers.

Three rules follow from it:

- **Code makes variables; boxes use them.** A box works out its setting and
  sets nothing.
- **A value boxes share is made in `frame`.** The Motion boxes read it a
  frame late (a sixtieth of a second, which doesn't show); everything after
  `frame` reads it as `frame` left it, unless a layer's code changes it on
  the way, as a running total such as `sum` above does.
- **Only the Motion settings can be set from code**: from `frame` for the
  whole frame, or from `pixel` for one pixel. A Look, Background or layer
  setting is set only in its box. `bloom = 3` in `frame` makes a variable
  called `bloom`, and `alpha` in a shape's copy code one called `alpha` (a
  copy's opacity there is `a`). `check` warns about a variable that is set
  and never read, which is how both show up.

**Every route a value can take.** Governor and Tally are built to use all
of them; `trance show Governor` prints one to read beside this table.

| | Route | In Governor | In Tally |
|---|---|---|---|
| 1 | A value `init` gives, read everywhere | `seed`, `spin` | `petals` (the petals' Copies, and the `pixel` code), `ph` |
| 2 | A value `frame` builds up from frame to frame, by `dt` | `speed`, `spin`, `reach`, `kick`, `strain` | `score`, `turn`, `flash`, `level` |
| 3 | A `frame` value read by a Motion box, a frame late | Zoom reads `throttle` | Rotation reads `flash` |
| 4 | A Motion box reading another Motion setting, as the last frame left it | Rotation reads `zoom` | Rotation reads `zoom` |
| 5 | `frame` starting from a Motion box | `zoom = zoom + 0.015*kick` | `rot = rot + …` |
| 6 | `frame` reading this frame's Motion value into a variable | `tilt = 40*rot`, the mesh's Roll | `lean = 10*(1 - zoom)`, the pond's Tip |
| 7 | `frame` setting a Motion setting the file gives no value, so its row stays at the default | `zoomexp` | `hueshift` |
| 8 | A `frame` value read by a Look box | Bloom, Colorize, Relief | Bloom, Color fringe |
| 9 | A `frame` value read by a Background box | Brightness, Speed | Brightness, Speed, Palette start |
| 10 | `pixel` changing Motion settings and `x`, `y` place by place, with names of its own | `ring`, into `rot`, `x` and `y` | `d`, into `zoom`; and `x` |
| 11 | The `pixel` flow carrying particles and vectors | The sparks ride it; the strokes draw it | The sparks ride it |
| 12 | A `frame` value read by a layer's box | The bars' Radius reads `reach`, the mesh's Turn `spin` | The pond's Turn reads `turn`, its Height `last` |
| 13 | A `frame` value read by point code | The ring and the arms read `spin` and `reach` | The spiral reads `turn` and `ph` |
| 14 | A running total in point, bar or copy code, set to 0 in `frame` | The bars add up `load`, the mesh `peak`, the weights `glow` | The spiral adds up `acc`, the marks `marks`, the pond `rim`, the petals `pile` |
| 15 | A total read by a later layer's box | The ring's Thickness reads `load` | The marks' Radius reads `acc`, the petals' Copies `marks`, the spiral's Thickness `rim` |
| 16 | A total read by a later layer's point code | The ring reads `peak`, from the mesh | The petals read `acc` |
| 17 | A shape's boxes worked out copy by copy | The weights' X, Y and Size, by `n` and `v` | The petals' Angle and Size |
| 18 | A copy reading what the copy before it left | The second weight sees the first's `glow` | Each petal sits past the one before (`pile`) |
| 19 | A total read by `shade` | `glow` | `acc`, `marks`, `rim` |
| 20 | A total read by the next frame's Motion boxes, before `frame` sets it to 0 | Warp reads `load` | Zoom reads `acc` |
| 21 | A total read by the next frame's `frame`, before it sets it to 0 | `strain`, from `load` | `last = acc`, and from it `score`, the pond and the stars |
| 22 | Particles born on earlier layers | On the mesh's corners and the waves | On the spiral and the pond |
| 23 | A color formula reading a value | | `palette(t + 0.002*score)` and the pond's, the sparks' |

Lagger and Crusher use all of them again, with every layer type in one
preset, and lean on four more habits worth copying:

- **A chain of followers is a delay line.** Lagger's `frame` has
  `x1 = x1 + (x0 - x1)*ease`, then `x2` after `x1`, down to `x9`, and the same
  for `y` and for the loudness. `x9` is where the head was a moment ago, and
  a layer placed there plays what the head heard then.
- **A shape's outline and picture are worked out after its copy code.** So
  Outline opacity, Outline width, Picture zoom and Picture angle can read
  what the code has just found for that copy: the picture in each of Lagger's
  lenses shrinks with `link`, the gap to the lens before. Give the name a
  value in `frame` as well, or `check` takes it for a mistake.
- **`pixel` and `shade` can follow a layer.** Both read the same `x9` and
  `y9` the layer is placed by, so a whirlpool or a lamp moves with it.
- **A regulator needs no clock.** In Crusher the bass raises `pressure`, a
  beat that finds it high enough sets `slam`, and `slam` empties it again. How
  often the press comes down is then the music's doing. Under `frame` below,
  the same idea takes a scene through several stages.

**`init`** gives variables their starting values. Roll them with `rand()`
and the preset is a little different every time it comes round:

```json
"init": "ka = 2 + rand(3)\nph = rand(6)"
```

Then read them where the variety should show, as in `pixel`:
`rot = 0.01*sin(rad*ka + ph)`. A variable nothing reads does nothing, and
`check` warns about it.

`trance render` rolls the same numbers every time, so that two renders can be
compared. One unlucky roll therefore never shows in it: write a few other
numbers in place of `rand()` and render those too.

**`frame`** is where a preset keeps things that build up over time. The
most useful line in the whole format is an accumulator:

```json
"frame": "spin = spin + dt*(0.2 + 0.8*bass_att)"
```

`spin` now turns faster when the bass is loud and never jumps backwards,
which `time*bass_att` would. Use it as an angle, a phase, or a position. A
variable that is read before it is ever assigned starts at 0. `frame` runs
after the Motion boxes, so it may change a feedback setting (`zoom = 1.05`),
and a variable made in `frame` is ready for every layer. It changes one
whether you meant it or not: a variable called `sy`, `cx` or `decay` *is* that
setting, so a sun's height kept in `sy` squashes the trail. Give your own
variables names the feedback table doesn't use. Three kinds of name don't keep
what `init` or `frame` puts in them, and `check` says so: the music and clock
names (`mid`, `low`, `vol`, `beat`, `progress` and the rest of section 3),
which are set anew every frame, so `mid = mid + dt` never builds up, though
`bass = 0.5*bass` does scale it for the rest of the frame; the point names
(`t` `i` `v` `v2` `n` `count` `x` `y` `z` `r` `g` `b` `a` `radius` `angle`
`size` `r2` `g2` `b2` `a2` `travel`), which every layer sets again for each
point, and a feedback setting set in `init`, which is worked out again every
frame.

**A scene that evolves** is a small *state machine* in `frame`: the preset
remembers which stage it is in, and the music moves it to the next one. It
takes four steps:

```json
"init": "balls = 3",
"frame": "fill = min(fill + dt*0.15*min(vol_att, 2), 1.2)\ngo = above(beat, 0.85)*above(fill, 1)\nfill = fill*(1 - go)\nballs = go > 0.5 ? (balls < 7 ? balls + 2 : 3) : balls\nshown = shown + (balls - shown)*min(1, dt*3)"
```

1. **A tank fills.** `fill` grows with the loudness, in about seven seconds
   at an ordinary level.
2. **An event empties it.** `go` is 1 when a hard beat finds the tank full.
   A beat stays high for several frames, but the first of them empties the
   tank, so the event happens once.
3. **The stage changes.** `balls` goes 3, 5, 7 and back to 3, and holds its
   value in between.
4. **The picture glides there.** `shown` eases after `balls`, so nothing
   jumps. Read `balls` where a whole number is wanted, such as a shape's
   Copies, and `shown` everywhere else.

Let the layers, `pixel`, `shade` and the Look boxes all read those few names,
`fill` as well, and the whole scene builds up and turns together. For a stage
that lasts, such as a storm, use two limits and drain the tank while it is on:

```json
"frame": "brew = brew + dt*(storm > 0.5 ? -0.1 : 0.03*min(vol_att, 2))\nstorm = brew > 1 ? 1 : brew < 0.05 ? 0 : storm"
```

With one limit it would flicker on and off there. A tank only the music fills
waits in silence; add a small constant if the scene should move on anyway. The
story starts over whenever the preset is chosen. The **State machine** filter
in the preset list finds the presets made this way, and yours too: it looks in
`frame` for a tank that fills by `dt` and is tested against a limit that
decides what becomes of it. A glide that is faster up than down
(`e = e + (h - e)*min(1, dt*(h > e ? 20 : 5))`) is none: it is compared with
where it is going, not with a limit. To see every stage, render a
long run: `trance render my.json --seconds 60 --sheet 12`.

**`pixel`** makes the motion different in different places. It runs on the
graphics card for every pixel, with `rad` the distance from the middle and
`ang` the angle. Two shapes cover most flows:

```json
"pixel": "dx = 0.005*sin(y*4 + time)"
```
is a *current*: each height slides sideways by its own amount.

```json
"pixel": "rot = 0.02*sin(rad*5 - time)"
```
is a *whirlpool*: rings at different distances turn different ways.

The pixel code also runs on the processor wherever something rides the
flow: once for every `vectors` stroke and once for every particle with
`flow` above 0, every frame. A long pixel code under thousands of riding
sparks costs real time; when such a preset is slow, look at its vectors and
its `flow` particles first.

**`shade`** recolors the finished picture, pixel by pixel: `lum` is how
bright the pixel is, and `r` `g` `b` are yours to change.
It sees only the colors, not what drew them: the black a `solid` wireframe
or mesh fills itself with is the same black as empty sky. A sky painted in
`shade` by adding light where the picture is dark therefore shows through
solid forms; keep them below that sky, or draw the sky as a layer before
them, which they then hide. A smooth band of color, such as the stripes
across a setting sun, is also best painted here over a plain disc: drawn as
rows of lines it steps at the edges and flickers as the rows change.

Flat pieces with hard edges, such as leaded glass, are drawn here too: work
out how far the pixel is from the nearest edge, make it dark where that is
close to 0, and give the rest a color by a fixed random number of the piece's
own. Fold the angle first, `th = ang - k*sec` with
`k = floor(ang/sec + 0.5)`, and one petal becomes a whole rose; Cathedral
Glass is made this way, with no more than the bars and the dust as layers.

The bloom and everything under Color are already in what it sees. A mask that
looks for one exact color therefore breaks as soon as something beside it
glows; work the mask out from `x` and `y` instead.

A solid shape can be drawn here by following each pixel's line of sight in
steps, but at about 15 steps the block is full (2048 numbers, names and
operations), which leaves tall thin shapes stepped like stacked coins. If the
shape stands in rows, look only where the line of sight passes each row's
crest, then halve the last gap until it is close enough: fewer steps, and a
sharp edge.

```json
"shade": "r = r*(1 + 0.3*sin(rad*8 - time))"
```

**Keep big numbers out of `pixel` and `shade`.** Work out whatever moves or
builds up in `frame`, keep it small there, and let `pixel` and `shade` read
that. Those two run on the graphics card, which counts with about seven digits
where `frame` has sixteen, and an Intel card's `sin` and `cos` return nonsense
once the angle passes about 100,000. A preset held for hours, as a wallpaper
can be, gets there: `sin(rad*5 - time*4)` in seven hours, and a phase that
grows by 46 a second in 37 minutes. Then the picture tears into stripes.

`mod` keeps a value small, and nothing jumps as long as it goes back by whole
turns of everything that reads it:

```json
"frame": "spin = mod(spin + dt*(0.2 + 0.8*bass_att), tau)"
```

- **`tau` fits** where `spin` is read as it is or times a whole number:
  `sin(ang + spin)`, `cos(spin*3)`, a layer's Angle.
- **A fraction needs more turns.** `sin(spin*0.5)` needs `4*pi`, and
  `sin(spin*0.8)` needs `10*pi`: the number times the fraction has to come out
  at a whole number of `tau`.
- **`noise(spin)` never comes round**, and a palette place does so every 1. If
  something reads `spin` that way, let it run on, and give the card a copy of
  its own: `turned = mod(spin, tau)`.
- **A speed that differs from pixel to pixel**, as each twinkling star has its
  own, can't be made small in `frame`. Put the `mod` round it on the spot:
  `sin(mod(time*(1 + 3*own), tau))`.

`time` itself is fine there at an ordinary pace: up to `time*1.5` it starts
again from 0 before it gets that far.

## 6. Where things are on screen

The middle of the screen is (0, 0). `y` runs from -1 at the bottom to 1 at
the top. `x` runs from `-aspect` on the left to `aspect` on the right, about
±1.78 on a wide screen, so one unit is the same length both ways and a
circle is always round. Write `x` as a share of `aspect` (`0.8*aspect`) when
something should keep to the edge on any screen.

Angles are in radians, counter-clockwise, with 0 pointing right: 1.57 is
up, 3.14 is a half turn, 6.28 a whole one.

Sizes given in pixels (thickness, particle size, outline width) are for a
screen 1080 lines tall and scale with the window.

## 7. Motion: the feedback settings

These are in `"feedback": { … }`, on the editor's **Motion** tab. They say
what happens to the last frame before the new one is drawn on it. Motion
values are per frame at 60 frames a second; Trance adjusts them at other
rates, so a preset moves the same on any screen.

The editor shows them under two headings, in the order they are applied.
Under **Flow**, the `pixel` code, then zoom, stretch, rotation, slide, warp,
light flow and ripple flow decide *where* each pixel is copied from; under
**Trail**, blur, sharpen, hue drift, color fade, decay and drain decide *how
it looks* when it gets there. Inside a heading the settings presets change most come first, and
the `pixel` box sits at the end of Flow, although it runs first.

The *where* part, the `pixel` code with zoom, zoom curve, stretch,
rotation, center, slide and warp, is the preset's **flow field**: how the
picture moves, where each point of it is carried every frame. Trance works
it out backwards, as where each pixel's light comes from, which is the same
motion read the other way: with a zoom above 1 each pixel takes its light
from a little nearer the middle, so the picture streams outward. `edge`
says what is taken from past the screen. The flow field moves only places;
the colors are what it carries, which is why a zoom over a black screen
shows nothing until something is drawn. Particles that ride the flow and
`vectors` strokes follow the same flow field, worked out at their own
points. Light flow and ripple flow are the exceptions: they read the
picture's own light, or the waves drawing makes in it, to decide where to
move it, so they are not part of the flow field, and particles and vectors
don't follow them.

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| **Flow** | | | | |
| Zoom | `zoom` | 1 | 0.8 to 1.2 | Above 1 grows the last frame, so everything streams outward. Below 1 shrinks it, so everything falls into the middle |
| Zoom curve | `zoomexp` | 1 | 0.25 to 4 | Above 1 zooms the edges more than the middle; below 1 the middle more than the edges |
| Rotation | `rot` | 0 | -0.2 to 0.2 | Turns the last frame, in radians per frame |
| Center X, Center Y | `cx` `cy` | 0 | -1 to 1 | The point zoom and rotation work around |
| Slide X, Slide Y | `dx` `dy` | 0 | -0.05 to 0.05 | Slides the last frame: positive X drifts right, positive Y drifts up |
| Warp | `warp` | 0 | 0 to 5 | A slow liquid wobble over the whole picture |
| Warp size | `warpScale` | 1 | 0.1 to 5 | How broad the wobble's swells are |
| Warp speed | `warpSpeed` | 1 | 0 to 5 | How fast the wobble moves |
| Stretch X, Stretch Y | `sx` `sy` | 1 | 0.8 to 1.2 | Stretches the last frame wider or taller (above 1) or squeezes it (below 1) |
| Light flow | `lightFlow` | 0 | -0.01 to 0.01 | Stirs the trail along the contours of its own light |
| Ripple flow | `rippleFlow` | 0 | -0.02 to 0.02 | Carries the trail along the waves that drawing makes |
| Edge | `edge` | `wrap` | | What lies past the screen: `wrap`, `mirror`, `clamp` or `black` |
| **Trail** | | | | |
| Decay | `decay` | 0.96 | 0.5 to 1 | How much of the last frame survives. 1 never fades; 0.9 is gone in under a second |
| Blur | `blur` | 0 | 0 to 1 | Softens the last frame, so trails turn to smoke |
| Drain | `drain` | 0.0012 | 0 to 0.01 | The same small amount of light taken from every pixel every frame, so trails end at black |
| Sharpen | `sharpen` | 0 | 0 to 0.2 | Brings out lines and edges in the trail every frame |
| Hue drift | `hueshift` | 0 | -0.2 to 0.2 | Turns the trail's colors a little every frame |
| Color fade | `colorFade` | 0 | 0 to 0.2 | Takes a little of the trail's color every frame and leaves its brightness |
| Darken center | `darkenCenter` | off | | A soft dark spot in the middle every frame |

**The logic of each.**

*Decay* is the length of the memory. Everything else in this section only
shows for as long as decay lets the picture last. With decay at 0.8 the
picture is nearly just the layers; at 0.99 it is mostly history. Start at
0.95 and move from there. A decay of exactly 1 never clears anything, which
suits a preset whose slide carries the old picture off the screen.

*Zoom* is the tunnel. The numbers are small because they repeat sixty times
a second: 1.02 doubles the size of something in about half a second. Tie it
to the bass (`"1.01 + 0.03*bass_att"`) and the picture lunges on every kick.
Zoom below 1 pulls the edge of the screen inward, so the *edge* setting
decides what arrives: `black` gives clean shapes falling into the middle,
`wrap` or `mirror` an endless regress.

*Zoom curve* turns a flat zoom into a lens. Above 1 the middle hangs back
while the edges rush, which reads as speed.

*Rotation* with no zoom spins the picture in place. With a zoom it makes
spirals. A slow sine (`"0.008*sin(time*0.2)"`) that changes direction keeps
a spiral from looking mechanical.

*Warp* is for when a picture is too tidy. It moves every part of it by a
slightly different amount, slowly, like looking through water.

*Center* moves the vanishing point. Sway it and the whole tunnel leans.

*Slide* is wind. A steady slide with `edge` set to `black` makes anything
drawn at one side leave a ribbon across the screen; this is how a scrolling
picture is made.

*Stretch* is a zoom on one axis: stretch X above 1 with stretch Y below 1
smears the picture into horizontal streaks.

*Blur* decides whether trails are ink or smoke. Sharp trails show every
frame as a separate copy; a little blur melts them together.

*Sharpen* is blur's opposite. Light finer than a soft copy of the picture
grows a little every frame and what is darker than its surroundings sinks,
so lines stay crisp however long they last. A little (0.03) only keeps
trails clean; with a warp or a slow zoom, more (0.1) grows them into fine
stripes and loops. It works on brightness, so colors keep their hue. Watch
`clipped` in `trance render --json`: past about 0.2 ridges press against
the top.
There is also a point past which fine detail feeds itself and never fades,
as in a reaction–diffusion pattern: at a `decay` of 0.985 and a `blur` of
0.5 it lies between about 0.04 and 0.08, lower with a longer decay. Beyond
it the screen fills with worms that outlive the music. Give the growth a way
out, an `edge` of `black` with a zoom that carries it off, or tie the
amount to the sound so quiet passages drop below the point (Reagent and
Venation use `mid_att`). Lone small spots, such as the dots particles
leave, are the first to feed themselves: they turn into points of pure red
or blue that drift on long after the sparks have died. A little `drain`
(0.004) ends them without thinning the larger growth much; Coral does this.
What feeds the growth decides its pattern. Out of a ring of short strokes, an
even `zoom` pulls straight rays while the strokes hold still, rows of dots when
they come and go with the sound, and a branching labyrinth when each wanders
sideways on its own (`th = th + 0.45*(noise(k*3.7, time*0.7) - 0.5)`). Noctiluca
does the last, and lets the music move the ball in the middle instead of the
strokes. It draws in white and colors the growth in `shade`.

*Light flow* moves the picture along the contours of its own light, fastest
where light gives way to dark, so the rims of bright shapes curl into veins
and eddies like marbled paper. The sign picks the way round; a slow sine
(`"0.006*sin(time*0.1)"`) combs it back and forth. It never moves light up
or down the slope, which would spread it until the screen burnt out or wear
it away. Particles and motion vectors follow the rest of the flow, not this.

*Ripple flow* stirs the trail by what is being drawn. Whatever a layer draws
that moves or flares strikes a sheet of water behind the picture, and the
trail is carried along the waves, so it curls and eddies round a moving thing
as smoke does. A thing standing still makes no waves. It needs a trail to
work on (a `decay` of 0.95 or more) and shows most behind a few broad shapes;
0.006 is gentle and 0.012 strong. The sign picks the way round.

*Drain* is the other half of fading. Decay takes a share of the light,
so bright parts lose a lot and dim parts almost nothing, and a decay near
1 leaves a haze that takes a long time to go; drain takes the same amount
from every pixel, so the dim ends of trails reach black while the bright
parts hardly notice. Raise it (0.003 to 0.006) with a decay of 0.99 or 1
and the picture can fill the screen without turning grey.

*Hue drift* makes age visible: the newest light is the color it was drawn
in and older light has turned further round the color wheel.

*Color fade* shows age too: new light is in color and old light is grey. It
leaves the brightness alone, so decay and drain still decide how long the
trail lasts. 0.05 is gentle and 0.12 leaves color only where something has
just been drawn. The longer the trail, the more there is to see; a layer
redrawn in one place keeps its color, a little paler. It shows nothing
under a full `colorize`, which colors the picture afterwards by its
brightness alone.

*Edge* matters whenever the motion reaches outside the screen. `wrap`
brings in the opposite side, `mirror` a reflection (no seams), `clamp`
stretches the border's color outward, `black` brings in nothing.

*Darken center* exists because a zoom above 1 keeps enlarging the middle of
the picture into itself, and added light there piles up into one flat
blaze. The dark spot is too soft to see but enough to stop it.

## 8. Layers

`"layers": [ … ]` is a list, drawn first to last, so a later layer covers an
earlier one. Each has a `type`. In the editor they are cards on the
**Layers** tab, with buttons to add, reorder, copy and remove them. A preset
can have up to 24.

### Settings every layer has

| In the editor | In the file | What it does |
|---|---|---|
| Shown | `enabled` | Turns the layer off without removing it |
| Blend | `blend` | How its light meets what is under it: `over` covers it, `add` adds to it, `max` keeps the brighter of the two |
| Opacity | `alpha` | How solid it is drawn, 0 to 1 |
| Color | `color` | See [section 9](#9-colors-and-palettes) |

*Blend* is the difference between light and paint. `add` layers glow and
blend, and two of them crossing make a brighter spot. They are also the
usual reason a picture burns out: light that adds up every frame on top of
a long decay has nowhere to go, and spreads into flat patches at the full
strength of its color. Light keeps its hue however much of it piles up, so
a patch is white only where the color is, or where colors cross and add up
to it. `over` covers what is under it, which
is how to draw something solid, or something black that hides the middle.
`max` keeps whichever is brighter, the layer or what is under it, so it
glows where it is drawn but never grows past its own color, however long
the decay and however often it crosses itself: a line overwrites the
picture instead of adding to it. Dense layers that flatten out as `add`
keep their detail as `max`; a dark color drawn with it shows only
on darker ground. Waves, terrain, wireframes, meshes, vectors and particles are
`add` unless you say otherwise, bars and shapes `over`. Older presets that
say `"additive": true` or `false` mean `add` and `over`.

A layer's formulas can read everything in sections 3 and 4, plus a few
numbers of the layer's own, which are different for each point, bar, copy or
spark. Those are what make one layer a rainbow rather than one color:

| Name | In a wave | In bars | In a shape | In a terrain | In a wireframe | In a mesh | In particles | In vectors |
|---|---|---|---|---|---|---|---|---|
| `t` | 0 to 1 along the line | 0 to 1 across | 0 to 1 across the copies | 0 to 1 across | 0 to 1, lowest pitch to highest | 0 to 1, lowest pitch to highest | age, 0 to 1 | 0 to 1 across |
| `i` | the point's number | the bar's number | the copy's number | distance, 0 front to 1 | age, 0 newest to 1 | 0 to 1 through the corners | a random number kept for life | 0 to 1 up |
| `v` | the sound there | the bar's height | the spectrum at `t` | the height there | the height there | the level it hears | speed | how fast the picture moves there |
| `v2` | the other channel | | the waveform at `t` | | | | | |
| `n` `count` | | | the copy's number, and how many | | `count`: how many samples it keeps, in its other settings too | the copy's number, and how many corners it has, in its other settings too | | |
| `travel` | | | | | where the sample lies on the ground, in lengths of the sheet | | | |
| `r` `g` `b` | | | | | | | the color where it was born, in its color only | |

`check` warns when a layer's color reads one its column doesn't have, such as
`rgb(r, g, b)` on a wave, and when a layer's code sets a name nothing draws
by, such as `size` in a mesh or `zoom` in any layer.

Only the color and the `point` code are worked out point by point, the
color first, so it can't read a name the point code makes. Every
other setting, `alpha` included, is worked out once a frame for the whole
layer, before its first point, so there `t`, `i` and `v` are always 0: a
terrain with `"alpha": "1 - 0.7*i"` is simply drawn at full strength, and
`trance check` warns about it. Away from the layers, in the Motion, Look and
Background boxes, `frame`, `pixel` and `shade`, the point names hold
whatever the last point drawn left (`t` is 1 after a wave), and `check`
warns there too; `x` and `y` in `pixel` and `shade` are the pixel's own.
`lum` is only known to `shade`: in `pixel` it is 0. To fade a layer point by point, set `a` in
its `point` code, which waves, bars, wireframes and meshes have. Particles already fade as they age and a terrain
as it recedes, so they don't need it. Shapes are the exception: with
several copies, every setting is worked out once per copy and may use them.
A mesh's settings may use `n` and `count` the same way, its `t`, `i` and `v` not.

### What a change of preset does with them

When one preset takes over from another, what the old one draws turns into what
the new one draws, by way of lines. A wave is a line already, a shape or a bar
is its outline, and a wireframe or a terrain its rows, a mesh its edges, or its
corners as dots, and vectors their strokes. The layers pair up like with like (first wave to first
wave, first shape to first shape), and what is left over pairs up in the order of
the list. So **the order of your layers decides what becomes what**: put the one
that carries the picture first. Where one side has more pieces, the other's
lines are cut into as many, and one wave breaks up into twelve triangles.
Fills fade out before the lines set off and in once they are there.
The lines are drawn over all of the old preset. So the rows, edges or strokes of
a layer with a solid form, a shape or bars over it fade in as lines rather than
jump in front. A wave doesn't wait: one that was behind a fill comes in front as
the change begins.

Particles go over as they are, a few at a time: the first particle layer takes on
the sparks of the last preset's first, which sheds fewer and fewer meanwhile, and
your gravity, pull and currents take hold of them from where they were. They
don't count towards your `count`. What has no partner simply fades. In the *Gather*
transition nothing pairs up: everything drawn breaks up into sparks, which
settle where the new preset draws.

To see it: `trance render "Iris Lattice" --then Aurora --blend 4 --seconds 11 --sheet 24`.

### Wave

The sound drawn as a line. `"type": "wave"`.

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Source | `source` | `mix` | | `mix`, `left`, `right`, or `spectrum` |
| Shape | `shape` | `line` | | `line`, `circle`, `xy` or `custom` |
| Points | `samples` | 256 | 8 to 512 | How many points the line has |
| Height | `scale` | 0.4 | 0 to 2 | How far the sound pushes the line |
| Smoothing | `smooth` | 0.3 | 0 to 1 | Rounds the line off |
| X, Y | `x` `y` | 0 | | Where its middle is |
| Width | `width` | 1 | 0 to 2 | How much of the screen's width a line spans |
| Radius | `radius` | 0.5 | 0 to 1.5 | The ring's size, for a circle |
| Angle | `angle` | 0 | | Turns it |
| Thickness | `thickness` | 2.5 | 0.5 to 40 | Line width in pixels |
| Dots | `dots` | off | | Draws the points without joining them |
| Mirror | `mirror` | `none` | | Reflected copies: `x`, `y` or `quad` |
| Point code | `point` | | | Code run for every point |

*Source* chooses between two different pictures of the sound. The waveform
(`mix`, `left`, `right`) is the sound's actual shape over the last fiftieth
of a second: it wriggles, and it is the same kind of wriggle whatever is
playing. The `spectrum` is loudness by pitch, bass at one end and treble at
the other: it stands still and its humps are the instruments.

*Shape*: a `line` across the screen is an oscilloscope; a `circle` wraps it
into a ring that the sound pushes in and out; `xy` plots the left channel
against the right, which is a knot that opens up the wider the stereo is.
`custom` puts every point at X, Y and leaves the rest to the point code.

*Point code* is the most powerful thing a wave has, because it lets the
line be any curve at all. It runs once for each point, with `t` going from
0 at the first point to 1 at the last, and whatever it leaves in `x` and
`y` is where the point goes. A circle, written out:

```json
{ "type": "wave", "shape": "custom", "samples": 128,
  "point": "th = t*tau\nx = 0.5*cos(th)\ny = 0.5*sin(th)" }
```

Change the radius to `0.5*(0.7 + 0.3*cos(5*th))` and it is a flower with
five petals; add `+ v*0.03` and the sound ripples along it. The point code
may also change `r`, `g`, `b` and `a` to color or fade the line along its
length, and `size`, the thickness in pixels at that point. It starts at
Thickness, so `size = size*(1 - t)` tapers the line to a hairline, and in
dots it sizes each dot: `size = 12/(2 + dz)` makes the near side of a ring
turned in space bigger than the far side, where `dz` is a depth the code
works out itself. Like Thickness it is held at 80.

One wave can hold several separate pieces. Set `a = 0` on the last point of
each and on the first of the next, or a faint line joins them. And a line
can't turn straight back on itself: the corner has no width there and the
line vanishes, so a filled shape can't be made by going to and fro. Use a
wireframe's `sheet` for that.

A steep zigzag thins out in the same way. Give every peak two points instead of
one, `y = (mod(floor(i/2), 2)*2 - 1)*height`, and it keeps its width.

### Bars

The spectrum as bars, bass to treble. `"type": "bars"`.

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Layout | `layout` | `bottom` | | `bottom`, `top`, `center` or `radial` |
| Bars | `count` | 48 | 4 to 128 | How many |
| X, Y | `x` `y` | 0 | | Moves the row, or the middle of the circle. `y` counts from the bars' own edge: `bottom` bars stand on −1 + `y`, `top` bars hang from 1 + `y`, and `center` bars grow both ways from `y` itself |
| Width | `width` | 0.9 | 0.1 to 1 | How much of the screen's width the row takes |
| Height | `height` | 0.8 | 0 to 2 | How tall a full bar is |
| Gap | `gap` | 0.25 | 0 to 0.9 | The space between bars, as a share of each bar's slot |
| Radius | `radius` | 0.35 | 0 to 1 | The circle the bars stand on, for `radial` |
| Angle | `angle` | 0 | | Turns that circle |
| Foot fade | `fade` | 0.6 | 0 to 1 | How dark the foot of a bar is beside its tip |
| Peak marks | `peaks` | on | | A mark that stays at each bar's recent high and sinks slowly |
| Symmetric | `symmetric` | off | | Bass in the middle, treble out to both sides |
| Bar code | `point` | | | Code run for every bar; may change `v` `r` `g` `b` `a` |

Bars are the one layer that needs no explaining to whoever is watching,
which makes them a good anchor for a picture that is otherwise abstract.
`radial` bars round a circle with a zoom behind them make a sunburst.
Bars are `over` unless you say otherwise, so they cover what is under them.
In a picture *of* something they look like a chart laid over it, however soft
they are, so there let them be a thing that has bars: a skyline, an awning,
rays round a sun.

### Shape

A polygon, or many copies of one. `"type": "shape"`.

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Sides | `sides` | 4 | 3 to 64 | 3 is a triangle; from about 32 it reads as a circle |
| Copies | `instances` | 1 | 1 to 512 | How many to draw |
| X, Y | `x` `y` | 0 | | Where its middle is |
| Size | `radius` | 0.3 | 0 to 2 | From the middle to the corners |
| Angle | `angle` | 0 | | Turns it |
| Stretch | `stretch` | 0 | 0 to 1 | Widens it toward the screen's own shape |
| Center color, Center opacity | `color` `alpha` | `accent`, 1 | | The fill at the middle |
| Rim color, Rim opacity | `color2` `alpha2` | `black`, 0 | | The fill at the corners |
| Outline color | `border` | `foreground` | | The line round it |
| Outline opacity | `borderAlpha` | 0 | 0 to 1 | 0 draws no outline |
| Outline width | `borderWidth` | 2 | 0.5 to 20 | In pixels |
| Show the picture | `textured` | off | | Fills the shape with last frame's picture |
| Picture zoom, Picture angle | `texZoom` `texAngle` | 1, 0 | | How that picture sits inside the shape |
| Copy code | `code` | | | Code run for every copy |

The fill runs smoothly from the center color to the rim color, and that one
fact gives three quite different things:

- Center and rim both solid: a flat tile.
- Center solid, rim opacity 0: a **soft glowing ball**, the usual way to
  draw a light.
- Both opacities 0 and an outline: a **ring** or an empty polygon.
- The same with `"sides": 4`, `"radius": 1.38` and `"stretch": 1`: a
  **frame** on the screen's edge (no `angle`: its corners already point at
  the screen's; turned by 0.785 it becomes a diamond). With a zoom just under 1 each frame is
  pulled in after the last, a tunnel of borders. 64 sides and a radius
  of 0.95 give an oval mat instead.

*Copies* turn one shape into a crowd. Every setting is worked out again for
each copy with `n` (0, 1, 2…), `count` and `t` (0 to 1 across them), so a
formula places them: `"x": "(t*2 - 1)*aspect"` spreads them across the
screen, `"x": "0.5*cos(t*tau)"` with `"y": "0.5*sin(t*tau)"` rings them.
Each copy also gets `v`, the spectrum at its place in the row, so
`"radius": "0.03 + 0.1*v"` makes every copy answer a different pitch.

A copy's color is worked out before its opacity, so *Center opacity* can read
the center color in `r`, `g` and `b`, and *Rim opacity* those and the center's
opacity in `a`, with the rim color in `r2`, `g2` and `b2`. That lets a color
decide how solid it is: `"alpha": "smoothstep(0, 0.5, r - b)"` makes warm copies
solid and cold ones clear, as in Thermochrome, and
`"alpha": "0.3*r + 0.59*g + 0.11*b"` bright ones solid and dark ones clear,
whatever the palette, as in Torsion.

Copies laid one inside the other cover each other, so a clear one shows the
bigger one behind it and never the background. To open it to the background,
make it dark instead, since the background shows where the picture is dark:
`r = r*a`, the same for `g` and `b`, then `a = 1` in the copy code. Torsion
does this for center and rim, with stars behind.

Particles with `"emit": "shape"` are born at its corners, more of them at the
copies with a high `v`. The copy code may set `v` to choose who sheds:
`v = choose(n, sub_att, low_att, lowmid_att, highmid_att, presence_att, air_att)`
gives six copies a range each, and the loudest throws the most sparks. Put a
shape that should keep its corners to itself after the particles.

*Show the picture* fills the shape with the previous frame instead of a
color. The shape becomes a window onto the feedback, and since the feedback
then contains the window, it repeats inside itself.

### Terrain

The spectrum as a landscape scrolling away to a horizon. The newest row is
at the front and each older row sits further back. `"type": "terrain"`.

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Style | `style` | `mesh` | | `mesh` (lines both ways), `lines` (rows only) or `dots` |
| Rows | `rows` | 36 | 8 to 64 | How many rows of the past it keeps |
| Columns | `cols` | 64 | 16 to 128 | How many points across each row |
| Speed | `speed` | 18 | 1 to 60 | Rows a second: how fast it scrolls away |
| Height | `height` | 0.55 | 0 to 2 | How tall the loudest peaks stand |
| Width | `width` | 1.7 | 0.2 to 4 | Half the width of the front edge |
| Front edge | `y` | -0.75 | -1.5 to 1 | Where the nearest row sits |
| Horizon | `horizon` | 0.25 | -1 to 1 | The height everything recedes toward |
| Depth | `depth` | 3 | 0.2 to 10 | How strongly distance shrinks things |
| Thickness | `thickness` | 1.6 | 0.5 to 10 | Line width in pixels |

A terrain is its own memory: it keeps the last few seconds of the spectrum
without any help from the feedback, so it works with a low decay and a still
picture. Rows and speed together set how many seconds are on screen (rows
divided by speed). In its color, `v` is the height and `i` the distance, so
`palette(0.3 + 0.5*v)` colors the peaks differently from the plain.

The horizon is where the land would vanish, not where it ends. The farthest
row stops short of it, at `horizon + (y - horizon)/(1 + depth)`, and has
faded out by then: with the defaults the land ends at about 0, a quarter
below the horizon. To meet a sky painted at a given height, set the horizon
higher or the depth larger.

### Wireframe

The last few seconds of the spectrum as a sheet of lines hung in space.
Pitch runs across the sheet and time along it: every line across is the
spectrum as it was at one moment, the newest at one end. `"type": "wireframe"`.

It answers three questions, and its settings fall into three groups.

*What shape is the sheet in?*

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Form | `form` | `sheet` | | `sheet`, `tube`, `ring` or `sphere` |
| Second form | `form2` | `sheet` | | The form it turns into |
| Morph | `morph` | 0 | 0 to 1 | How far it is from the one to the other |
| Width | `width` | 1.2 | 0.1 to 4 | Half the width of the flat sheet |
| Length | `depth` | 1.2 | 0.1 to 4 | Half the length of the sheet or the tube |
| Radius | `radius` | 0.6 | 0.05 to 3 | The size of the tube, ring or sphere |
| Height | `height` | 0.5 | -2 to 2 | How far the loudest bin stands out |

A `sheet` lies flat, with the sound standing up from it. A `tube` is the
sheet rolled up, time running down its length. A `ring` is a disc with the
newest sample at the hole in the middle, so the sound spreads outward like
rings on a pond. A `sphere` wraps it round a ball, the newest sample at the
top. On the three that close on themselves the pitch runs up one side and
back down the other, so that the two edges of the sheet meet without a step;
a sheet that morphs into one of them is laid out the same way.
`t` goes round and back with it, 0 to 1 to 0, so *Point code* that bends a tube
takes the angle from where the form put the point, `atan2(y, x)`. With
`t*tau` it goes round twice, and the wall has a crack where the lowest
note meets the highest.

*Morph* is what brings it to life: `"form": "sheet", "form2": "tube",
"morph": "0.5 - 0.5*cos(time*0.2)"` rolls the sheet up and lays it flat
again, twice a minute. And when none of the four forms is the one you want,
the *Point code* (`point`) moves every point after the form has placed it.
It reads `t`, `i` and `v` and may change `x`, `y` and `z`, which are right,
up and away from you before the camera turns anything. This twists the
sheet along its length:

```json
"point": "w = z*1.5; x1 = x*cos(w) - y*sin(w); y = x*sin(w) + y*cos(w); x = x1"
```

The point code can also set `x`, `y` and `z` outright, and then the sheet is
whatever you lay it out as. Apogee and Interstate use it for ground: a level
camera (`"pitch": 0`), `z = (1 - i)*20` so the newest sample is at the
horizon and the rows roll toward you, and `y = -1` plus a little of `v` down
the middle. Hills have to move with the rows, or the ground slides under
them, so draw them from `travel`: where the sample lies on the ground, in
lengths of the sheet. It keeps its value from the moment a sample is taken
until it leaves the far end, so `speed` can be any formula and `rows` any
number. The sheet is the same length however many samples it keeps, so the
ground moves at `speed` divided by `rows` lengths of the sheet a second. Give
the speed as `count` (the `rows`) times the pace you want, and *Samples
kept* then only changes how fine the ground is:

```json
"speed": "count*(0.28 + 0.12*min(bass_att, 2))",
"point": "u = t*2 - 1; x = u*13; z = (1 - i)*20; y = -1 + smoothstep(0.2, 0.6, abs(u))*3*noise(u*7, travel)"
```

Light that wanders over the ground comes from `noise` of `travel` plus a phase
of its own. Add the phase and the light rolls toward you faster than the
ground; take it away and the two can cancel out, so that the light seems to
hang still.

*Where is it seen from?*

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Turn | `yaw` | 0 | | Turns it about its upright axis |
| Tip | `pitch` | 0.5 | -1.57 to 1.57 | Tips it toward you: 0 is from the side, 1.57 from above |
| Roll | `roll` | 0 | | Turns the view itself |
| Distance | `distance` | 3 | 0.5 to 20 | How far away the camera stands |
| Size | `size` | 1 | 0.1 to 4 | Scales the whole of it on screen |
| X, Y | `x` `y` | 0 | | Where its middle is on screen |
| Style | `style` | `mesh` | | `mesh`, `lines`, `strands` or `dots` |
| Thickness | `thickness` | 1.4 | 0.5 to 10 | Line width in pixels |
| Fog | `fog` | 0.6 | 0 to 1 | How much the far side is dimmed |
| Solid | `solid` | off | | Hides what is behind the sheet |
| Fill | `fill` | 0 | 0 to 1 | Colors the faces of a solid sheet, 0 leaves them black |
| Light X, Light Y, Light Z | `lightX` `lightY` `lightZ` | -5, 5, -7 | -10 to 10 | Where the light on those faces stands, from the layer's middle: right, up and away from you |

A formula in *Turn* (`"time*0.2"`) is what shows that the thing is solid;
held still, a wireframe reads as a flat drawing. *Distance* sets how strong
the perspective is. From far away near and far are the same size; close up
the near edge looms. Closer than the form is big, the camera is inside it: a
tube with a `depth` of 3 seen from a `distance` of 1 is a tunnel whose walls
are the music. *Style* chooses which lines of the mesh are drawn: `lines`
are the samples, one spectrum after another, and `strands` are the bins,
each a thread running back through time.

A wireframe is see-through: the far side of a hill shows through the near
one. *Solid* makes it a surface. The sheet is drawn from far to near, each
piece painted black before its own lines go on, so what is nearer covers
what is behind it: the far side of the sheet, and every layer drawn before
this one. Layers drawn after it are not hidden, so put the floor or the
stars first. It paints black, so it needs `"blend": "over"`; turning it on
in the editor sets that, and `trance check` warns when a solid layer adds or
keeps the brighter instead. Where its lines fade out (`a` in the point code)
the black fades too, but it stays whole until they are down to a sixth. Two
solid layers on the same form hide each other's lines, so give a dots layer
drawn over a solid mesh no *Solid* of its own. Hero draws the website's
hills this way.

*Fill* gives the faces of a solid layer their own color in place of black,
each lit by how it is turned: the faces toward the light are bright and those
turned away nearly dark. The lines go on over that in their full color, so a
thin *Thickness* lets the faces do the work, and a *Thickness* of 0 leaves the
faces alone. The faces are flat, so a finer sheet or mesh looks rounder. It
costs nothing to speak of, as the faces are painted either way.

*Light X*, *Light Y* and *Light Z* say where that light stands, measured from the layer's
middle as you see it, so it stays put while the thing turns. Left alone it is
far off at the top left and in front of the picture. When the picture has a
light in it, a moon or a flame, light the solids from there, or they look
pasted on: for one drawn at `moonX`, `moonY`, a layer with its middle at
`shipX`, `shipY` takes `"lightX": "moonX - shipX"` and
`"lightY": "moonY - shipY"`. A *Light Z* below 0 brings the light to your side.
At 0 it stands level with the thing and only grazes what faces you, and behind
it everything you see is in its shade. All three take formulas, so a lamp can
swing with the bass. The light has no reach of its own: make what is far from a
flame darker in the point code. Nothing throws a shadow either. A thing on a
table looks as if it floats until you draw one, as a dark flat shape under it.

One sheet can also be many separate things, as one wave can. With `"speed": 0`
the rows stand still, so the code can count the points (`pt = 0` in `frame`,
`col = mod(pt, bins)`, `row = int(pt/bins)` and `pt = pt + 1` in the point code)
and give each block of them to another object. Set `a = 0` on the points round
the edge of a block and put them on top of the block's own outer points, or a
faded face joins it to the next. All the panes of a window can be one sheet
that way, each turned to catch the light. For the faces alone, without their
lines, use *Fill* with `"thickness": 0`: Paper Boat's paper is drawn that way.
Basalt Canyon's 140 columns are one sheet as well, each a block of 6 by 5
points. The faded seams are not drawn, so they cost no more than working out
their points. Its lava is painted in `shade` on the same grid of hexagons: both
find out which column a place belongs to by the same sum, so the banks fit.

A face blends the colors of its corners, so faces that meet in a hard edge of
color, as panes of glass do, each need four points of their own, on top of
their neighbour's. Set the corners at slightly different `z` and every pane
is turned its own way, so a light that moves catches them one after another.
Lay wedges that meet in a point from the rim inward: a face takes its tilt from
three corners, two of them on its row nearer the start of the sheet, and where
those two fall together it is drawn black. Faces are painted by the depth of
their middles, so where a near wall and a far one almost meet, give each wall a
layer of its own.

A thick line ends square, so a stripe drawn as a line across a disc sticks
out where the disc grows narrow. Cut the stripes into the disc's own sheet
instead, as Synthwave Horizon does with its sun: rows on the upper and the
lower edge of each stripe, every one as wide as the disc is at that height,
and two rows on the same spot wherever the color changes.

For a surface in color, such as metal or paper, use a `sheet` in `lines` with
its rows closer together than they are thick, and set `r`, `g` and `b` in the
point code. That code runs on the processor for every point, so keep it light:
nearly 6000 points worked out for each frame take about 1.5 ms.

The points of a wave, bars, a wireframe or a mesh are worked out up to 64 at a time,
which is what makes that many possible. Code that needs the point before it can
too: of a counter (`pt = pt + 1`), a sum (`heard = heard + v`), a peak
(`peak = max(peak, v)`) or a value held along a row (`held = t < 0.01 ? v : held`)
only that one line goes point by point, and the rest stays together. So keep
such lines short: what a name needs of itself at the point before is the slow
part. `noise(i*50, time)` does for most of what `rand()` is wanted for, and
holds still between frames.

*How does it hear?*

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Bins | `bins` | 48 | 8 to 128 | How many lines wide the sheet is |
| Samples kept | `rows` | 32 | 4 to 64 | How many moments of the past it holds |
| Samples a second | `speed` | 20 | 1 to 60 | How often a new one is taken |
| Lowest pitch | `low` | 40 | 0 to 4000 | Where its stretch of the sound begins, in Hz |
| Highest pitch | `high` | 5000 | 200 to 16000 | Where it ends, in Hz |
| Treble weight | `tilt` | 10 | 0 to 30 | How much more the top of the stretch counts |
| Smoothing | `smooth` | 0.35 | 0 to 0.95 | Rounds neighbouring bins into each other |
| Fall time | `fade` | 0.35 | 0.02 to 3 | Seconds a bin takes to sink back |

This is the part that sets a wireframe apart from every other layer. Bars, a
terrain and a spectrum wave all read the same measurement, which is built to
show *everything that is sounding*: its bands are spaced by octave, the way
the ear hears pitch, and measured in decibels, which lifts quiet sounds up
beside loud ones. A wireframe takes a second measurement, which shows
*what stands out*:

- The stretch from *Lowest pitch* to *Highest pitch* is cut into *Bins* of
  equal width in Hz, not in octaves. Bass takes up little room and the
  space goes to the harmonics, so a voice or a lead draws a row of evenly
  spaced ridges.
- Each bin is the average of everything in it, and loudness is left as it
  is. A sound twice as strong stands twice as tall. Quiet parts of the mix
  lie nearly flat, and what is loud rises out of them alone.
- Music is far stronger low down, so *Treble weight* counts the top of the
  stretch for more. At 0 a kick drum is the only thing on the sheet.
- The loudest bin of the last few seconds is given the height 1. A sudden
  hit stands taller than that for a moment.
- A bin rises at once and sinks over the *Fall time*. Short, and the sheet
  flickers with every note; long, and held notes pile up into ridges while
  a drum leaves a slope behind it.

So put a wireframe beside bars in one preset and they will not move alike:
the bars fill and empty across their whole width, while the wireframe stays
calm and throws up a few sharp crests. *Lowest* and *Highest pitch* aim it:
`"low": 150, "high": 1200` spreads a melody across the whole sheet, and
`"low": 2000, "high": 12000` leaves only cymbals and the breath of a voice.

**One for each range.** Set *Lowest* and *Highest pitch* to the edges of
one of the six ranges in [section 3](#3-listening-to-the-music) (`"low":
60, "high": 200` for `low`), and drive the same layer's size, height or
opacity with that range's variable (`"height": "0.1 + 0.15*low_att"`).
The layer then both shows and moves with that part of the music alone,
and six of them side by side come apart the way the instruments do.
`trance show Terraces` stacks six sheets that way, and `trance show
Moons` puts six globes in orbit.

Like a terrain it is its own memory, and needs nothing from the feedback: a
low decay gives clean lines, a high one lets the turning form smear into a
solid. Particles with `"emit": "wave"` are born along its newest sample.

### Mesh

A solid in space whose corners the music pushes out: a cube, an
octahedron, an icosahedron, a ball of triangles or a ring. Where a
wireframe draws the last few seconds, a mesh is the sound as it is now,
spread over the surface of one object. `"type": "mesh"`.

*What is it, and how does the sound move it?*

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Shape | `shape` | `cube` | | `cube`, `octahedron`, `icosahedron`, `sphere` or `torus` |
| Copies | `instances` | 1 | 1 to 64 | How many to draw |
| Detail | `detail` | 2 | 1 to 3 | How finely the sphere and the torus are cut |
| Pitch runs | `map` | `height` | | `height` or `around` |
| Radius | `radius` | 0.6 | 0.05 to 3 | Its size at rest |
| Height | `height` | 0.4 | -2 to 2 | How far the loudest bin pushes its corners out |

Every corner reads one place in the spectrum and moves out along its own
direction by *Height* times what it hears there; a negative *Height* pulls
the corners in. *Pitch runs* says which place: `height` puts the bass at
the bottom of the shape and the treble at the top, so a kick swells its
underside; `around` puts the bass at the back and the treble at the front,
the same on either side, so the two halves meet without a step. The
solids have few corners (a cube 8, an icosahedron 12), so they jolt like
a drawing being kicked; the `sphere` and the `torus` move like cloth.
The sphere is an icosahedron cut finer *Detail* times (42, 162 or 642
corners), and the torus lies flat, cut into 16, 24 or 32 sections round
the ring (128, 288 or 512 corners).

*Copies* works every setting but *Shape* and *Detail* out again for each copy,
with `n` (0, 1, 2…): `"instances": 8`, `"x": "0.7*cos(n*tau/8)"`,
`"y": "0.7*sin(n*tau/8)"` rings eight of them, and `"yaw": "time*0.3 + n"`
turns each its own way. In a mesh `t` runs over the corners and `count` is how
many of them there are, so a formula that needs the number of copies has to
say it. Each copy hears the sound for itself: `"low": "40*pow(2, n)"` with
`"high": "80*pow(2, n)"` gives each an octave of its own. As with layers, a
later copy goes on over an earlier one, whichever is nearer. Copies that each
have a name of their own in `frame` find it with `choose`:
`"x": "choose(n, x0, x1, x2)"`, as the lanterns of Lanterns do.
Copies cost what layers do: keep *Detail* at 1 for a crowd of spheres, which
are small anyway.

It hears the way a wireframe does, and the same table applies:

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Bins | `bins` | 32 | 8 to 128 | Into how many bins its stretch of the sound is cut |
| Lowest pitch | `low` | 40 | 0 to 4000 | Where its stretch of the sound begins, in Hz |
| Highest pitch | `high` | 5000 | 200 to 16000 | Where it ends, in Hz |
| Treble weight | `tilt` | 10 | 0 to 30 | How much more the top of the stretch counts |
| Smoothing | `smooth` | 0.35 | 0 to 0.95 | Rounds neighbouring bins into each other |
| Fall time | `fade` | 0.35 | 0.02 to 3 | Seconds a bin takes to sink back |

Bins of equal width in Hz, loudness as it is, the loudest bin of the last
few seconds as 1: see [Wireframe](#wireframe) for what that means. A mesh
with `"low": 40, "high": 200` and a long *Fall time* breathes with the
bass alone; `"low": 1000, "high": 8000` makes it bristle with the hi-hats.

*Where is it seen from, and how is it drawn?*

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Turn | `yaw` | 0 | | Turns it about its upright axis |
| Tip | `pitch` | 0.4 | -1.57 to 1.57 | Tips it toward you: 0 is from the side, 1.57 from above |
| Roll | `roll` | 0 | | Turns the view itself |
| Distance | `distance` | 3 | 0.5 to 20 | How far away the camera stands |
| Size | `size` | 1 | 0.1 to 4 | Scales the whole of it on screen |
| X, Y | `x` `y` | 0 | | Where its middle is on screen |
| Style | `style` | `edges` | | `edges` or `dots` |
| Thickness | `thickness` | 1.4 | 0.5 to 10 | Line width, or dot size, in pixels |
| Color | `color` | `palette(t)` | | Worked out for every corner |
| Opacity | `alpha` | 0.9 | 0 to 1 | How strongly it is drawn |
| Fog | `fog` | 0.5 | 0 to 1 | How much the far side is dimmed |
| Solid | `solid` | off | | Hides what is behind its faces |
| Fill | `fill` | 0 | 0 to 1 | Colors its faces when solid; 0 leaves them black |
| Light X, Light Y, Light Z | `lightX` `lightY` `lightZ` | -5, 5, -7 | -10 to 10 | Where the light on those faces stands, from the layer's middle: right, up and away from you |
| Point code | `point` | | | Moves and colors every corner |

The camera is the wireframe's: *Turn* with a formula (`"time*0.3"`) is
what makes it read as an object. `edges` draws every edge once, its color
running from one corner's to the other's; `dots` puts one at each corner,
which suits the finer sphere. In *Color* and the *Point code*, `t` is the
corner's place in the spectrum as *Pitch runs* says, `i` runs 0 to 1
through the corners, `v` is the level it hears, and `count` is how many
corners there are. The point code may change `x`, `y` and `z` (right, up
and away from you, before the camera turns anything) and `r`, `g`, `b` and
`a`, after the sound has pushed the corner out.

*Solid* works as it does on a wireframe: the faces are painted black from
far to near, each face's own edges going on after it, so the near side
hides the far side and every layer drawn before this one. It needs
`"blend": "over"`, which turning it on in the editor sets. A solid shape
lets a sphere's dots or a cube's edges read as a surface rather than a
cage. With *Fill* the faces are lit in the mesh's own color by a light you
can place, as on a wireframe, so a cube is a block and a sphere a cut stone.

A light in front of a solid layer, such as a flame in a lantern, needs
`"blend": "max"`. The black is painted again every frame, so light that is
added never builds up over it, and goes dim above 60 frames a second.
The same goes for a glow drawn half see-through with `over` on a sky that is
painted solid every frame: use `max` there too.

Particles with `"emit": "wave"` are born at its corners, so a mesh can shed
sparks from where the sound pushes it.

### Particles

Sparks. `"type": "particles"`.

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Most alive | `count` | 600 | 16 to 4000 | The most sparks alive at once |
| Birth rate | `rate` | 120 | 0 to 2000 | Sparks born every second |
| Born at | `emit` | `point` | | `point`, `wave`, `bars`, `shape`, `edges` or `screen` |
| X, Y | `x` `y` | 0 | | The birth point, and the point pull and swirl work around |
| Birth area | `area` | 0 | 0 to 2 | How far from that point a spark may be born |
| Speed | `speed` | 0.6 | 0 to 4 | How fast they set off, in screen-heights a second |
| Direction | `angle` | 0 | | Which way they set off |
| Spread | `spread` | 6.28 | 0 to 6.28 | How wide a fan of directions around that |
| Gravity | `gravity` | 0 | -3 to 3 | Pulls them down; negative lets them rise |
| Drag | `drag` | 0.4 | -3 to 6 | Slows them as they go; negative speeds them up |
| Ride the flow | `flow` | 0 | 0 to 2 | 1 carries them exactly as the feedback carries the picture |
| Currents | `field` | 0 | 0 to 4 | The strength of a field of currents of their own |
| Current detail | `fieldScale` | 1.5 | 0.2 to 8 | How tight those currents' swirls are |
| Current change | `fieldSpeed` | 0.2 | 0 to 3 | How fast the currents shift |
| Pull | `pull` | 0 | -6 to 6 | Draws them toward X, Y; negative pushes them away |
| Swirl | `swirl` | 0 | -6 to 6 | Swings them around X, Y |
| At the border | `edge` | `none` | | `none`, `wrap` or `bounce` |
| Lifetime | `life` | 2 | 0.1 to 10 | Seconds a spark lives |
| Size | `size` | 3 | 0.5 to 30 | In pixels |
| Streak | `streak` | 0 | 0 to 0.5 | Draws each as a line this many seconds long |
| Depth | `depth` | 0 | 0 to 4 | How far the room they fly in goes, behind the picture and in front of it; 0 is flat |
| Turn | `yaw` | 0 | | With *Depth*: turns the room about its upright axis |
| Tip | `pitch` | 0 | -1.57 to 1.57 | With *Depth*: tips it toward you |
| Roll | `roll` | 0 | | With *Depth*: turns the view itself |
| Distance | `distance` | 3 | 0.5 to 20 | With *Depth*: how far away the camera stands |
| Fog | `fog` | 0.5 | 0 to 1 | With *Depth*: how much the far sparks are dimmed |

Particles have the most settings because they answer three separate
questions.

*Where are they born?* `point` is a fountain at X, Y. `wave` puts them
along the wave layers listed **before** this one, mostly where the sound is
loudest, so the line seems to shed them (a wireframe counts: they come from
its newest sample; so does a mesh, from its corners). `bars` puts them on the tips of the
bars, and `shape` at the corners of the shapes listed before this one, every
copy. `edges` starts them on the border heading for X, Y. `screen` is
anywhere. *Birth rate* decides how many; tie it to the beat or to a range
and the sparks become that instrument.

What doesn't show sheds no sparks: a bar, a copy of a shape, or a point of a
wireframe or a mesh with an opacity of 0. A wave is the exception. It sheds them
unseen too, so a wave with *Opacity* 0 is a line of any form for sparks to come
from, and a change of preset leaves it out instead of drawing it on the way.
`check` warns when sparks have nothing to be born at but layers that never show.

*What moves them?* Their own speed and direction at first. Then any of:
*gravity* (rain, embers), *drag* (a puff that hangs in the air), *pull* and
*swirl* (a drain, an orbit), *currents* (a field that makes neighbouring
sparks travel together, like dust in wind), and *ride the flow*. The last is
the one that makes particles belong to the picture: at 1 a spark is moved
exactly as the feedback moves the pixel under it, so sparks stream down the
same tunnel and round the same whirlpools as everything else.

*How long, and how do they look?* *Lifetime* and *Most alive* together cap how
busy the layer gets: once that many are alive no more are born. Each spark
fades as it ages. *Streak* draws a line back along the way it came, which
turns dots into rain or tracer fire. It knows only the spark's own speed: with
*Speed* 0 and only *ride the flow* to move it, the line has no length and the
spark is a dot. In the color, `t` is the spark's age and `i` a random number
it keeps for life, so `palette(i)` gives each its own color and `palette(t)`
changes all of them as they age. `r`, `g` and `b` hold the color drawn where
it was born, so `"color": "rgb(r, g, b)"` gives sparks born at a wave the
wave's own color at that point: a line in six colors sheds sparks in six
colors. Born at bars they take the tip's color, at a wireframe or a mesh that
of the point there, at a shape its outline's, or its fill's when it has no
outline; born at a point, the edges or anywhere on the screen they
are white.

*Do they fly in space?* With *Depth* above 0 they do: in a room that goes that
far behind the picture and in front of it, turns about X, Y and is seen through
the camera a wireframe has. Near sparks are larger and pass faster, far ones
sink into the *Fog*. Every setting keeps its meaning, with a third direction
to work in:

- `point` is a ball of *Birth area*, and *Spread* a cone instead of a fan.
- A wave, bars and shapes lie in the picture's own plane. A wireframe and a
  mesh give each spark the depth of the point it is born at.
- `edges` and `screen` are at any depth.
- *Swirl* goes round the upright axis, like a carousel, so *Tip* shows it as a
  ring, and with *Pull* the ring holds together: `"swirl": 1.3, "pull": 2.2`.
- *Ride the flow* moves a spark with the picture under it, as far away as it is.
- *At the border* also counts the room's front and back wall.

A **solid** mesh or wireframe listed before them hides the sparks behind it, so
they can circle a planet, fall through a ring or sink behind hills. It needs
*Solid* and `"blend": "over"`, as for hiding anything; what has no *Solid* hides
none. Its outline is a little coarse, a few pixels on a 1080-line screen. Give
the solid layer and the sparks the same *Distance*, or they don't move as one.

Sparks keep to no path of their own: *Swirl* and *Pull* only bend their way. To
have them run along something, lay a wireframe in `dots` on it with an opacity
of 0.002, too faint to see but enough to shed sparks, and give them a short
*Lifetime*, so they are gone before they stray. Toboggan's run down its slides
that way.

Depth pays where something shows it: an orbit, a turning camera, a solid in the
middle. A round burst looks the same with it and without.

### Vectors

A grid of short strokes, each pointing the way the picture is flowing at
that place. `"type": "vectors"`.

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Columns, Rows | `cols` `rows` | 28, 16 | 2 to 64, 2 to 48 | How many strokes |
| Length | `length` | 1 | 0 to 8 | How long a stroke is for a given speed of flow |
| Thickness | `thickness` | 1.5 | 0.5 to 12 | Line width in pixels |
| Dots only | `dots` | off | | Marks each place with a dot instead |

Vectors draw nothing of the music. They draw the motion itself, so they
only do anything in a preset whose feedback moves. They are the quickest way
to see what a `pixel` flow is doing while you write it, and worth keeping
faintly in the finished picture.

## 9. Colors and palettes

A color is text, one of:

| | |
|---|---|
| `"#ff2d95"` `"white"` `"black"` | A fixed color |
| `"accent"` `"foreground"` `"red"` `"cyan"` … | A color from the desktop theme, which follows the theme live |
| `"palette(formula)"` | A point on the preset's palette |
| `"hsv(h, s, v)"` `"rgb(r, g, b)"` | Each part a formula from 0 to 1 |

The theme's colors are `accent`, `foreground`, `background`, `selection`,
`muted`, `red`, `orange`, `yellow`, `green`, `cyan`, `blue`, `magenta`,
`brown`, `bright_red` to `bright_magenta`, `dark_foreground`, `light_foreground`,
`bright_foreground`, `dark_background`, `darker_background` and
`lighter_background`.

**The palette** is the top-level `"palette"`: a name or your own list,
`["#000000", "accent", "#ffffff"]`. The names are:

| | |
|---|---|
| `theme` `accent` | Built from the desktop theme, and follow it live |
| `fire` `ocean` `ice` `gold` `magma` `viridis` `lagoon` `forest` `dusk` `arctic` `amethyst` `copper` `phosphor` `sepia` `steel` `rose` `abyss` `nova` `jade` `crimson` `sulfur` `cobalt` `cividis` `noir` `storm` `blacklight` `sakura` `washi` `biolume` `vesper` `orchid` `ultraviolet` `graphite` `absinthe` | Run from dark to bright, which is what Colorize wants |
| `neon` `sunset` `aurora` `vapor` `acid` `rainbow` `cyber` `candy` `tropic` `retro` `carnival` `bauhaus` `citrus` `spectral` `reef` `autumn` `riso` `peacock` `mesa` `wisteria` | Bright all the way round, for coloring layers apart |
| `twilight` | Pale, down through dark and back up: its ends meet, so a palette that keeps turning has no seam |
| `phase` | Every hue at about the same brightness, so a palette that keeps turning changes color without pulsing |
| `opal` | Pale all the way round, for a glow that changes color but never darkens; its ends meet too |
| `hologram` | Light and bright all the way round, like the foil of a hologram turning; its ends meet too |
| `turbo` | A rainbow from the plotting world, dark blue up through cyan, green and yellow and down through orange to dark red: dark at both ends and brightest in the middle |
| `contour` `inkwell` `topo` `agate` `lacquer` `chrome` | Dark and light in turn, bright at the end: under Colorize a fading trail passes through every band, so the screen is drawn in contours. `lacquer`, in magenta, silver and teal, shines like a lacquered surface with Relief; `chrome`, a night sky down to a white horizon over a plum, magenta and orange ground, is the eighties' chrome |
| `mono` | Black to white |
| `duotone` | Night violet to coral, the same two-color way |

A palette is a strip of colors that blends from each to the next and then
round to the first again. `palette(0)` is its start, `palette(0.5)` halfway along, and
because it is a loop the number can keep growing. The loop also means that
`palette(1)` is `palette(0)` again: on a palette that runs from dark to
bright, 1 is the darkest color, not the brightest. The last of n stops sits
at (n − 1)/n, so 0.857 is the brightest of seven.

That loop is why nearly every color in a built-in preset is a
`palette(...)`:

- `palette(t)` spreads the palette along a wave, across the bars, or over
  the copies of a shape.
- `palette(t + time*0.1)` does the same and keeps it moving.
- `palette(0.2)`, `palette(0.5)`, `palette(0.8)` on three layers gives them
  three colors that belong together.
- `palette(i)` gives every spark its own.

A color box takes `palette(...)`. Code, which works with one number at a time,
takes the same color in three: `palette_r(0.3)`, `palette_g(0.3)` and
`palette_b(0.3)`. In point code, `r = mix(r, palette_r(0.8), v)` and the same for
`g` and `b` turns a line toward another of the palette's colors where it is loud.
`shade` code can call them for every pixel, but a color that is the same all over
the picture is worked out once in `frame` (`skyR = palette_r(0.1)`), as Monowire
does with five.
In `pixel` the palette can steer the flow: Litmus turns the picture one way where
the palette is red and the other way where it is blue, so with another palette it
moves differently as well.
Trade Winds makes a wind of all three: red blows right, green up and to the left,
blue down and to the left. In `point` code the palette can be a shape: Gamut sets
each color where its hue points and ties them with threads, so another palette is
another figure.

A preset colored this way looks right under any palette, including the one
picked for every preset in the settings. A preset with fixed `#` colors
ignores both. Prefer the palette and the theme's names.

While the editor is open, the preset's own palette shows, whatever the
settings and drifting colors would put in its place, so a palette you
pick there is the one you see. They come back when the editor closes.

The preset list's color filter goes by the palette too. Each stop pulls
toward its hue as hard as it is colorful, so black, white and grays pull
not at all, and the hue that wins puts the preset among the reds (and
pinks), oranges (and yellows), greens, blues (and teals) or violets. When
the stops pull different ways and no hue wins clearly, it goes under many
colors; with hardly any color at all, under grays; and a palette that
names a theme color goes under the theme. Your own list of colors is
sorted the same way, as soon as the preset is saved. A preset whose layers
use fixed `#` colors is still sorted by its palette.

## 10. Background

`"background": { … }`, on the **Look** tab. It is drawn fresh every frame
behind the picture and shows only where the picture is dark, so it never
smears and never fights the layers. In glass mode the desktop takes its
place.

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| Style | `style` | `none` | | `gradient`, `nebula`, `stars`, `grid`, `rays` or `plasma` |
| Brightness | `intensity` | 0.4 | 0 to 2 | How bright it is |
| Palette start | `tint` | 0 | 0 to 1 | Where on the palette its colors begin |
| Palette span | `spread` | 0.3 | 0 to 1 | How much of the palette it uses from there |
| Detail | `scale` | 1 | 0.2 to 5 | How fine its features are |
| Speed | `speed` | 1 | 0 to 5 | How fast it moves |

A background gives a sparse preset somewhere to be. `gradient` is a soft
wash, `nebula` drifting clouds, `stars` a field of them at three depths,
`grid` a floor running to the horizon, `rays` beams from the middle, and
`plasma` slow colored swells. Keep it dim (0.2 to 0.4) so the layers stay
the subject, and let the lowest sounds breathe through it:
`"intensity": "0.25 + 0.2*sub_att"`.

## 11. Finish: the post settings

`"post": { … }`, on the **Look** tab. These work on the finished picture on
its way to the screen and never touch the feedback, so they cannot build up
or smear. The editor shows them under four headings, in the order they are
applied, with the `shade` code and the background between Color and Screen.
Inside a heading the settings presets change most come first; where the
order inside one matters, Mirror comes before Kaleidoscope, Relief and Edges
before the bloom is added, and Colorize before the rest of Color.

| In the editor | In the file | Default | Range | What it does |
|---|---|---|---|---|
| **Fold and copy** | | | | |
| Kaleidoscope | `kaleido` | 0 | 0 to 16 | Folds it into this many mirrored wedges |
| Kaleidoscope angle | `kaleidoAngle` | 0 | | Turns the wedges |
| Mirror | `mirror` | `none` | | Reflects the picture: `x` copies the left half onto the right, `y` the bottom half onto the top, `quad` the bottom-left quarter into all four, so draw on the side that is kept |
| Ripple bend | `rippleBend` | 0 | 0 to 1 | Shows the picture through the waves that drawing makes, as through water |
| Color fringe | `chroma` | 0 | 0 to 3 | Pulls red and blue apart toward the edges |
| Echo | `echoAlpha` | 0 | 0 to 1 | A second copy of the picture over the first |
| Echo zoom | `echoZoom` | 1 | 0.25 to 4 | The size of that copy |
| Echo flip | `echoFlip` | `none` | | Flips the copy: `x`, `y` or `xy` |
| **Light** | | | | |
| Bloom | `bloom` | 0.5 | 0 to 3 | Glow around the bright parts |
| Bloom threshold | `bloomThreshold` | 0.55 | 0 to 1.2 | How bright something must be to glow |
| Relief | `relief` | 0 | 0 to 1 | Lights the picture as a surface: embossed, metallic, wet |
| Light angle | `reliefAngle` | 2.36 | | Where that light comes from; 2.36 is the top left |
| Edges | `edges` | 0 | -1 to 1 | Lines where the light changes fastest: glowing above 0, dark below |
| **Color** | | | | |
| Colorize | `colorize` | 0 | 0 to 1 | Replaces colors with the palette, by brightness |
| Palette shift | `colorShift` | 0 | -1 to 1 | Slides that coloring along the palette |
| Palette curve | `colorCurve` | 1 | 0.2 to 4 | Bends it toward the dark or the bright colors |
| Saturation | `saturation` | 1 | 0 to 2 | 0 is black and white |
| Contrast | `contrast` | 1 | 0 to 2 | Pushes darks and lights apart or together |
| Brightness | `brightness` | 1 | 0 to 3 | Multiplies the whole picture |
| Gamma | `gamma` | 1 | 0.3 to 3 | Lifts or sinks the middle tones |
| Hue | `hue` | 0 | | Turns every color, in radians |
| Solarize | `solarize` | 0 | 0 to 1 | Middle tones brightest, light and dark turned down |
| Invert | `invert` | 0 | 0 to 1 | Mixes in the negative |
| **Screen** | | | | |
| Vignette | `vignette` | 0.3 | 0 to 1.5 | Darkens the corners |
| Grain | `grain` | 0 | 0 to 0.5 | Film grain |
| Scanlines | `scanlines` | 0 | 0 to 1 | Dark horizontal lines |

The `shade` code runs after everything under Color, and the background is
added after that, so neither colorize nor `shade` changes the background.
Screen comes last and lies over both.

**The logic of the ones that matter most.**

*Bloom* is why a thin line looks like light instead of a drawing. It lifts
whatever is brighter than the threshold and spreads it. Too much of it
turns every preset into the same fog; 0.7 to 1.2 suits most.

*Colorize* is a different way of coloring a whole preset. Instead of giving
each layer a color, draw everything in white and let colorize map brightness
onto the palette: the dim ends of trails take the palette's first colors and
the bright cores its last. Fire, ice and anything that should look like one
material are made this way. *Palette curve* decides how much of the picture
is in the dark colors, and a slowly moving *Palette shift* keeps it alive.

*Relief* gives the picture depth: its brightness is read as the height of
a surface and lit from one side, so soft trails turn to lacquer, brushed
metal or wet glass. The highlights take the color under them, so a red
stays red where it shines. It reads
best on a full picture with soft gradients (warp, blur, light flow); on a
few thin lines on black there is little surface to light. A *Light angle*
that moves (`"time*0.4"`) makes the surface shimmer. A banded palette
under Colorize (`lacquer`, `agate`) gives it bands of shine.

*Edges* draws lines where the light changes fastest. Above 0 they glow in
their own color, an engraving; below 0 they are drawn dark, the veins and
cracks of an edge-detecting shader, which show best on a bright picture.

*Ripple bend* looks at the picture through the water that ripple flow
describes: what moves or flares sends waves out, and everything they pass
under bends. The trail itself is left alone. 0.5 is clear on broad shapes;
thin lines break up before that, so give them less.

Ripple flow and ripple bend read the same water, so one costs about half a
millisecond a frame on a small graphics card and the other little more.

*Solarize* swings each color toward its opposite where it is brightest.
Held, it is harsh; as a flash (`"beat"`) it is a jolt on the beat.

*Mirror* and *Kaleidoscope* make symmetry out of anything. They only fold
the finished picture, so the layers and the feedback underneath stay as
they are. With a kaleidoscope of N wedges only the slice just above the
positive x axis is ever seen, so that is where to draw.

*Echo* lays a zoomed or flipped copy over the picture, which doubles the
detail for nothing.

*Vignette*, *grain* and *scanlines* are the frame round the picture. A
little vignette (0.4 to 0.6) holds the eye in the middle.
Grain at 0 still leaves noise of a single step of brightness, too faint to
see, which keeps dark gradients smooth. Glass mode goes without it.

## 12. Building one from nothing

The plan: three rings, each moving to a different part of the music, in a
slow tunnel, shedding sparks.

**Start with the motion and one thing to see.** Nothing can be judged until
there is light for the feedback to work on.

```json
{
  "name": "Three Rings",
  "palette": "sunset",
  "feedback": { "decay": 0.95, "zoom": 1.012, "edge": "black" },
  "layers": [
    { "type": "wave", "shape": "circle", "radius": 0.5, "scale": 0.05,
      "color": "palette(0.3)" }
  ]
}
```

`trance render "Three Rings" --sheet 4` shows a ring with a trail streaming
outward from it. The zoom is small so the trail is short and dense.

**Give it a range of the music.** The ring should swell with the bass line,
which is `low`. Size is motion, so use the smoothed one:

```json
"radius": "0.5 + 0.06*low_att"
```

and let the plain one flash its thickness: `"thickness": "2 + 2*low"`.

**Add the other two, each on its own range.** Copy the layer twice. A
smaller ring for the leads and the smallest for the cymbals, each a
different point on the palette:

```json
{ "type": "wave", "shape": "circle", "radius": "0.32 + 0.05*highmid_att",
  "scale": 0.04, "thickness": "1.5 + 2*highmid", "color": "palette(0.55)" },
{ "type": "wave", "shape": "circle", "radius": "0.16 + 0.04*min(air_att, 2)",
  "scale": 0.03, "thickness": "1 + 1.5*air", "color": "palette(0.8)" }
```

The cymbals' range is often empty and then leaps, hence the `min`.

**Make them turn, each at its own pace.** This needs something that builds
up, so it goes in `frame`:

```json
"frame": "turn1 = turn1 + dt*(0.1 + 0.5*low_att)\nturn2 = turn2 - dt*(0.2 + 0.7*highmid_att)"
```

and the rings take `"angle": "turn1"` and `"angle": "turn2"`. Now each ring
turns faster while its instrument plays and coasts when it rests.

**Bend the motion.** A flat zoom is a plain tunnel. One line of `pixel`
makes rings at different distances turn against each other:

```json
"pixel": "rot = 0.01*sin(rad*5 - time*0.5)"
```

**Let it shed sparks that ride the flow.** Listed after the waves, so they
are born on them:

```json
{ "type": "particles", "emit": "wave", "rate": "60 + 900*beat",
  "flow": 1, "speed": 0.05, "life": 3, "size": 2,
  "color": "palette(i)" }
```

**Finish it.** A dim background for the dark, glow, and the middle kept
from burning out:

```json
"background": { "style": "nebula", "intensity": "0.2 + 0.15*sub_att" },
"post": { "bloom": 0.9, "vignette": 0.5 }
```

with `"darkenCenter": true` in the feedback. Run `trance check` and the
preset is done. Every built-in preset was made in these same steps, and
`trance show` prints any of them: Strata, Clockwork and Pendulum each have
one layer for each of the six ranges.

### Compiling a JSON from a mockup

1. **Decompose and measure back-to-front**

   List every distinct object in the image from the background forward and
   estimate its coordinates in Trance’s screen space (y from -1 to 1, x from
   -aspect to aspect). If a scene looks rich, it’s almost always because it’s
   10–20 simple elements stacked cleanly, not one complicated layer.

2. **Route each object to the right tool (not the closest-sounding one)**

   Instead of forcing a shape or wireframe to do something it’s bad at, assign
   each item from the list to the mechanism that handles it best:

   - Crisp silhouettes, skies, water reflections, halos, or materials → `shade`
     (exact per-pixel math and distance fields, zero smear).
   - Rings, ripples, rain, ticks, orbits, or architectural light slits → `wave`
     with `"shape": "custom"` and point code (using `a = 0` to lift the pen
     between separate lines).
   - True 3D perspective surfaces or faceted solids → `wireframe` (`solid: true`,
     `fill`) or `mesh` with real lighting (`lightX/Y/Z`).
   - Organic branching, smoke, or history → `feedback` (`zoom`, `blur`,
     `sharpen`, high `decay`).

3. **Set the feedback and blend rules before writing layers**

   A long decay is the fastest way to turn a sharp mockup into fog. If the mockup
   is crisp, lock `"zoom": 1.0` and `"decay": 0.35–0.48` right away. For
   layers, default to `"blend": "max"` on glowing lines so they don't burn out
   to flat white or get dimmer at 144 fps, and `"blend": "over"` on any solid 3D
   geometry.

4. **Build the `frame` block and wire the music**

   Write the shared math once in `frame`:

   - The silence-safe `idle` swell so the preset never freezes when the audio
     stops.
   - Capped narrow frequency bands (`sub_s`, `low_s`, `lmid_s`, `hmid_s`,
     `pres_s`, `air_s`).
   - `dt`-based accumulators (like `spin = spin + dt*(base + amount*low_s)`) so
     rotation and drift speed up smoothly with the music without jittering or
     jumping backwards.
   - One frequency band per visual element, driving motion (radius, speed,
     height, reach) rather than just brightness flicker.

5. **Order the layers and check for engine traps**

   - Order matters: Skies or backgrounds go before solid 3D layers so the solids
     properly occlude them; particles go immediately after the wave or mesh they
     emit from.
   - Bloom vs. shade: Since `shade` runs after `post.bloom`, anything that needs
     real glow goes in a `layers` entry, while anything painted in `shade` gets
     its own mathematical halo (`0.005 / (abs(d) + 0.005)`).
   - Naming hygiene: Don't give your own variables a name the engine already
     uses. A feedback name (`sy`, `cx`, `rot`) changes that setting, and a point
     name (`g2`, `a2`, `r2`) is overwritten by every layer. `trance check` warns
     about a point name, but about a feedback name only if the file sets that
     setting too.

## 13. When it looks wrong

| What you see | Why | What to do |
|---|---|---|
| It burns out into flat patches | `add` light piling up on a long decay | Give the dense layers `"blend": "max"`, or lower `decay`, the layers' `alpha` or `bloom`; turn on `darkenCenter` if it is the middle. `trance render --json` reports `clipped`, the share at the top |
| It stutters | Too much drawn a frame: a shape with hundreds of copies, many sides and a border, or copies far larger than the screen drawn over each other | `trance render --json` reports `ms` and `vertices` a frame; the built-ins stay under about 65000 vertices. Fewer copies or sides, or no border, cut vertices; smaller shapes cut the time. Point code run for thousands of points costs as well. To find what is slow, take out one layer at a time |
| It is fine at first and tears into stripes after hours | An angle in `pixel` or `shade` has grown past what the graphics card can take | Keep it small in `frame` with `mod` ([section 5](#5-code-blocks)) |
| It is nearly black | Decay too low for thin lines, or opacity tied to a range that is silent | Raise `decay` or `thickness`; give the opacity a resting value (`0.3 + 0.5*x`) |
| It freezes when the music stops | All its motion is multiplied by a loudness, which is 0 in silence | Give it a resting value, or a swell for silence ([section 3](#3-listening-to-the-music)) |
| It jitters | Motion driven by a plain loudness | Use the `_att` one |
| It hardly reacts | The amounts are too small beside the resting values | Double the number in front of the loudness |
| One layer sometimes leaps off the screen | A narrow range that was empty has just sounded | `min(range_att, 2)` |
| It looks the same as every other preset | Too much bloom and too little structure | Lower `bloom`; give the motion a `pixel` flow |
| A hard seam down the screen | `edge` is `wrap` and the two sides don't match | Use `mirror` or `black` |
| The trail is a row of separate copies | The picture moves further each frame than the layer is thick | Add `blur`, slow the motion, or thicken the layer |
| A fade or size along a layer does nothing | It uses `t`, `i` or `v` in a setting other than the color, where they are 0 (`check` warns) | Use `a` in the `point` code instead ([section 8](#8-layers)) |
| `Unknown variable` | A name is read that nothing ever assigns | Assign it in `init` or `frame`, or fix the spelling |
| A layer turns one color, or `check` says `'band' is a function` | In `point` and shape code `r` `g` `b` `a` (and `r2` `g2` `b2` `a2`) are the color, so a variable of your own called `r` paints with it; function names can't be assigned at all | Give the variable another name |
| Something meant to turn or move stands still, and `check` says `'a2' is set by every layer` | A variable of your own has a point name, which each layer sets again | Give the variable another name |
| The trail is squashed, stretched or slides away | A `frame` variable has the name of a feedback setting (`sy`, `cx`, `dx`, `rot` …) and so sets it | Give the variable another name |
| A setting set in code does nothing, and `check` says `'bloom' is set here, but nothing reads it` | Only the Motion settings can be set from code; anything else of that name is a variable of your own | Set it in its box. In a shape's copy code, a copy's opacity is `a` |
| A Motion box does nothing, and `check` says `frame sets zoom without reading it` | `frame` runs after the box and sets the setting again | Keep one of the two, or start from the box: `zoom = zoom + 0.02*bass_att` |

`trance check` names the setting each problem is in, for example
`feedback.zoom: Unknown variable 'basss'`, and unknown settings are
reported as warnings rather than ignored. So is a number past what the engine
draws: `decay` and the opacities are held to 0 to 1, `zoom` and the
stretches to at least 0.01, and the counts (samples, bars, copies, rows,
particles) to the largest the editor offers, and a line's `thickness`, a
border's `borderWidth` and a particle's `size` to twice the editor's top. A
camera's `distance` is held to at least 0.2, and a particle's `life`, a
terrain's `depth` and a shape's `texZoom` to at least 0.05. So
`"decay": 1.2` warns that it draws as 1. The editor's other ranges are only
where its sliders stop; a number past them does what it says.

`ms` depends on the computer, and on how fast it happens to be running: a
laptop's changes by half from one minute to the next. Compare instead. Render
a preset you know is fine, such as Interstate, and yours in turn, a few times,
with no Trance window open and nothing else working.
