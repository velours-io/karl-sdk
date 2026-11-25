# Labyrinth

A ball rolls through a maze under the glass. Two knobs tilt the board, and every wall the ball hits plays a MIDI note.

## Playing

Turn the TILT X knob to tilt the board left and right, and the TILT Y knob to tilt it down and up. Clockwise rolls the ball right (X) or up (Y). About 25 degrees of turn is the steepest tilt. Roll the ball from the grey ring (the start) to the gold goal. Red rimmed holes send it back to the start, and the clock keeps running.

The clock starts when the ball leaves the start. When the ball reaches the goal, the time shows in the middle of the board, the best time for that size is saved, and NEW MAZE blinks.

When the ball rolls under a knob, a small arc on the knob's rim points at it.

## Sound

A wall hit sends a note on the control's port and channel. The place across the board picks the scale degree (left is low), the height picks the octave (three octaves up from the root), and the impact speed sets the velocity. The goal plays a rising arpeggio and a hole plays a low note an octave under the root.

## What it shows

The maze fills the page inside the key label strips, with glowing walls on a dark board. A spirit level sits between the two tilt knobs: its bubble moves to the high side and turns green when the board is level. An arc around each tilt knob shows its tilt. The maze number, the clock and the best time sit in the gap between the top left four knobs.

## Keys

| role | label | default key |
|---|---|---|
| `new` | NEW MAZE | BUTTON_TOP 0 |
| `center` | CENTER | BUTTON_TOP 1 |
| `reset` | RESET | BUTTON_TOP 2 |
| `size` | SIZE S / M / L | BUTTON_TOP 3 |

NEW MAZE makes the next maze. CENTER takes the tilt knobs' present angles as level (at start, the first reading is level). RESET puts the ball back on the start and the clock to zero. SIZE cycles small (10 x 7 cells, 2 holes), medium (12 x 8, 4 holes) and large (14 x 9, 6 holes) and makes a new maze.

## Options

Footprint: the whole page.

| option | default | what |
|---|---|---|
| `midiPort` | 0 | MIDI port |
| `midiChannel` | 1 | MIDI channel, 1 to 16 |
| `scale` | `minor-pentatonic` | also `major-pentatonic`, `major`, `minor`, `dorian`, `chromatic` |
| `root` | 48 | the lowest note |
| `tiltX` | `[3, 0]` | the TILT X knob as [row, col], row 0 at the top |
| `tiltY` | `[3, 1]` | the TILT Y knob |
| `id` | `labyrinth` | names the saved file |

`tiltX` and `tiltY` are written in the JSON tab. The spirit level sits halfway between the two knobs, so pick two neighbours.

The maze number seeds the maze, so maze 12 medium is always the same maze. The size, the maze number and the best time for each size are saved in `<id>.json` in the plugin's data folder.
