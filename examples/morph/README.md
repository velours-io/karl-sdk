# Morph

Seven knobs that send a CC each, up to eight snapshots of their values, and an eighth knob that morphs from one snapshot to the next.

## Controls

The control covers a block of 4 x 2 knobs. The first seven (top row left to right, then the bottom row) are the parameters. Each sends one CC, from `ccBase` up. Half a turn covers 0 to 127.

The bottom right knob is MORPH. Its half turn runs through the stored snapshots in slot order, A to H, skipping empty slots. Between two neighbouring snapshots every parameter is the straight blend of the two, and a CC goes out each time its value changes by a whole step. Turning a parameter while morphing changes its live value. That value shows in amber, as edited, until it is stored or the morph knob moves again.

Eight snapshot keys, A to H:

- Press: recall. Every parameter goes to the snapshot (at once, or over `glide` ms) and MORPH moves to its slot.
- ALT + press: store the current values into that slot.
- ALT + hold: clear that slot.

Holding ALT shows STORE on every snapshot key. A stored snapshot lights in its own color, dim, and the one nearest to the morph position lights bright. Empty slots stay almost dark.

## Keys

| role | default | size |
|---|---|---|
| `snap1` .. `snap8` | `BUTTON_RIGHT` 0 .. 7 | 1 |

## Options

| name | default | what |
|---|---|---|
| `ccBase` | 30 | first CC; the parameters send `ccBase` to `ccBase + 6` |
| `midiPort` | 0 | MIDI port |
| `midiChannel` | 1 | MIDI channel, 1 to 16 |
| `glide` | 0 | how long a recall takes, in ms (0 jumps) |
| `id` | `morph` | names the saved file, so two Morphs keep their own snapshots |

The snapshots, the live values and the morph position are saved in the plugin's data folder as `<id>.json`. Nothing is sent when KARL starts.

## What it shows

Around each parameter knob, a ring shows its value in the colors of the two snapshots being blended. Small ticks outside the ring show where each stored snapshot has that parameter, in the snapshot's color; the nearest snapshot's tick is longer. The label below reads `CC 30  64`.

Around MORPH, the eight slots sit on a ring with their letters. Stored slots are colored dots joined in morph order, empty ones are grey points, and a white line marks the current position. The label reads `A > B  40%` between two snapshots, or the letter when it sits on one.

In the gap between the knobs, the constellation plots the snapshots as colored points over the two parameters turned last (X and Y, named under and over the square), joined in morph order. The white dot is the live values; when they are edited off the morph path, an amber line ties it back to where the morph would put it. The other gaps hold the name and a status: how many snapshots are stored, or EDITED.
