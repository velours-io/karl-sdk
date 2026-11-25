# Fifths

A chord tool built on the circle of fifths, on a 2x2 block of knobs (`"link"` and `"span": [2, 2]`, which the configurator writes when you place it). It sends MIDI notes only.

## Knobs

- Top left: the key. A circle of fifths is drawn around the knob, major keys outside and their relative minors inside. The knob's absolute angle points at a key, and the sector it points at lights up. The seven chords of the key are shaded on the wheel, the tonic in blue.
- Top right: major or minor, and the chord: triad, 7th, 9th, sus2, sus4. Turning steps through the ten choices, ticks on the right of the knob show where you are.
- Bottom left: the voicing: root position, 1st, 2nd or 3rd inversion, or open (the second note from the bottom goes up an octave). A triad has no 3rd inversion and stays on its 2nd.
- Bottom right: the octave of the chord root (0 to 7, 3 puts C on note 48). ALT + turn sets the strum, from 0 to 250 ms between notes.

## Keys

- `deg1` to `deg7`: the key's diatonic chords, I ii iii IV V vi vii in major, i ii III iv v VI VII in minor (natural minor). A chord plays while its key is held. Key labels show the chord names, such as `Am7`, and the colours show the function: blue for tonic (I, iii, vi), amber for subdominant (ii, IV), red for dominant (V, vii).
- `hold`: latches. A chord then sounds until the next one, or until its own key is pressed again. Pressing HOLD again unlatches and stops the chord unless its key is still down.

When "keys" does not name a role, the keys go on the top row: `deg1` to `deg7` on slots 0 to 6 and `hold` on slot 7.

One chord sounds at a time. The notes go out low to high, at the same time when strum is 0.

## Display

Between the four knobs: the chord name (with the bass after a slash when inverted, such as `Am7/C`), its notes, and a two octave piano with the chord's keys lit and a mark under the bass note. While no chord sounds, it shows the last chord played as the knobs set it now, dimmed. The key name sits above, between the wheel and the top right knob.

## Options

- `midiPort` (default 0), `midiChannel` (default 1).
- `velocity`: of every note (default 100).
- `strum`: ms between notes (default 0).
- `id`: names the saved state (default `fifths`).

Key, major or minor, chord, voicing, octave and strum are saved to `plugins/fifths/<id>.json` a second after each change, and win over the options at the next start. The key then follows the knob as soon as it reads.

## Notes

Sus chords use a major 2nd or a perfect 4th and a perfect 5th on every degree, so some of them use a note outside the key. Sharps are used for keys up to F#, flats from Db.
