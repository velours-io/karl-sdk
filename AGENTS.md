# Writing a KARL plugin (for coding assistants)

KARL is a MIDI controller: a 1280x800 display under 24 knobs (6 columns x 4
rows, absolute 14-bit angle sensors, no detents) and 44 keys around it, on a
Raspberry Pi CM4/CM5 (aarch64, Debian 13). A plugin is a C++17 shared library
that KARL loads at startup and draws with OpenSceneGraph (OpenGL, GLSL 1.20).

## Read first
1. `include/karl/sdk.h`: the whole interface. Nothing else of KARL is
   reachable; there is no KARL library to link. `karl/side_menu.h` (a menu that slides
   in from an edge of the screen) is drawing code built on it.
2. `examples/pocket-seq/`: a plugin on part of a page (4 knobs, 2 keys,
   MIDI out, clock sync, saved state). The closest to most plugins.
3. `examples/fleet-game/`: a full-page plugin with shaders, particles and an
   offscreen pass.

## Rules that matter
- Only POD, `const char *` and `osg::*` cross the boundary. Never pass STL
  types to or from KARL. Inside the plugin, use anything.
- Every `Host` function takes the `Host` pointer first:
  `host->setLabel(host, key, "PLAY")`.
- Key and knob indices come from `host->keyIndex(host, edge, slot)` and
  `host->encoderIndex(host, row, col)` (row 0 = top). Never hard-code them.
- Draw only under the `root` you are given, in its own coordinates
  (0..host->width, 0..host->height, y up). Knob centres:
  `host->encoderCenter`. Design nothing under a knob's 48 px radius: the knob
  covers it.
- The flex PCB's copper runs over the display and shows as thin dark lines
  through the picture (`karl/traces.h` has every segment; the simulator draws
  them in red). Going under them is allowed, but decide it: keep small text,
  thin lines and fine detail off them, and when something must cross one, say
  why in a comment. They can also be used on purpose, as fleet-game's sonar
  grid does.
- Claim the knobs and keys you use (`claimEncoder`, `claimKey`); read them all
  from `Input` every frame. Knobs give absolute angles (0..16383, -1 = none
  yet): turn deltas into steps yourself, wrap at half a turn, accumulate so
  jitter cancels (see `Knob::steps` in pocket-seq). Clockwise lowers the angle.
- `frame` runs only while the page shows; `tick` always. Both on KARL's UI
  thread: never block, no threads touching osg. Stop any thread of your own
  in `destroy`: a build on KARL swaps the library while KARL runs.
- `dataDir()` for files; write to a temporary file and rename.
- Big keys (`claimKey(host, key, 2)`) start on even slots.
- Text: `host->makeText` for KARL's look, held in an `osg::ref_ptr`.
- For knobs that look like KARL's own, place KARL's controls with
  `host->addControl(host, json)` (one control as in `controls.json`) rather
  than drawing rings; changes come back through `Surface::controlChanged`.
  1.3 functions: check `KARL_HAS(host, addControl)` first, and put
  `"minKarl": "0.1.83"` in the manifest. Examples: `software/extensions/`.
- Give the plugin a manifest (README, Manifest): footprint, key roles and
  options, so users place it from the configurator. Read keys with
  `karl::sdk::configKey(host, "<role>")`, options from the control's JSON.
- Export `karl_plugin()` with `KARL_PLUGIN_EXPORT`, return a static
  `karl::sdk::Plugin` with `size = sizeof(...)` and `abi = KARL_SDK_ABI`.
  Zero-initialise tables you fill field by field.

## Build and check

### On a KARL (connected over USB, KARL Configurator open)
KARL builds the plugin itself and loads it without a restart. From the
project folder:

1. Build and load:
   `tar czf - --exclude='build*' --exclude=dist --exclude=.git . | curl -s --data-binary @- "localhost:4780/build?name=<name>"`
   The JSON answer has `ok`, `page` (the page KARL now shows), `errors`
   (`file` relative to the project, `line`, `message`) and the end of the
   build `log`. Fix the errors and send it again; only changed files compile.
2. Look: `curl -s localhost:4780/shot -o shot.png`, then read `shot.png`
   (1280x800, what the display shows).
3. Drive it: `curl -s -d '{"cmd":"turn","link":["ENCODER_ROW_2",0],"steps":5}' localhost:4780/probe`
   (row 0 = top, + = clockwise), `{"cmd":"click","link":["BUTTON_BOTTOM",0]}`,
   `{"cmd":"snapshot"}` for the page and values. Then look again.
4. `curl -s "localhost:4780/log?lines=200"`: KARL's log, with your
   `host->log` lines and crashes.
5. After a failed build KARL shows the errors until a key is pressed; the next
   build clears them too. `curl -s localhost:4780/` lists all of this.

A `sim.json` (a `controls.json`) in the folder picks the page KARL shows;
without one it uses the manifest. Nothing is saved to the user's project.

The real display has no red copper lines or knob outlines in the screenshot:
check `include/karl/traces.h` and `host->encoderCenter` yourself, or use the
simulator below for that view.

### Without a KARL (Docker)
`docker run --rm -v "$PWD":/src ghcr.io/velours-io/karl-sdk:abi1` in the
project folder builds `dist/<name>.so` (and `dist/sim/` for the simulator).
Compile errors show there.

Then check it in the simulator, and look at it:
1. Start it once, in the background:
   `docker run -d --rm --name karl-sim -p 6080:6080 -v "$PWD":/src ghcr.io/velours-io/karl-sdk:abi1 karl-sim`
2. After each change, run the build command again: the simulator reloads.
3. Drive and look: `docker exec karl-sim karl-ctl click BUTTON_BOTTOM 0`,
   `... karl-ctl turn 2 0 5`, `... karl-ctl shot shot.png`, then read
   `shot.png`. `... karl-ctl log` shows crashes and your `host->log` lines.
4. In the screenshot, red lines are the copper over the display and outlined
   black discs the knobs: check nothing that must be read sits under a knob,
   and that anything on a red line is there on purpose.

Last, install it on a real KARL from the KARL Configurator (README, Install).
