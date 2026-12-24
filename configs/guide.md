# Writing controls.json for KARL

This page describes every feature of `controls.json`, the file behind a KARL project, with a working example of each. It is written for people and for LLMs: give it to an assistant, describe the page you want, and ask for the JSON.

Paste the result in the configurator's JSON tab. The configurator checks it against the same rules as KARL before sending it, and shows what is wrong. Paste those errors back to the assistant if it needs another try.

The schema is at https://veloursdevices.com/schema/karl/controls.schema.json. Every example on this page passes it, and the checks listed under "Rules" below.

This page covers the controls built into KARL. Ableton Live, Bitwig, REAPER and the extensions (TotalMix, microKORG XL, step sequencer...) build their own pages: see their docs on veloursdevices.com.

## The panel

KARL has a 1280 x 800 screen under 24 knobs and 44 keys. Every control sits on a slot, written as a `link`: `["ENCODER_ROW_1", 3]`.

| Link | Slots | Where |
|---|---|---|
| `ENCODER_ROW_0` .. `ENCODER_ROW_3` | 0 to 5 | the 24 knobs, 4 rows of 6. Row 0 is the top row, column 0 the left |
| `BUTTON_TOP` | 0 to 11 | the keys above the knobs, left to right |
| `BUTTON_BOTTOM` | 0 to 11 | the keys under the knobs, left to right |
| `BUTTON_LEFT` | 0 to 7 | the left edge, top to bottom |
| `BUTTON_RIGHT` | 0 to 7 | the right edge, top to bottom |
| `BUTTON_CORNER_TOP`, `BUTTON_CORNER_BOTTOM` | 0, 1 | the 4 corner keys. They are ALT on every page: leave them free |

Each knob column is two keys wide, so top and bottom keys 0 and 1 sit over knob column 0, keys 2 and 3 over column 1, and so on. A key of `"size": 2` takes two slots and must start on an even one (0, 2, 4...) to line up with a knob.

The knobs have no end stops and no detents. A knob's value runs from `min` to `max` over 260 degrees.

## The file

```json
{
  "name": "My project",
  "defaultPage": "synth",
  "midiDefaults": { "port": 0, "channel": 1 },
  "globalControls": [],
  "pages": [
    { "id": "synth", "name": "SYNTH", "labels": [], "controls": [] }
  ]
}
```

- `pages` is the only key you must have. Each page needs a unique `id`.
- A page's `type`, when you give one, is always `"Page"`.
- Every control needs an `id` that is unique across the whole project, all pages together, and a `type`.
- `midiDefaults` on the project or on a page fills in the port and channel a control leaves out.
- `globalControls` appear on every page, on slots the page leaves free.

## Encoders

A knob with a range. `min`, `max` and `value` (the starting value) set it. `step` sets how much it moves, `centered` draws the ring from the middle for pan or detune, and `valueToString` is a JavaScript function that writes the value (`"value => value.toFixed(1) + ' dB'"`).

`readout` picks the box under the knob: `VALUE_ON_TURN` (the default: the name, and the value while you turn), `NAME_AND_VALUE`, or `NAME`. `levelMeter` shows the level of the Live track whose name contains that text. `inactive` draws the knob but makes it do nothing.

<!-- example 01-encoders -->

## Stepped encoders

`valueItems` gives the knob named steps. The steps spread evenly over `min`..`max`: four items over 0..127 send 0, 42, 85 and 127. `midiValues` sets the MIDI value of each item when the device expects others (a synth that takes 0, 1, 2, 3).

An item written `":name:"` draws an icon. Icons: ad adsr ahdsr arp-down arp-random arp-up arp-updown arrow-down arrow-left arrow-right arrow-up asr bandpass bell bipolar bitcrush check chord clip clock close comb crop decay-exp delay dice duplicate eq fader fm formant glide hard-sync headphones heart high-shelf highpass-res highpass keys knob legato link lock loop low-shelf lowpass-res lowpass magnet metronome mic midi minus moon mute noise notch note notes one-shot pan pause phase play plus power pulse-narrow pulse pwm ramp random-smooth record reverb ring rise-exp sample-hold saw-steps saw shark shuffle sine-abs sine-half sine sliders speaker square star steps stop sun supersaw tape trash tri-skew triangle twice unipolar unison unlock velocity vinyl.

By default the names are written around the ring. `"showValue": false` shows dots there.

<!-- example 02-stepped-encoders -->

## ALT layer and multiple encoders

`alt` puts a second parameter on a knob, reached by holding a corner key while turning. It is a control of its own, with its own `id`, range and MIDI, and no `type` or `link`.

A `MultipleEncoder` holds several parameters on one knob, such as an envelope's four stages. `encoders` lists them, each like an `alt`. Turning changes the selected one; ALT and turn picks another.

<!-- example 03-alt-and-multiple -->

## Buttons

A `Button` is a key. Pressed, it goes from `min` to `max`; pressed again, back to `min`. It lights in its `color` while on. `momentary` makes it on only while held, `defaultActive` starts it on. `size` 2 makes a wide key.

With `"midiType": "NOTE"`, the key plays the note `midiControl` at `velocity` (default 127).

<!-- example 04-buttons -->

## Lists

A button with `"list": true` steps through `valueItems` (or through `min`..`max` by `step`). With `"size": 2` the left half goes down and the right half goes up. With size 1, each press goes to the next item.

`behavior` says what happens at the end: `STRAIGHT` stops, `LOOP` wraps around, `MIRROR` turns back. Without `valueItems`, `time` sets the ms per step while a half is held.

<!-- example 05-lists -->

## MIDI

Set `"midiEnabled": true` on a control to send and receive MIDI. KARL listens too: a message that comes in moves the control.

| `midiType` | Sends | Needs |
|---|---|---|
| `CC` (default) | 7-bit control change, `min`..`max` over 0..127 | `midiControl` |
| `CC14` | 14-bit: coarse on `midiControl`, fine on `midiControl` + 32 | `midiControl` 0 to 31 |
| `NRPN`, `RPN` | parameter `msb`/`lsb`, 14-bit value | `msb`, `lsb`. `nrpn7bit` sends 7 bits; `nrpnRaw` sends the value as is (3 goes out as 3) |
| `PC` | program change, the value is the program number | optional `bankMSB`, `bankLSB` |
| `NOTE` | note on above `min`, note off at `min` | `midiControl` is the note, `velocity` |

`midiPort` is 0 or 1. Port 0 goes out on the first USB MIDI port and MIDI out 1, port 1 on the second USB port and MIDI out 2. `midiChannel` is 1 to 16. A control without them takes its page's `midiDefaults`, then the project's.

<!-- example 06-midi-types -->

## Labels

A label groups knobs and keys under a coloured name, such as FILTER or DELAY. Declare it in the page's `labels` and point controls at its `id` with `label`. `"size": "SMALL"` writes the name smaller.

A key with `"linkToLabel": true` and exactly two `valueItems` switches its label on and off. While a label is off, its controls send nothing, unless they have `"sendIfLabelDisabled": true`.

<!-- example 07-labels -->

## Switchers

A `Switcher` swaps a block of slots between sets of controls, called instances. One page can hold oscillator 1 and oscillator 2 on the same knobs. It needs an `id`, a `select` and `instances`; each instance has a `name`, a `color` and `controls`.

With `"select": {"mode": "buttons", "links": [...]}`, one key per instance picks it.

<!-- example 08-switcher-keys -->

With `"select": {"mode": "control", "control": {"type": "Encoder", "link": [...]}}`, a knob (or a list key) picks it. With MIDI on the switcher (CC only), picking an instance sends its `midiValue`, and that CC coming in picks the instance. A plugin's filter model and the knobs on KARL then follow each other.

<!-- example 09-switcher-knob-midi -->

## Menus

A `Menu` keeps controls behind a key. Press the key and a panel slides in from its edge; press it again and it closes. Use one for the settings you need now and then, so the page keeps its keys and knobs for playing.

`link` is the key that opens it, on any of the four edges. `size` sets how much it covers:

| `size` | From `BUTTON_LEFT` or `BUTTON_RIGHT` | From `BUTTON_TOP` or `BUTTON_BOTTOM` |
|---|---|---|
| 1 (default) | the 8 keys of that edge | the 12 keys of that edge |
| 2 | and the first column of knobs, with the two keys above it and the two below | and the first row of knobs, with the two keys at each end of it |
| 3, 4... | one more column each, up to 7 | one more row each, up to 5 |

`controls` is what the menu holds: `Encoder`, `Button` (`size` 1 or 2) and `MultipleEncoder`. They are written as on a page, with links to the keys and knobs the menu covers, all but the key that opens it. They keep their values and follow MIDI, OSC and scripts while the menu is closed.

A key in a menu can also have:

- `icon`: an icon drawn with its name, `":trash:"`.
- `alt`: a second job, with its own `id` and `name`. ALT and a press run its `onPress`, or step its value.

A key in the menu closes it once it has done its job: an action runs, a switch changes, a `momentary` key is let go. With ALT the same goes for its second job. Knobs leave the menu open, and so do keys that step through a list or a range, and a hold too long to be a press. Set `"closeOnAction": false` on a menu whose keys are used several at a time, such as mutes, drum pads, or switches next to the knobs they go with: then only its own key closes it.

`color` is the panel's colour and `name` what the key reads. The key shows a burger, then a cross and CLOSE while the menu is open. `icon` puts an icon of yours there for both, and `openName` a word in place of CLOSE. While a menu is open, the controls it covers are hidden and do nothing; the rest of the page works as usual. A page can have several menus, and opening one closes the other. Changing page closes them.

<!-- example 17-menus -->

## Pages and navigation

A `PageLinks` control is a row of keys that open pages, from its `link` onward. `links` lists `{"page": "<id>"}` entries; without `links`, it shows every page. `skipCurrent` (default true) leaves out the page it is on.

A button's `onPress` runs JavaScript. `sendEvent('SELECT_PAGE', { pageId: 'mixer' })` opens a page, `sendEvent('RESEND_PAGE', {})` sends every value on the page again, so the devices you control match the screen.

`globalControls` are on every page. A page that holds something on the same slot keeps its own, and `"disableGlobals": true` leaves them all off a page.

<!-- example 10-pages-and-navigation -->

## Text

A `Text` control writes on the screen. Place it on a slot with `link`, or anywhere with `x` and `y` in pixels from the bottom left corner of the 1280 x 800 screen, with optional `width` and `height`. It takes `text`, `fontSize`, `color`, `background`, `border`, `borderWidth`, `borderRadius`, `padding`, `align` (left, center, right), `verticalAlign` (top, center, bottom), `rotation`, `alpha` and `zIndex`. A text of `":name:"` draws an icon.

<!-- example 11-text -->

## Observer

An `Observer` draws the values of other controls (`observes`, a list of ids) or of incoming MIDI CCs (`observesMidi`) as rings on a knob's place, given by `position`. It does not respond to the knob.

<!-- example 12-observer -->

## Clock and snapshots

A `Clock` makes KARL the MIDI clock. `tempo` is a knob's link (half a BPM every 3 degrees), `start` a START / STOP key, `tap` a tap tempo key. `bpm` is the starting tempo, `ports` the MIDI ports it goes out on (default both).

`Snapshots` is a row of `count` keys from `link`. ALT and a key stores every value on the page; the key alone calls them back, sending their MIDI, OSC and DMX again. `fade` (ms) glides the continuous values. `names` names the keys.

<!-- example 13-clock-and-snapshots -->

## OSC

An `osc` block on a control binds it both ways to an OSC app set up in the configurator (Connections). `target` is that connection's name, in lowercase letters, digits and dashes. `range` maps `min`..`max` onto other numbers, and `type` is `float` (default), `int`, `bool` or `string`. `nameAddress` and `colorAddress` let the app rename and recolour the control.

<!-- example 14-osc -->

## DMX

`"dmx": {"universe": 0}` on the project turns DMX on. A control's `dmx` block sends `min`..`max` as 0..255 on `channel` (1 to 512), or as 16 bits over `channel` and `channel` + 1 with `"fine": true`. KARL has no network port: the configurator sends Art-Net or sACN from the computer.

<!-- example 15-dmx-lights -->

## Scripts

Three keys take JavaScript, as strings:

- `valueToString`: a function `(value) => string` that writes the value.
- `onValueChange`: a function `(value, str) => ...` run on every change.
- `onPress` (buttons): statements run on press.

Scripts can call `console.log(...)` and `sendEvent(name, data)`. Events: `SELECT_PAGE` `{ pageId }`, `RESEND_PAGE` `{}`, `ACTIVATE_LABEL` and `DISABLE_LABEL` `{ labelId }`.

<!-- example 16-scripts -->

## A whole synth

One page using every knob: oscillators, filter, envelopes, effects, a voice mode list, a hold key, patch snapshots and a program change list.

<!-- example 20-full-synth -->

## A set with menus

[18-menu-set.json](18-menu-set.json) is a synth, a mixer and a drum machine that fill every knob and keep the rest in ten menus. Open it for a menu close to the one you want:

| Menu | Opens from | `size` | What it shows |
|---|---|---|---|
| PAGES | `BUTTON_TOP` 11, in `globalControls` | 1 | one key per page, on every page. Each `onPress` sends `SELECT_PAGE` |
| FX | `BUTTON_LEFT` 0 | 3 | effect switches with icons, two columns of knobs, and a list and a switch on the bottom keys under them |
| ARP | `BUTTON_RIGHT` 0 | 2 | lists on side keys, one or two slots tall. Its own `icon`, and `openName` DONE |
| LFO | `BUTTON_TOP` 0 | 2 | a list of wave icons, and a `MultipleEncoder` for three amounts on one knob |
| PATCH | `BUTTON_BOTTOM` 0 | 1 | program change, send every value again, and a panic key (`momentary`) |
| MUTE | `BUTTON_LEFT` 0 | 1 | a mute per track, with solo on ALT (`alt`) |
| EQ | `BUTTON_TOP` 0 | 4 | three rows of knobs over the sends and pans, with the levels still in reach under them |
| MASTER | `BUTTON_RIGHT` 0 | 2 | a strip of four knobs and four switches |
| PADS | `BUTTON_BOTTOM` 0 | 1 | drum pads that send notes while held |
| MORE | `BUTTON_LEFT` 0 | 7 | a second set of 24 knobs over the whole page |

To place a menu:

- Give it the first key of an edge, and the same key on every page for the same job.
- Open it over what you can do without while you use it. The knobs it leaves uncovered keep working.
- Keep one MIDI number per control and channel, menus included: a closed menu still follows MIDI.
- Leave `closeOnAction` out for a menu of actions. The seven menus of switches and pads here set it to false.
- A key of size 2 has arrows at its ends. Add `"hideArrows": true` when it does one thing.

## Rules

KARL rejects a file that breaks the schema or one of these rules, or drops the control that breaks it:

- Every page `id` is unique, and every control `id` is unique across all pages. Ids inside switcher instances, menus, `alt` and `encoders` count too.
- A page's `type` is `"Page"` or left out.
- Two controls on one slot: the second is not built. A switcher holds every slot of every instance and of its selector. A menu holds the key that opens it.
- Knob columns are 0 to 5. Top and bottom keys are 0 to 11, left and right keys 0 to 7, and a wide key must fit.
- A `"size": 2` key starts on an even slot.
- Leave the corner keys free: they are ALT.
- `Encoder` and `Button` need a `link`. `Switcher` needs an `id`, `select` and `instances`.
- `Menu` is one of a page's `controls` or a global control. It cannot be inside a switcher or another menu. Its controls sit on slots it covers, one control per slot, and leave the key that opens it free.
- A `label` names a label of the same page. `linkToLabel` needs a `label` and exactly two `valueItems`.
- `midiValues` has one value per item of `valueItems`.
- A switcher's MIDI is CC only, and each `midiValue` is 0 to 127.
- JavaScript must compile.
- `defaultPage`, the pages in `PageLinks`, and the ids in `observes` must exist.

## Reference

Every key, from the schema.

<!-- reference -->
