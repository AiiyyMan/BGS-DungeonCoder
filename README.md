# Dungeon Coder

A coding game for the M5Stack **CardputerZero**. You don't steer the hero —
you write a small program, press Enter, and watch Pip carry it out.

![Screenshot](docs/screenshot.png)

Each command is one key press, and the whole word appears in the code:

| Key | Command    | What it does                                        |
|-----|------------|-----------------------------------------------------|
| `F` | `FORWARD`  | Walk 1 tile                                         |
| `J` | `JUMP`     | Leap 2 tiles (over a spike pit or a fire)           |
| `D` | `DUCK`     | Slide 1 tile, low (under a blade or a beam)         |
| `A` | `ATTACK`   | Hit the guard or smash the crate in the next tile   |
| `R` | `REPEAT n` | Run the lines in its bracket n times                |
| `I` | `IF`       | Then pick a danger and a move: `IF PIT: JUMP`       |

A `REPEAT` draws a bracket around its lines. Press a number from 1 to 9 to say how
many times and `Space` when you are done repeating; the
dots beside it light up as the rounds run. An `IF` is always one line: press
`I`, then a danger, then the move to make when Pip sees that danger ahead.

Other keys: `Enter` run, `Del` erase a line, arrows move the cursor (on the
CardputerZero: `Fn` + `F` `Z` `X` `C`), `H` hint, `Esc` back to the level menu.

Hints grow with effort. Before a first try, `H` only says to have a go. After
a try it asks a question that points at the idea. After five tries it gives
a near walkthrough.

Fall in a pit, walk into a blade or get caught by a guard, and the run stops
so you can fix the code. And don't dawdle: if the code runs out before the
door, the ghost trundles in and scares Pip stiff. On some levels the ghost
chases from the start, so wasted moves get you caught.

Any code that reaches the door clears the level. Shorter code earns more
stars, up to three.

There are 30 levels in six worlds of five, one idea per world:

1. Put steps in order
2. Pick the right move for each danger
3. Plan a longer run, with the ghost behind you
4. `REPEAT` one thing
5. `REPEAT` a pattern
6. `IF`, ending in halls that reshuffle on every run

The first version of the game (12 levels, `IF`/`ELSE` blocks) is commit
`b6fdda8`. To go back to it: `git checkout b6fdda8 && make && sudo make install`.
To return to the newest version: `git checkout main && git pull && make && sudo make install`.

## Build and run on the CardputerZero

The game draws straight to the Linux framebuffer (`/dev/fb0`, 320×170) and
reads the keyboard through `/dev/input`, so it needs no libraries.

```sh
sudo apt install build-essential git
git clone https://github.com/AiiyyMan/BGS-DungeonCoder
cd BGS-DungeonCoder
make
sudo make install
```

`make install` adds **Dungeon Coder** to the launcher's app list (it shows up
within a few seconds). Start it from there: the launcher then stops drawing
and gives the game the whole screen. Press `Esc` on the title screen to go
back to the launcher; holding `Esc` for a few seconds force-closes the game.

You can also run `./dungeoncoder` from the launcher's CLI app, but the
launcher keeps drawing while its terminal is open, so its clock, Wi-Fi and
battery icons flash over the top right corner of the game.

Settings (environment variables):

- `DUNGEONCODER_FB` — framebuffer device (default: the LCD, auto-detected)
- `DUNGEONCODER_KBD` — keyboard event device (default: every keyboard found)
- `DUNGEONCODER_SPEAKER` — ALSA playback device
- `DUNGEONCODER_UNLOCK_ALL=1` — open every level
- `DUNGEONCODER_SAVE` — progress file (default `~/.dungeoncoder_save`)

If the colours look wrong, run `./dungeoncoder --test`: it shows colour bars
and the pixel format the screen reports.

## Sound

Every effect and tune is made by the game itself when it starts, from three
8-bit style voices: pulse, triangle and noise (`src/sound.c`). Each command
has its own note, so typing a program plays a little tune; each star rings
higher than the last. There is music on the title screen and while the code
runs, and none while writing code. `M` on the title screen turns sound off
or on, and the game remembers it.

On the CardputerZero the game plays sound by running `aplay` (from
`alsa-utils`, part of the stock system) and sending it samples down a pipe.
If there is no sound:

- look at `/tmp/dungeoncoder-sound.log` for what `aplay` said;
- check the volume with `alsamixer`;
- set `DUNGEONCODER_SPEAKER` to the right device, for example
  `DUNGEONCODER_SPEAKER=plughw:1,0 ./dungeoncoder`. Otherwise the game tries
  `default` and then the first four sound cards.

## Installing from the Test Store

Dungeon Coder is published for the
[Test Store](https://github.com/AiiyyMan/cardputer-test-store), our own
catalogue of CardputerZero apps. GitHub builds the package on every push
(`.github/workflows/release.yml`). A push to `main` with a new `version` in
`app-builder.json` publishes it as a release, which is where the Test Store
picks it up.

## Publishing to the CardputerZero app store

The store listing is in `app-builder.json` (its `store` section), with the
icon and screenshots in `store/`. `python3 assets/make_icon.py` redraws both
icons.

Take the `.deb` from the newest GitHub release, or build it on the
CardputerZero itself:

    make deb                 # makes build/dungeoncoder_0.1.0_arm64.deb

Then publish it with M5Stack's `czdev` tool, from this folder:

    git clone https://github.com/CardputerZero/CardputerZero-AppBuilder ~/AppBuilder
    ~/AppBuilder/czdev login     # once: shows a code to enter on github.com
    ~/AppBuilder/czdev publish   # checks the package and opens a pull request

For a new version, raise `version` in `app-builder.json` and `VERSION` in the
Makefile together.

## Try it on a PC

```sh
sudo apt install libsdl2-dev   # or: brew install sdl2
make sdl
./dungeoncoder-sdl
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
- `src/sound.c` — the sound effects, the tunes and the mixer
- `src/app.c` — screens, code editor, drawing
- `src/gfx.c` — software renderer and font
- `src/plat_fb.c` — CardputerZero backend (framebuffer + evdev)
- `src/plat_sdl.c` — desktop backend
- `src/plat_headless.c` — scripted driver that saves screenshots
