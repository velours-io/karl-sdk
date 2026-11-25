# Chord Pads

A full page that plays the chords of a key from KARL's keys. Plugin `chord-pads`, control type `ChordPads`, footprint `{"page": true}`.

## Pads

There are 28 pads, each a size 1 key with the role `pad1` to `pad28`. When `keys` in the control does not name a pad, it goes on the next free edge slot: pads 1 to 12 on BUTTON_TOP 0 to 11, pads 13 to 20 on BUTTON_LEFT 0 to 7, pads 21 to 28 on BUTTON_RIGHT 0 to 7. The bottom row stays free for page navigation.

- Pads 1 to 12 (top): the seven triads of the key (I ii iii IV V vi vii°), then I to V an octave up.
- Pads 13 to 20 (left): the seven seventh chords of the key, then a borrowed bVII.
- Pads 21 to 28 (right): colour chords. I sus2, I sus4, IV add9, IV 6, V sus4, V add9, vi add9, vi sus2.

Each key shows its chord name, for example "F#m7". Its colour comes from the chord's harmonic function in the scale's hue: tonic chords pale, subdominant fuller, dominant deep. The borrowed bVII takes the opposite hue. A pad is dim at rest, brighter for the chord on screen, and near white while held.

A press sends the chord's notes and the release turns them off. Several pads can sound at once. When two held pads share a note, its note off goes out with the last release. With STRUM above 0 the notes roll in from low to high, one every STRUM milliseconds. ALT + pad rolls them from high to low.

## Knobs

Only the top row is used. Rows 2 to 4 stay free.

| Knob | Does |
|---|---|
| KEY | The root. The 12 notes sit around the knob like a clock face, C at the top, and the note the knob points at is the key. After a restart the saved key stays until the knob is turned. |
| SCALE | Major, minor, dorian, mixolydian, harmonic minor. |
| VOICING | Close (stacked from the root), open (every other note up an octave), drop 2 (second highest note down an octave), spread (root alone an octave below, chord close above). |
| OCTAVE | 1 to 6, the octave of the key's root (3 puts C at MIDI 48). |
| STRUM | Off to 200 ms between notes, in 5 ms steps. |
| VELOCITY | 1 to 127. |

Each knob has a gauge or dial around it and its value written in the gap under it.

## Screen

The last chord played is written very large in the middle of the page, with its roman numeral and function on the left and its notes on the right. Under it, a two octave piano shows the chord. Notes that sound are lit in their pad's colour, and the keyboard glides along when a chord does not fit. At the bottom, a ribbon of coloured tiles shows the last 8 chords, the newest on the right.

## Options

| Field | Default | |
|---|---|---|
| `midiPort` | 0 | MIDI port. |
| `midiChannel` | 1 | MIDI channel, 1 to 16. |
| `velocity` | 100 | Where the VELOCITY knob starts. |
| `id` | `chord-pads` | Names the saved file, so two Chord Pads keep their own settings. |

Key, scale, voicing, octave and strum are saved to `<id>.json` in the plugin's data folder. Velocity starts from the option on every start.
