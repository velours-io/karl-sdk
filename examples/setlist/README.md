# Setlist

A setlist for live shows. Each song has a key. Pressing it sends the song's Program Change, sets the tempo of the MIDI clock KARL sends, and shows the song's name and notes or lyrics on the whole page.

## Controls

- Song keys: select the song. Pressing the current song again sends its Program Change again. A song that is running stops when another one is selected.
- START: counts one bar in on the display (a big 4 3 2 1 with the page flashing on each beat), then sends MIDI Start. Press it again to stop (MIDI Stop), or to cancel a count-in.
- PREV and NEXT: the song before or after. ALT + START also goes to the next song. ALT + PREV clears the played marks.
- Top row knobs: the first scrolls the notes a line at a time, the second nudges the tempo of the current song by 1 BPM, the third sets the text size of the notes. Each knob's name sits above it and shows the value for a moment after a turn.

Key colors: the current song is white (green flashing on the beat while it plays, amber during the count-in), the next song is dim amber, songs already played are dark, the rest are grey.

## Keys

| role | default slot |
|---|---|
| `start` (size 2) | BUTTON_TOP 0 |
| `prev` | BUTTON_LEFT 6 |
| `next` | BUTTON_LEFT 7 |
| `song1` to `song10` | BUTTON_TOP 2 to 11 |
| `song11` to `song18` | BUTTON_RIGHT 0 to 7 |
| `song19`, `song20` | BUTTON_LEFT 0, 1 |

A role named in the control's `"keys"` wins over its default slot. Only the songs in the list claim a key. The bottom row stays free for the page links.

## The display

The current song's name is shown large between the first two knob rows. The notes fill the two bands between the lower knob rows, wrapped to the width of the page. Above the top knobs are the knob names and the song's place in the list with the next song's name. Along the bottom are the tempo, the program, four beat bars, the bar count and the transport state.

## Options

- `songs`: up to 20, written in the JSON tab of the configurator: `[{"name": "Opening", "bpm": 92, "program": 4, "notes": "Intro 8 bars\nVerse soft"}]`. `program` is the value sent (0 to 127) and can be left out to send none. `label` sets the key's text, otherwise the name is shortened to 10 characters. Without `songs`, a demo list of 8 songs is shown.
- `programChannel`: the Program Change channel, 1 to 16 (default 1).
- `midiPort`: the port for everything sent (default 0).
- `clockOut`: when true (the default), KARL sends MIDI clock at the current song's tempo all the time, and Start and Stop with START. When false, START only counts in and shows the beat.
- `id`: names the saved state (default `setlist`). The current song and the text size are saved. Tempo nudges last until KARL restarts.

## Footprint

The whole page: `{"page": true}`.
