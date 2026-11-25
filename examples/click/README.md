# Click

A metronome you can read from a drum stool. It takes the whole page.

## What it shows

- The beat of the bar as one huge seven segment digit on the right, drawn in the lanes between the knobs. Beat 1 is lit in the section's colour, the other beats in white. With 10 to 12 beats a bar, the tens appear one lane to the left.
- The current section name, large, at the top left, in its own colour.
- A row of beat cells in the middle band. The 1 is tinted, the current beat is lit, past beats stay dim. With a subdivision set, small marks under each cell show the 8ths, 16ths or triplets, and the current one lights up.
- How many bars are left in the section ("3 BARS LEFT"), amber at 2 and red "LAST BAR" on the last one, and the name of the next section.
- At the bottom: the bar count, the tempo and the sync.
- The whole screen flashes on each beat in the section's colour, stronger on the 1.

After the last section the song starts over at the first.

## Knobs

Only the left four knobs of the top row. Their values show above them.

- TEMPO: the internal tempo, 20 to 300 BPM.
- BEATS: beats per bar, 1 to 12.
- SUB: subdivision marks, off, 8ths, 16ths or triplets. Display only.
- FLASH: how strong the beat flash is, 0 to 100 %.

## Keys

| role | label | size | fallback |
|---|---|---|---|
| `start` | START / STOP | 2 | BUTTON_TOP 0 |
| `tap` | TAP | 1 | BUTTON_TOP 2 |
| `reset` | RESET | 1 | BUTTON_TOP 3 |
| `prev` | PREV | 1 | BUTTON_TOP 4 |
| `next` | NEXT | 1 | BUTTON_TOP 5 |

- START starts and stops. It flashes on each beat. ALT + START cycles the sync: internal, MIDI clock, Live.
- TAP sets the internal tempo from the average of the last taps.
- RESET goes back to the first section.
- PREV and NEXT pick a section. While stopped, they choose where the next start counts from. While running, the new section starts at the next bar.

## Sync

- internal: START counts from beat 1 at the set tempo.
- midi: START arms it, then it follows the incoming clock (or KARL's Clock control). Bars count from the clock's Start.
- live: START starts and stops Live. Bars and beats come from Live's song position when it starts, then follow its tempo.

## Options

| option | default | what |
|---|---|---|
| `sync` | `internal` | `internal`, `midi` or `live` |
| `bpm` | 120 | starting internal tempo |
| `beats` | 4 | starting beats per bar |
| `sections` | a demo song | `"INTRO 4, VERSE 8, ..."` or `[{"name": "INTRO", "bars": 4}, ...]`. An empty list hides the sections. |
| `clickOut` | false | send a MIDI note on each beat |
| `clickNote` | 37 | the note on beats 2 and up |
| `accentNote` | 36 | the note on beat 1 |
| `midiPort` | 0 | MIDI port |
| `midiChannel` | 10 | MIDI channel |
| `id` | `click` | names the saved state |

Tempo, beats, subdivision, flash and sync are saved when changed and win over the options on the next start.
