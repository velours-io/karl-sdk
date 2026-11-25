# Drift

A looping random melody that slowly changes. A loop of up to 16 bits goes round, one bit a step. Each time a bit comes back round it may flip. The last eight bits make a number, and that number picks a note of the scale within a range of octaves above the root. With CHANCE at 0 the loop repeats forever. Turned up, it drifts further each time round, and at 100 % every bit is a coin toss.

Control type `Drift`, plugin `drift`. It covers a 2x2 block of knobs (`"span": [2, 2]`).

## Knobs

| knob | turn | ALT + turn |
|---|---|---|
| top left | CHANCE, 0 to 100 % (LOCKED at 0) | |
| top right | LENGTH, 2 to 16 steps | |
| bottom left | RANGE, 1 to 4 octaves | |
| bottom right | RATE, 1/4, 1/8, 1/16 or 1/32 per step | gate length, 5 to 100 % of a step |

Each knob shows its value as a ring around it and as a readout under it.

## Keys

| role | label | size | slot when `keys` names none |
|---|---|---|---|
| `play` | PLAY / STOP (ALT: cycle the sync) | 2 | BUTTON_TOP 0 |
| `one` | WRITE 1 | 1 | BUTTON_TOP 2 |
| `zero` | WRITE 0 | 1 | BUTTON_TOP 3 |
| `random` | RANDOM | 1 | BUTTON_TOP 4 |

WRITE 1 and WRITE 0 set the next bit that comes round. Held, they set every bit that comes round until let go. RANDOM fills the loop with new bits.

## What it shows

The 16 places of the loop sit in a circle between the four knobs, clockwise from 12 o'clock. Places past LENGTH are small specks. A 1 is amber, a 0 is grey, the eight bits that make the current note are bright, and the playhead is ringed in white. A bit that flips flashes. Inside the circle are the last note played and a short trail of the last notes, high to low, sliding left as the loop plays. DRIFT sits between the top knobs and the clock between the bottom ones: the tempo, or MIDI or LIVE with the tempo they give (`--` with no clock or no Live).

## Options

| option | default | |
|---|---|---|
| `sync` | `internal` | `internal`, `midi` (incoming MIDI clock or KARL's Clock control) or `live` (Live's transport). ALT + PLAY cycles it, and the last one used is saved |
| `bpm` | 120 | tempo for `internal` |
| `scale` | `minor-pentatonic` | `minor-pentatonic`, `major-pentatonic`, `major`, `minor`, `dorian`, `chromatic` |
| `root` | 48 | the lowest note (48 = C3) |
| `velocity` | 100 | of every note |
| `midiPort` | 0 | |
| `midiChannel` | 1 | |
| `id` | `drift` | names the saved state, so two Drifts keep their own |

The loop, the playhead, the knob settings and the sync are saved in the plugin's data folder after an edit, on stop and when KARL closes.

## Example

```json
{"type": "Drift", "link": ["ENCODER_ROW_0", 0], "span": [2, 2], "sync": "internal", "bpm": 110, "scale": "dorian", "root": 50}
```
