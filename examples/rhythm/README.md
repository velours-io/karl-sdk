# Rhythm

A rhythm trainer over the whole page. Each knob column is a lane and the ring around its bottom knob is the target. Drum notes fall down the lanes in time with the clock and touch the top of the ring on their beat. Flick the bottom knob of that column right then to hit the note. A hit plays the lane's drum note over MIDI, so you hear the beat you play. A miss plays nothing.

## Playing

- A flick is a quick turn of the bottom knob, either way. It re-arms once the knob slows down.
- Within 40 ms of the beat is PERFECT, within 90 ms GOOD. A flick up to 150 ms off, or a note left alone, is a MISS. A flick far from any note does nothing.
- A round is 16 bars of the chosen pattern, looping. Every 4 bars it fills in with more notes (levels 1 to 4).
- The page shows the score, combo, accuracy, counts, the bar and level, and the tempo in the gaps between the knobs. At the end of a round it shows the results with the average timing (early or late) and the best for that pattern. The best is kept per pattern, by score.
- Outside a round, every flick plays its drum, for warming up.
- The points grow with the combo: one more multiplier every 10 hits in a row, up to 5.

## Patterns

ROCK, FUNK, HALF TIME, BREAKBEAT, FOUR FLOOR and FILLS (4 bars with a fill every other bar). The others loop 2 bars. They live in `PATTERNS` in `src/Rhythm.cpp`, one line of 16 steps a bar per lane, where a digit is the level a note starts at.

## Keys

| role | does | fallback |
|---|---|---|
| `start` (size 2) | starts or stops a round. ALT: next sync | BUTTON_TOP 0 |
| `pattern` | next pattern. ALT: previous. A round in play starts over | BUTTON_TOP 2 |
| `speed` | how long a note falls: SLOW, NORMAL, FAST. ALT: back | BUTTON_TOP 3 |
| `reset` | a fresh round from the next bar, or leaves the results. ALT: forget the pattern's best | BUTTON_TOP 4 |
| `lane1` .. `lane6` | hit that lane, as a flick would | BUTTON_TOP 6 .. 11 |

ALT + turn any knob changes the tempo of the internal clock.

## Clock

With `internal` a round starts on the next bar far enough ahead for the notes to fall in. With `midi` it waits for a MIDI clock (or KARL's Clock control) and starts with it. With `live` START also starts Live, and the round follows Live's song position, so you can practise along a song. Stopping the clock ends the round.

## Options

| option | default | |
|---|---|---|
| `sync` | `internal` | `internal`, `midi` or `live`. ALT + START changes it, and the last one used is saved and wins |
| `bpm` | 100 | tempo of the internal clock. The last one set with ALT + turn is saved and wins |
| `notes` | `"36 38 42 46 45 49"` | the drum note of each lane, left to right (kick, snare, closed hat, open hat, tom, crash). A JSON array works too |
| `midiPort` | 0 | |
| `midiChannel` | 10 | |
| `id` | `rhythm` | names the saved file in the plugin's data folder |

Footprint: the whole page.
