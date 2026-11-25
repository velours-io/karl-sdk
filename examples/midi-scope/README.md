# MIDI Scope

A whole page that shows the MIDI coming into KARL, for checking a rig.
Plugin `midi-scope`, control type `MidiScope`, footprint `{"page": true}`.

## What it shows

- Piano roll, behind the two top rows of knobs. Notes scroll from right to left
  over the time window. Pitch runs up the screen and the range follows the
  notes in view, at least one octave. Colour is the channel and brightness is
  the velocity. A held note keeps growing, with a white cap at its end.
- CC graphs, in the band under the roll: the 8 most recent CC numbers, each
  with the last 5 seconds of values and a readout like `CH 1  CC 74  = 96`.
  A CC keeps its place while it stays among the 8 most recent.
- Log, bottom left: the last 10 messages, newest at the top of the first
  column, fading with age. For example `NOTE  ch1  C3  vel 100`,
  `OFF  ch1  C3`, `CC  ch2  #7  64`, `PC  ch1  5`. Messages on port 1 start
  with `P1`.
- Clock, bottom right: the tempo measured from the ticks over the last
  2 seconds, the transport state from Start and Stop, and a graph of each
  tick's timing error in ms over the last 5 seconds (scale 20 ms). It shows
  `NO CLOCK` after a second without ticks.
- Channel lights 1 to 16 along the top. They flash on any message on that
  channel and double as the colour key of the roll and graphs.
- Messages per second, bottom right.

Ticks reach a plugin once per frame at most, so the jitter graph includes up
to one frame of display timing. It shows a clock that drifts or stutters; it
can't measure jitter below a frame.

## Controls

Knobs on the top row:

| knob | sets |
|---|---|
| row 0, column 0 | TIME: the piano roll's window, 2 to 20 seconds |
| row 0, column 1 | CHANNEL: ALL or 1 to 16 |
| row 0, column 2 | PORT: ALL, 0 or 1 |

The channel and port filters apply to the roll, the CC graphs, the log and the
lights. The settings are saved.

Keys:

| role | label | default slot |
|---|---|---|
| `pause` | PAUSE | BUTTON_TOP 0 |
| `clear` | CLEAR | BUTTON_TOP 1 |

PAUSE freezes the display and stops keeping new messages, so you can still
filter and zoom what is on screen. Notes that end while paused are closed,
so they don't grow forever after. The clock panel stays live. CLEAR empties
the display.

## Options

- `id`: names the saved settings, default `midi-scope`. Give two scopes
  different ids to keep their own settings.

```json
{"type": "MidiScope", "id": "midi-scope", "keys": {"pause": ["BUTTON_TOP", 0], "clear": ["BUTTON_TOP", 1]}}
```

## Floods

History is capped: 2048 notes, 400 points per CC graph, 256 log entries. A
burst of one CC is drawn at about one point per 15 ms. The display is rebuilt
once per frame whatever the message rate.
