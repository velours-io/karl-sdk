# Ear Trainer

A KARL plugin that plays an interval, a chord or a degree of a major key over MIDI and asks you to name it. It keeps a score and shows how often you get each answer right. It needs a synth listening on its MIDI port and channel; the page says which while it waits for the first question.

Plugin `ear-trainer`, control type `EarTrainer`, footprint `{"page": true}`.

## Modes

- **Intervals**: 12 answers, m2 to P8, both notes within an octave of a random root. Played up, down or both at once (DIRECTION).
- **Chords**: maj, min, dim, aug, maj7, m7, 7, sus4. Arpeggiated up or down, or played as a block (DIRECTION).
- **Degrees**: a I IV V I cadence sets a major key, then one note plays. Answer with its degree, 1 to 7.

## Playing

NEXT plays a new question. Name it with an answer key on the top row, or turn the DIAL knob until its pointer sits on the answer and press CHECK. Then the page shows CORRECT in green or the right answer in red, the notes on a keyboard with the interval arched over them, and the right key (and yours, when wrong) blinks. After an answer, any answer key or CHECK plays that answer from the same root so you can compare. AGAIN plays the question again.

## Knobs

| knob (row, column) | what |
|---|---|
| (0, 0) DIFFICULTY | which answers are asked: level 1 is P4 P5 P8 (maj min, degrees 1 3 5), level 4 is all of them |
| (0, 1) SPEED | how long each note lasts, 1.2 s to 0.35 s; the gaps follow |
| (0, 2) ROOT | register of the root: low (C2 to B2), mid (C3 to B3) or high (C4 to B4), as the keyboard names them (C4 = note 60) |
| (1, 2) DIAL | points at an answer on the gauge around it; CHECK confirms |

Answers left out by DIFFICULTY are dimmed on the keys and the dial and cannot be given.

## Keys

| role | does | fallback |
|---|---|---|
| `answer1` .. `answer12` | the current mode's answers; unused keys are off | TOP 0 .. 11 |
| `again` | plays the question again | RIGHT 0 |
| `next` | a new question | RIGHT 1 |
| `mode` | intervals, chords, degrees. ALT + MODE clears the stats of the current mode | RIGHT 2 |
| `direction` | up, down, harmonic (not used for degrees) | RIGHT 3 |
| `check` | confirms the dial's answer | RIGHT 4 |

## On screen

Under the top row of knobs: the three settings, then the session score (right of total), the current streak and the best streak. Above them, under each answer key, a bar with the share of times you named that answer right when it was the one played, so weak answers stand out. The question or the feedback sits in the band between the second and third rows, the keyboard between the third and fourth.

## Options

| field | default | |
|---|---|---|
| `mode` | `intervals` | starting mode |
| `direction` | `up` | starting direction |
| `velocity` | 100 | note velocity (the cadence plays a bit softer) |
| `midiPort` | 0 | |
| `midiChannel` | 1 | |
| `id` | `ear-trainer` | names the saved file |

The best streak, the per answer counts of every mode and the settings (mode, direction, difficulty, speed, root register) are saved in the plugin's data folder as `<id>.json`. The last mode and direction used win over the options. The session score and streak start again at every start.
