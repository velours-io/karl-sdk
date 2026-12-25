# KARL plugin SDK

Write C++ / OpenGL / OpenSceneGraph code that KARL loads at startup: a plugin
can draw anything on the whole display or part of it, and own any key or knob.

The contract is one header, [`include/karl/sdk.h`](include/karl/sdk.h). Read it
first. `include/karl/traces.h` is the flex PCB's copper under the display, for
designing around it. `include/karl/side_menu.h` is a ready-made menu (below).
Using an AI coding assistant? Point it at
[`AGENTS.md`](AGENTS.md).

The SDK is for KARL only: see [LICENSE](LICENSE). Plugins you write are yours.

Building pages, not code? [`configs/`](configs/README.md) describes
`controls.json` with an example of each feature, for people and LLMs.

## How it works

- A plugin is a shared library exporting `karl_plugin()`, which returns a
  `karl::sdk::Plugin`: a name, a version, and the control types it adds.
- KARL loads every plugin installed on it at startup. Install them from the
  KARL Configurator (below); KARL updates keep them.
- `controls.json` uses it like a built-in plugin:
  ```json
  "plugins": ["fleet-game"],
  "pages": [{ "id": "fleet", "type": "Page", "controls": [{ "type": "FleetGame" }] }]
  ```
- Each control of a plugin's type is a **surface**. KARL calls `create` with a
  `Host` table, an `osg::Group` root and the control's JSON, then `frame` with
  every key and knob each frame while the page shows, then `destroy`.
  `tick`, if set, runs every frame whatever page shows (a clock, a fade).
- Tempo and transport: `clock` gets MIDI clock (incoming, or KARL's own
  Clock control): Start, Stop and the 24 ppqn count. Live's transport comes
  as the `live:transport` event (playing, tempo, song position) through
  `subscribe`, and `live:transport:set` starts or stops Live; see
  `LIVE_TRANSPORT` in `sdk.h`. Needs the `ableton` plugin active.
- `dataDir()` is a folder of the plugin's own that survives restarts and
  updates.
- Where a control goes: `"link"` (its top left knob) and `"span"`
  (`[columns, rows]` of knobs) give the surface those knobs' squares; without
  them it has the whole display (`"x"`, `"y"`, `"width"`, `"height"` in pixels
  also work). The rest of the page works as usual. An RTT camera of your own
  under a partial surface inherits its scissor: set your own on it.
- Its keys: `"keys": {"play": ["BUTTON_BOTTOM", 0], ...}`, one per role, and
  `karl::sdk::configKey(host, "play")` gives the key's index. A big key
  (`claimKey(..., 2)`) reports either of its slots on that index.
- A manifest (below) lets the KARL Configurator place all of this for the
  user: they pick the control and click where it goes.
- Keys and knobs are free: `claimKey` / `claimEncoder` take any of them at any
  time, and KARL's own control there goes quiet until `releaseKey` /
  `releaseEncoder` or the end of the surface. `Input` always carries all of
  them.
- A claimed key shows its `setColor` as a line along its inner edge.
  `setKeyStyle` changes that: `FILLED` fills the whole key (on, and meant to
  be seen), `PLAIN` drops the line (a key that is never on, as BACK), `MUTED` drops it and greys the label (nothing to do now). `setKeySlide` moves
  a key's label sideways, for a label sliding in from the screen's edge.
- A menu: `SideMenu` in `karl/side_menu.h` slides one panel in from any edge
  (`edge`), with a name a key and an icon or none, and turns the opener's
  burger into a cross, or keeps your own `icon` there, with `openName` under it
  (a trash can that asks CONFIRM?). `size` 1 covers that edge's keys; each one
  more adds a column of knobs (from the left or right) or a row (from the top or
  bottom), with the keys at both ends of it. `setItem` writes on any key it covers,
  `content()` holds what you draw for its knobs, `covers` and `coversKnob` say
  what is the menu's now. Call `acted()` once a key of it has done its job: that
  closes it, unless `Options::closeOnAction` is false (a menu of settings). Leave it
  out for a grey key and for one that asks CONFIRM? first, and when it returns true
  keep the rest of that press from the key that is back underneath. It only draws: claim the keys and knobs and read them
  as usual. Any KARL can run it. For controls that only send MIDI, OSC or Live
  values, KARL's own `Menu` control does this with no plugin
  (`configs/17-menus.json`), with the same look from the same header.
- Text: `makeText` for KARL's look, or `fontPath` and plain `osgText`.
- KARL's own controls: `addControl` places an Encoder, a Button or a
  MultipleEncoder written as in `controls.json`, drawn and played exactly like
  KARL's, so a plugin looks like the rest of the panel without drawing a knob.
  Its ids are the plugin's: `controlChanged` reports a turn or a press,
  `setControlValue`, `setControlName`, `setControlColor`, `setControlText`
  (the readout, e.g. a dB value) and `selectEntry` change it. MIDI stays off
  unless the JSON turns it on.
- OSC in: `watchOsc(target, address)` (a `*` at the end watches every address
  it starts with) brings what the target sends through `oscIn`, the configurator
  carrying it; `sendOsc` sends. SysEx in comes through `sysexIn`.
- Pages of its own: `Plugin::pages` is a JSON array of pages, added to the
  project while the plugin is on, as a built-in's are.
- `scrollEdge` answers ALT and a long press on an edge, to scroll what the
  plugin shows.
- Live's object model: `liveCall(ns, nsid, name, args, request)` calls any
  verb or Live API method the KARL remote script reaches (see
  `docs/ableton-integration.md` in the KARL repository) and answers through
  `liveReply`; `liveWatch` brings a property's changes through `liveChanged`,
  and `liveMeter(trackId)` a track's output level, 0..1, the same way.
  `liveConnection` says when Live comes or goes; every watch ends then. Needs
  the `ableton` plugin active.

Only plain data, `const char *` and osg types cross the boundary. The tables
are append-only, so a plugin keeps working across KARL releases until
`KARL_SDK_ABI` changes (new compiler or OSG on the OS image). KARL logs and
skips a library built for another ABI.

## Build on your KARL

KARL builds plugins itself: its OS has the compiler, CMake and the libraries,
so a plugin always matches the KARL it runs on. Connect KARL over USB and open
the KARL Configurator, then send the plugin's folder from a terminal:

```bash
cd examples/pocket-seq
tar czf - --exclude='build*' --exclude=dist --exclude=.git . \
  | curl -s --data-binary @- "localhost:4780/build?name=pocket-seq"
```

KARL shows the build on its display (upload, configure, compile, link,
load), then loads the plugin without a restart and shows its page. The answer
is JSON: `ok`, the `page` it shows, the `errors` with `file`, `line` and
`message`, and the end of the build `log`. A failed build answers HTTP 422,
and KARL shows the first errors until any key is pressed.

The page it shows, first found of: the folder's `sim.json` (a
`controls.json`), a page of yours that already uses the plugin, the plugin's
own `pages`, or a page made from the manifest (a knob block at the bottom
left, its keys under it). That page is shown, not saved: your `controls.json`
stays as it was, and the next start or configurator change brings it back.
The built library stays installed.

`tar` and `curl` come with macOS, Windows 10 and later, and Linux. The same
local API:

```bash
curl -s localhost:4780/shot -o shot.png                       # the display now
curl -s -d '{"cmd":"turn","link":["ENCODER_ROW_2",0],"steps":5}' localhost:4780/probe
curl -s -d '{"cmd":"click","link":["BUTTON_BOTTOM",0]}' localhost:4780/probe
curl -s -d '{"cmd":"snapshot"}' localhost:4780/probe          # page, values, LEDs
curl -s "localhost:4780/log?lines=200"                        # KARL's log, host->log lines too
curl -s localhost:4780/                                       # this list
```

Knob rows count from the top (`ENCODER_ROW_0`), positive steps turn
clockwise. With more than one KARL connected, add `&karl=<its serial port>`.
Needs KARL 0.1.85 and KARL Configurator 0.1.16 or later. Only this computer
reaches the API (127.0.0.1).

Your own project is a `CMakeLists.txt` that includes
`$KARL_SDK/cmake/KarlPlugin.cmake` and calls `karl_plugin(<name> <sources...>)`;
copy one of the examples to start.

## Build in Docker

Without a KARL at hand, a Docker image holds the same compiler and libraries:

```bash
cd examples/pocket-seq
docker run --rm -v "$PWD":/src ghcr.io/velours-io/karl-sdk:abi1
# -> dist/pocket-seq.so
```

`karl-build clean` as the command starts from scratch, and `bash` gives a
shell in the image. Install the `.so` from the configurator (Install, below).

The image tag is the ABI: `abi1` builds plugins for every KARL with
`KARL_SDK_ABI` 1.

## Try it in the simulator

Without a KARL, the Docker image runs KARL's app on your computer, with the plugin loaded, in a
browser tab:

```bash
docker run --rm -it --name karl-sim -p 6080:6080 -v "$PWD":/src ghcr.io/velours-io/karl-sdk:abi1 karl-sim
# -> http://localhost:6080/vnc.html?autoconnect=1&resize=scale
```

- Click keys, scroll or drag over knobs (up turns clockwise), hold shift for
  ALT.
- The flex PCB's copper is drawn in red and the knobs as outlined black discs:
  what the panel hides or crosses on a real KARL (Designing for the panel).
- The page comes from `sim.json` in your folder (a `controls.json`), or is
  made from the plugin's manifest: a knob block at the bottom left, its keys
  under it.
- Run the build command again in another terminal and the simulator starts
  again with the new library.
- From a script, or a coding assistant, while it runs:
  ```bash
  docker exec karl-sim karl-ctl click BUTTON_BOTTOM 0   # press, release, alt-click
  docker exec karl-sim karl-ctl turn 2 0 5              # row, column, steps (+ clockwise)
  docker exec karl-sim karl-ctl shot shot.png           # into your folder
  docker exec karl-sim karl-ctl log                     # KARL's log, plugin messages included
  ```

It renders in software, so it is slower than KARL and has no knob feel, LED
colours, MIDI ports, Live or configurator. Check a plugin on a real KARL before
you share it.

## Install

In the KARL Configurator, with KARL connected over USB: Extensions, then
Install from a file, pick the `.so`. KARL checks it (a KARL plugin, the right ABI)
before it goes in, then Restart KARL loads it. Add the plugin's name to
`plugins` in your project and its control types to a page, as above.

The same screen shows which plugins are on this KARL, why one was refused, and
removes them. A plugin keeps its `dataDir()` when it is removed.

If KARL stops within 10 seconds of starting with plugins on, the next start
skips them all and the configurator says so: remove the plugin at fault, then
restart. Its controls are left out of the pages until then; the rest loads.

## Manifest

`Plugin::manifest`, optional, is a JSON string that describes each control
type for the configurator. With one, a control is added from Add control and
placed on the grid, and its options get a form; without one, it is written by
hand in the JSON tab.

```json
{
  "label": "Pocket Seq",
  "description": "A 16 step sequencer on four knobs and two keys.",
  "category": "midi",
  "controls": [{
    "type": "PocketSeq",
    "name": "Pocket Seq",
    "description": "Step, pitch, velocity and octave on four knobs.",
    "footprint": {"knobs": [2, 2]},
    "keys": [{"role": "play", "label": "PLAY / STOP", "size": 2}],
    "reserved": [],
    "fields": [
      {"name": "bpm", "label": "Tempo", "type": "number", "default": 120, "min": 20, "max": 300, "group": "Clock"}
    ]
  }]
}
```

- `category`: `live`, `midi`, `mixer`, `show` or `tools`.
- `needs`, optional: what has to be there for it to work, one line each (a
  device on a port, software on the computer).
- `minKarl`, optional: the oldest KARL it works with, e.g. `"0.1.83"`.
- `footprint`: `{"knobs": [columns, rows]}` for a block the user places,
  `{"page": true}` for the whole page, or `{"reserved": true}` for only the
  slots in `reserved`.
- `keys`: the roles the configurator assigns, near the block, as `"keys"` in
  the control. `size` 2 is a big key.
- `reserved`: slots the control always takes itself, as `[edge, slot]`, for a
  whole-page control that lays out keys of its own (see fleet-game).
- `fields`: options, `number`, `select` (with `options`), `toggle` or `text`,
  written into the control under their `name` with their `default`.
- `settings`, optional and beside `controls`: options of the whole plugin in a
  project, shown in its Extensions page. They are saved in the project's
  `pluginSettings` under the plugin's name, and every control of the plugin
  gets them as keys of its own config (KARL 0.1.87): give them names no field
  has. One `type` for now, `keys`: a row of `slots` keys the user fills from
  `options` (each a `value` and a `label`), saved as a list with `null` for an
  empty key; `default`, the row without a choice; `fixed`, the names of the
  keys after them the user cannot change; `presets`, buttons that set the whole
  row, each with a `label` and a `value` (`null`: back to the default).

## Designing for the panel

- Knobs stand on the glass: a disc of 48 px radius around each knob centre
  (`Host::encoderCenter`) is hidden. Put nothing there that has to be read.
- The flex PCB's copper crosses the display as thin dark lines. Every segment
  is in `include/karl/traces.h`, and the simulator draws them in red. Going
  under them is fine when it is a choice: keep small text and fine detail off
  them, or use them, as fleet-game does for its sonar grid.

## Rules

- Everything runs on KARL's UI thread. Keep `frame` short.
- A crash in a plugin takes KARL down with it. Libraries are never unloaded:
  a plugin built on KARL is swapped in beside the old one, which stays in
  memory until KARL restarts. Stop your own threads in `destroy`.
- Plugins run with the app's rights. Install only what you trust.
- `tick`, `clock` and the Live transport events need KARL 0.1.78 or later
  (`KARL_SDK_VERSION` 1.1); `configKey`, the manifest and placing by knob need
  0.1.79 (1.2); KARL's controls in a surface, OSC and SysEx in, edge scrolling
  and `Plugin::pages` need 0.1.83 (1.3); Live's object model needs 0.1.85
  (1.4); `setKeyStyle` and `setKeySlide` need 0.1.86 (1.5); `setPlainCorner`
  needs 0.1.87 (1.6). An older KARL loads the plugin and
  ignores what it lacks: check a 1.3 `Host` function with
  `KARL_HAS(host, addControl)` before calling it, and set `"minKarl"` in the
  manifest so the configurator says which KARL it needs.

## Examples

The extensions Velours Devices ships are built the same way, in
[`software/extensions/`](../extensions/) of the KARL repository: RME TotalMix
(KARL's controls fed by OSC, edge scrolling), microKORG XL (pages of its own,
SysEx both ways) and the step sequencer (MultipleEncoders, keys and a grid it
draws).

[`examples/pocket-seq/`](examples/pocket-seq/): a 16-step sequencer on part
of a page, the rest of the page staying normal KARL controls. Give it a 2x2
block of knobs (`"link"` and `"span": [2, 2]`, which the configurator writes
when you place it); it finds the four knobs under it. Top left picks the
step, top right its pitch (past B goes to the next octave), bottom left its
velocity, bottom right its octave; turning one of the last three turns the
step on and, while stopped, plays it. The steps are a 4x4 grid in the gap
between the knobs, coloured by pitch and lit by velocity, the playhead
flashing as it passes. Two big keys (`"keys": {"play": [...], "step": [...]}`):
PLAY / STOP, flashing on the beat, and the selected step on / off (ALT: a
random pentatonic pattern, hold: clear). `"midiPort"`, `"midiChannel"`.

`"sync"` picks what drives it, and ALT + PLAY cycles through them, shown
along the top:
- `internal` (default): its own tempo, `"bpm"`. Runs in `Surface::tick`, so
  it keeps playing on other pages.
- `midi`: MIDI clock, incoming or from a KARL `Clock` control. PLAY arms it
  (amber WAITING until a clock runs); Start plays from the top, Stop or half
  a second without ticks stops it. The tempo shown is measured off the ticks.
- `live`: Live's transport and tempo. PLAY starts and stops Live; a start
  lands in phase with Live's song position. For tight sync, send Live's MIDI
  clock and use `midi`.

The pattern, the selected step and the sync are saved to
`plugins/pocket-seq/<id>.json` a second after each change (`"id"`, default
`pocket-seq`), and win over the config at the next start.

[`examples/orbits/`](examples/orbits/): polyrhythms set by hand, one orbit
per knob under the surface (a 4x2 block from the configurator, any block or
the whole page by hand). A planet goes round each orbit a set number of times
a bar, clockwise from 12 o'clock on the downbeat, and plays the orbit's note
as it passes a marker. The marker is the knob's absolute angle, so turning it
moves where in the cycle the note falls; `"snap"` (default 16) rounds it to
that many places a turn, 0 leaves it free. Orbits that fire together are
accented and linked by a line. ALT + turn sets how often (every 4 or 2 bars,
or 1 to 16 times a bar). Hold a key and turn to edit that orbit, the label
showing the value: NOTE (in `"scale"` from `"root"`, on into the next
octave), OCTAVE, VELOCITY, LENGTH (5 to 100 % of the time to its next hit),
MIDI CH, MUTE. ALT + NOTE: random notes, ALT + MUTE: unmute all. The three
syncs work as in pocket-seq, except that the internal clock never stops: it
is one clock for every Orbits in KARL, and PLAY starts or stops this block's
notes on it, so blocks started apart still play in phase (the planets go on
turning, dimmed, while stopped). Several Orbits can share a page, each with
its own keys and `"id"`. Each orbit's settings are saved to
`plugins/orbits/<id>.json`; the markers are where the knobs point. `"scale": "chromatic"` with `"root": 36` plays General MIDI drums.

[`examples/garden/`](examples/garden/): a cellular automaton over the whole
page, one generation per clock step (SPEED held + turn: 1/1 to 1/32). Each
knob listens to the ring of cells around it: when `"threshold"` (default 3)
or more cells are born there in one generation, it plays its note at its
velocity, a little louder for each birth over the threshold, up to
`"voices"` (default 4) knobs a generation. Turning a knob draws live cells
along its ring at the angle it points to; ALT + turn erases. Keys: PLAY (ALT:
sync, as in pocket-seq), SEED (random cells), CLEAR, RULE (LIFE, HIGHLIFE,
SEEDS, DAY NIGHT, MAZE, CORAL, MOVE; ALT: back), and held + turn on a knob:
NOTE, OCTAVE, VELOCITY, LENGTH (10 to 400 % of a generation), MIDI CH, MUTE,
the knobs showing the value while the key is held. The cells are drawn as
one texture updated every frame. Rule, speed, sync and each knob's settings
are saved to `plugins/garden/<id>.json`; the cells are not.

More examples, each with a README of its own in its folder:

| example | footprint | what it is |
|---|---|---|
| [`fifths/`](examples/fifths/) | 2x2 knobs | a circle of fifths drawn around a knob that points at the key; seven keys play the diatonic chords, with extensions, inversions and latch |
| [`drift/`](examples/drift/) | 2x2 knobs | a looping shift register melody that mutates with a CHANCE knob, from locked to chaos |
| [`gestures/`](examples/gestures/) | 4x2 knobs | records knob motion as CC loops on the clock, drawn as wavy circles around each knob, with punch in and overdub |
| [`morph/`](examples/morph/) | 4x2 knobs | eight snapshots of seven CCs and a knob that blends between them |
| [`drum-grid/`](examples/drum-grid/) | page | 8 tracks by 32 steps with velocity, probability, ratchets, nudge, swing and polymeter |
| [`chord-pads/`](examples/chord-pads/) | page | 28 keys play the chords of a key and scale, with voicings and strum |
| [`setlist/`](examples/setlist/) | page | one key per song: program change, tempo with MIDI clock out, a count-in and the song's notes |
| [`click/`](examples/click/) | page | a huge visual metronome with a section countdown, for drummers |
| [`midi-scope/`](examples/midi-scope/) | page | incoming notes as a piano roll, CC graphs, a message log and clock tempo and jitter |
| [`ear-trainer/`](examples/ear-trainer/) | page | names intervals, chords or scale degrees it plays, with scores per answer |
| [`paddles/`](examples/paddles/) | page | a party game: each knob swings a paddle round its core, and every hit plays a note |
| [`labyrinth/`](examples/labyrinth/) | page | two knobs tilt a maze; the ball plays notes on the walls it hits |
| [`rhythm/`](examples/rhythm/) | page | notes fall toward the bottom knobs; flick a knob on time to play the beat |

[`examples/fleet-game/`](examples/fleet-game/): a naval tower defence over
the whole panel. Each encoder is a lighthouse on an island under the knob; its
absolute angle aims the beam, it fires on ships inside it, and ALT + turn aims
a shot by hand. `"mode": "sea"` (default, fleets from every side) or
`"canal"` (one canal across the middle). The right column is DAY / NIGHT,
FOG / CLEAR, SPEED, LIGHTS and auto fire; the bottom row is SEND WAVE plus the
wave, ships, lives and score.

Files: `Plugin.cpp` (the entry point), `FleetGame` (the surface: keys, knobs,
input), `Water` (GLSL 1.20 sea, with beams and fog drawn at 1/16 resolution
into a texture that lights the whole scene), `Battle` (ships, shots, waves,
banners), `Models` (procedural low-poly ships), `Particles` (wakes, smoke,
fire, splashes, health bars), `Tactical` (sonar plot whose sectors follow the
copper lines in `karl/traces.h`), `Label` (text on `Host::makeText`), `View.h`
(projection, lighting, render bins).
