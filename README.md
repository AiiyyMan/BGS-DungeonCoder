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

Other keys: `Enter` run, `Del` erase a line, arrows move the cursor (on the
CardputerZero: `Fn` + `F` `Z` `X` `C`), `H` help, `Esc` back to the level menu.

Fall in a pit, walk into a blade or get caught by a guard, and the run stops
so you can fix the code. And don't dawdle: if the code runs out before the
door, the ghost trundles in and scares Pip stiff. On later levels the ghost
chases from the start, so wasted moves get you caught.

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
sudo make install
```

`make install` adds **Dungeon Coder** to the launcher's app list (it shows up
within a few seconds). Start it from there: the launcher then stops drawing
and gives the game the whole screen. Press `Esc` on the title screen to go
back to the launcher; holding `Esc` for a few seconds force-closes the game.

You can also run `sudo ./cardpop` from the launcher's CLI app, but the
launcher keeps drawing while its terminal is open, so its clock, Wi-Fi and
battery icons flash over the top right corner of the game.

Settings (environment variables):

- `CARDPOP_FB` — framebuffer device (default: the LCD, auto-detected)
- `CARDPOP_KBD` — keyboard event device (default: every keyboard found)
- `CARDPOP_UNLOCK_ALL=1` — open every level
- `CARDPOP_SAVE` — progress file (default `~/.cardpop_save`)

If the colours look wrong, run `sudo ./cardpop --test`: it shows colour bars
and the pixel format the screen reports.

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
