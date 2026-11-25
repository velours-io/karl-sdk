# Paddles

A party game for up to 24 players, one per knob. Each knob guards a core with a paddle, and every ball sent back plays a MIDI note, so a round makes music.

## Playing

Each knob sits on its core. A short arc paddle swings around it at the knob's angle: turn the knob and the paddle follows. Balls fly around the arena and bounce off its walls. A ball that meets a paddle is sent back, and turning the knob as it hits gives the ball a sideways kick. A ball that gets past the paddle hits the core: the core flashes red and the ball bounces off.

Press START to begin a round. Every knob that has been read is a player. Two balls start the round, a new ball comes every 20 seconds, and the balls speed up as the round goes on.

In survival, a core hit costs a life (3 by default, shown as small dots above the knob). With no lives left the core goes dark and its paddle disappears, and balls fly over it. The last core standing wins. In endless, a core hit takes a point away and the round runs until END ROUND.

Each knob's score (paddle hits) shows above right of it during a round. Between rounds the same spot shows the knob's name: column letter and row number, A1 at the top left.

## Sound

Every paddle hit sends the knob's note on the control's port and channel. The notes run up a minor pentatonic scale from C3 (note 48), starting at the bottom left knob and climbing one step per column and three steps per row. Faster balls and hits straight on are louder. A core hit sends C2 (note 36).

## What it shows

A dark arena inside the key label strips. Each core has a ring in its knob's colour, a faint circle where its paddle travels and the paddle itself, which flashes white on a hit. Balls glow with a short trail and burn redder as they speed up, and hits throw sparks. During a round the mode, the number of balls, the time and the cores left show in the lane between the second and third rows. At the end of a round the winner shows in that lane, the round's ranking in the lane above and the best scores of the mode in the lane below. Before the first round the title and the best scores show.

## Keys

| role | label | default key |
|---|---|---|
| `start` | START / END ROUND / NEW ROUND (big key) | BUTTON_TOP 0 |
| `more` | BALLS + | BUTTON_TOP 2 |
| `reset` | RESET | BUTTON_TOP 3 |
| `mode` | SURVIVAL / ENDLESS | BUTTON_TOP 4 |

START begins a round, ends one that is running, and begins the next after a round. BALLS + adds a ball now (16 at most) and shows how many are in play. RESET clears the round and goes back to the start screen. ALT + RESET also clears the best scores. MODE picks survival or endless for the next round.

## Options

Footprint: the whole page.

| option | default | what |
|---|---|---|
| `lives` | 3 | lives per core in survival, 1 to 9 |
| `midiPort` | 0 | MIDI port |
| `midiChannel` | 1 | MIDI channel, 1 to 16 |
| `id` | `paddles` | names the saved file |

The mode and the five best scores of each mode are saved in `<id>.json` in the plugin's data folder. The game only moves while its page shows. Notes that are playing still end when you leave the page.
