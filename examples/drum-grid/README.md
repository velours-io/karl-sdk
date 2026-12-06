# Drum Grid

A drum step sequencer over the whole page. Eight tracks of up to 32 steps
send MIDI notes on one channel (10 by default, General MIDI drums).

## What it shows

Each track is a row, level with its select key on the left and its mute key
on the right. Each step is a cell in the track's colour. A step that is on is
lit up to its probability (a full cell plays every time) and is brighter the
higher its velocity. White dots at the top show ratchets, and a small white
bar at the bottom shows a nudge. Steps past the track's length are dark. The
playing step of each track is highlighted and flashes when it fires. The
cursor is the cell with the white outline.

Under each knob of the top two rows, a small readout shows what it edits. It
lights up while the knob is turned.

## Knobs

Top row, for the step at the cursor:

| knob | what it does |
|---|---|
| STEP | moves the cursor along the track |
| TRACK | moves the cursor to another track |
| VELOCITY | 1 to 127 |
| PROBABILITY | 5 to 100 %, rolled on every pass |
| RATCHET | 1 to 4 hits in the step |
| NUDGE | moves the step by up to half a 16th, early or late |

Turning VELOCITY, PROBABILITY, RATCHET or NUDGE on a step that is off turns
it on.

Second row:

| knob | what it does |
|---|---|
| NOTE | the track's MIDI note |
| LENGTH | the track's length, 1 to 32 steps; tracks of different lengths drift against each other |
| SWING | 0 to 75 % for all tracks; odd 16ths are late by that share of half a 16th, 33 % is a triplet shuffle |
| TEMPO | the internal tempo |
| VOLUME | scales the track's velocities, 0 to 100 % |
| SHIFT | rotates the track's pattern, clockwise later |

The two bottom rows of knobs are left to the page.

## Keys

| role | key | fallback |
|---|---|---|
| `play` (size 2) | PLAY / STOP. With ALT: cycles the sync (internal, MIDI clock, Live) | BUTTON_TOP 0 |
| `toggle` (size 2) | turns the step at the cursor on or off; lit in the track's colour when it is on | BUTTON_TOP 2 |
| `clear` | clears the cursor's track. With ALT: clears every track | BUTTON_TOP 4 |
| `metro` | shows or hides the bar counter: a big 1 to 4 in the middle of the grid, beat 1 in amber, flashing on each beat. In Live sync it counts from Live's song position | BUTTON_TOP 5 |
| `track1` to `track8` | selects the track; labelled with its name | BUTTON_LEFT 0 to 7 |
| `mute1` to `mute8` | mutes the track. With ALT: solo | BUTTON_RIGHT 0 to 7 |

Turning a step on, or changing a note, plays it when the sequencer is
stopped.

## Options

| option | default | |
|---|---|---|
| `sync` | `internal` | `internal`, `midi` or `live` |
| `bpm` | 120 | internal tempo |
| `swing` | 10 | 0 to 75 % |
| `trackNames` | `KICK SNARE CLAP CH OH TOM RIM PERC` | separated by spaces or commas |
| `trackNotes` | `36 38 39 42 46 45 37 56` | one MIDI note per track |
| `trackChannels` | empty | one MIDI channel per track, so one grid can play several Live tracks; tracks left out use `midiChannel` |
| `trackPatterns` | empty | one pattern per track, used when nothing is saved: `x` on, `X` accent, `.` off, `\|` groups bars; its length is the track's length. Replaces the default groove |
| `midiPort` | 0 | |
| `midiChannel` | 10 | |
| `id` | `drum-grid` | names the saved file, so two Drum Grids keep their own |

The pattern, the notes, lengths, volumes, mutes, swing, tempo, sync and the bar counter are
saved in the plugin's data folder and win over the options on the next
start. Delete the saved file to go back to the options and the default
groove (or `trackPatterns`). `names` and `notes` written by hand as arrays of strings also work.
