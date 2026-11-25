# Gestures

A gesture looper. Each knob under the control sends a CC, and its motion can be recorded as a loop that plays back on the clock, without a DAW.

Control type `Gestures`, plugin `gestures`. It is placed on a block of knobs, 4 x 2 by default, and any block size works: every knob in it is a lane.

## Playing

- Turn a knob: its CC moves from 0 to 127 over about half a turn, clockwise up. Knob i of the block (top row first, left to right) sends CC `ccBase + i`.
- PLAY starts and stops the loops. ALT + PLAY cycles the sync: internal tempo, MIDI clock, or Live's transport.
- REC arms recording. While armed and running, turning an empty lane starts its loop, filled with the value the knob had. The loop records your motion while your hand is on the knob (moved in the last half second) and keeps what it holds elsewhere. Once a whole loop has passed since you last touched the knob, the lane plays back.
- Turning a looped lane with REC armed writes over the part you touch (overdub).
- Turning a looped lane without REC takes over from the loop. The loop comes back half a second after you let go.
- Hold CLEAR and turn a knob to clear that lane. ALT + CLEAR clears every lane.
- Press LENGTH to set every lane to the next length (1, 2, 4, 8 bars). Hold LENGTH and turn a knob to set that lane's length alone. A longer loop repeats what was there, a shorter one keeps its start.

Loops are stored at 96 points per beat. Lanes of the same length line up on the same bars.

## Keys

| role | label | size | fallback |
|---|---|---|---|
| `play` | PLAY / STOP | 2 | BUTTON_TOP 0 |
| `rec` | REC | 1 | BUTTON_TOP 2 |
| `clear` | CLEAR (hold) | 1 | BUTTON_TOP 3 |
| `length` | LENGTH | 1 | BUTTON_TOP 4 |

## What it shows

Around each knob, its loop as a ring: one turn is the loop, starting at 12 o'clock, and the distance from the knob is the value. A dot follows the playhead. Ticks outside the ring mark the bars. A thin arc hugging the knob shows the value now, white while your hand is on it. An empty lane is a faint dashed ring. A lane that is recording or overdubbing glows red. Under each knob a readout shows its CC and value, the lane's length while LENGTH is held, and CLEAR or EMPTY while CLEAR is held. The name (REC in red when armed) and the tempo sit in the gaps between knobs.

## Options

| option | default | what |
|---|---|---|
| `sync` | `internal` | `internal`, `midi` or `live`. The last one picked with ALT + PLAY is saved and wins |
| `bpm` | 120 | tempo for internal sync |
| `ccBase` | 20 | CC of the first knob |
| `midiPort` | 0 | MIDI port |
| `midiChannel` | 1 | MIDI channel |
| `id` | `gestures` | name of the saved state, so two Gestures keep their own |

Loops, lengths, each lane's last value and the sync are saved to the plugin's data folder as `<id>.json`.
