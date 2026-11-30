# Dungeon Coder

A coding game for the M5Stack **CardputerZero**. You don't steer the hero —
you write a small program, press Enter, and watch Pip carry it out.

![Screenshot](docs/screenshot.png)

Each command is one key press, and the whole word appears in the code:

| Key | Command    | What it does                                   |
|-----|------------|------------------------------------------------|
| `F` | `FORWARD`  | Walk 1 tile                                    |
| `J` | `JUMP`     | Leap 2 tiles (over a spike pit)                |
| `D` | `DUCK`     | Slide 1 tile, low (under hanging blades)       |
| `A` | `ATTACK`   | Hit the guard in the next tile                 |
| `R` | `REPEAT n` | Run a block 2–9 times (press a number to set)  |
| `P` | `IF PIT`   | Run a block only if a pit is next              |
| `B` | `IF BLADE` | Run a block only if a blade is next            |
| `G` | `IF GUARD` | Run a block only if a guard is next            |
| `E` | `ELSE`     | The other branch of an `IF`                    |
| `X` | `END`      | Close a block (added for you automatically)    |

Other keys: `Enter` run, `Del` erase a line, `;` `.` `,` `/` (or arrows) move
the cursor, `H` help, `Esc` back to the level menu.

Fall in a pit, walk into a blade or a guard, or let the ghost catch up, and
Pip goes back to the start so you can fix the code.

The 12 levels introduce one idea at a time: sequences, then `REPEAT` loops
(levels with a line limit), then a ghost that punishes wasted moves, then
`IF`/`ELSE`, and finally halls that reshuffle on every run, so only code that
looks ahead and decides can win.

## Build and run on the CardputerZero

The game draws straight to the Linux framebuffer (`/dev/fb0`, 320×170) and
reads the keyboard through `/dev/input`, so it needs no libraries.

```sh
sudo apt install build-essential git
git clone https://github.com/AiiyyMan/CardPoP.git
cd CardPoP
make
sudo ./cardpop
```

`sudo` is only needed if your user can't open `/dev/fb0` and `/dev/input`;
adding the user to the `video` and `input` groups works too. If the stock
launcher is drawing to the screen at the same time, run the game from an SSH
session or stop the launcher first.

Settings (environment variables):

- `CARDPOP_FB` — framebuffer device (default `/dev/fb0`)
- `CARDPOP_KBD` — keyboard event device (default: every keyboard found)
- `CARDPOP_UNLOCK_ALL=1` — open every level
- `CARDPOP_SAVE` — progress file (default `~/.cardpop_save`)

> The framebuffer backend has not been run on real CardputerZero hardware
> yet. It was written from the device's published specs; the game itself is
> tested with the desktop and scripted builds below.

## Try it on a PC

```sh
sudo apt install libsdl2-dev   # or: brew install sdl2
make sdl
./cardpop-sdl
```

## Tests

```sh
make test
```

The tests solve every level within its line limit (500 shuffles for the
random ones), check each way of failing, and check that broken programs are
rejected.

## Code layout

- `src/sim.c` — the rules: program interpreter and dungeon simulation
- `src/levels.c` — the levels
- `src/app.c` — screens, code editor, drawing
- `src/gfx.c` — software renderer and font
- `src/plat_fb.c` — CardputerZero backend (framebuffer + evdev)
- `src/plat_sdl.c` — desktop backend
- `src/plat_headless.c` — scripted driver that saves screenshots
