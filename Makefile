# Dungeon Coder
#   make          build for the CardputerZero / Raspberry Pi (framebuffer)
#   make sdl      build the desktop preview (needs SDL2)
#   sudo make install   add the game to the CardputerZero launcher's app list
#   sudo make uninstall remove it again
#   make test     run the game-rule tests
#   make headless build the scripted screenshot driver

CC      ?= cc
CFLAGS  ?= -O2
CFLAGS  += -std=c11 -Wall -Wextra
CORE    := src/sim.c src/levels.c
GAME    := src/main.c src/app.c src/gfx.c $(CORE)
HEADERS := $(wildcard src/*.h)

all: cardpop

cardpop: $(GAME) src/plat_fb.c $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(GAME) src/plat_fb.c -lm

sdl: cardpop-sdl
cardpop-sdl: $(GAME) src/plat_sdl.c $(HEADERS)
	$(CC) $(CFLAGS) $$(sdl2-config --cflags) -o $@ $(GAME) src/plat_sdl.c \
		$$(sdl2-config --libs) -lm

headless: cardpop-headless
cardpop-headless: $(GAME) src/plat_headless.c $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(GAME) src/plat_headless.c -lm

test: test_sim
	./test_sim
test_sim: tests/test_sim.c $(CORE) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ tests/test_sim.c $(CORE)

# The stock launcher lists every .desktop file in its applications folder and
# gives an app started from there the whole screen.
APPLAUNCH ?= /usr/share/APPLaunch

install: cardpop
	install -d $(APPLAUNCH)/bin $(APPLAUNCH)/applications $(APPLAUNCH)/share/images
	install -m 644 assets/cardpop_100.png $(APPLAUNCH)/share/images/cardpop_100.png
	install -m 755 cardpop $(APPLAUNCH)/bin/cardpop
	install -m 644 cardpop.desktop $(APPLAUNCH)/applications/cardpop.desktop

uninstall:
	$(RM) $(APPLAUNCH)/bin/cardpop $(APPLAUNCH)/applications/cardpop.desktop \
		$(APPLAUNCH)/share/images/cardpop_100.png

clean:
	$(RM) cardpop cardpop-sdl cardpop-headless test_sim

.PHONY: all sdl headless test clean install uninstall
