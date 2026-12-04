# Dungeon Coder
#   make          build for the CardputerZero / Raspberry Pi (framebuffer)
#   make sdl      build the desktop preview (needs SDL2)
#   sudo make install   add the game to the CardputerZero launcher's app list
#   sudo make uninstall remove it again
#   make test     run the game-rule tests
#   make headless build the scripted screenshot driver
#   make deb      build the app store package (build/dungeoncoder_VERSION_arm64.deb)

CC      ?= cc
CFLAGS  ?= -O2
CFLAGS  += -std=c11 -Wall -Wextra
CORE    := src/sim.c src/levels.c
GAME    := src/main.c src/app.c src/gfx.c src/sound.c $(CORE)
HEADERS := $(wildcard src/*.h)

all: dungeoncoder

dungeoncoder: $(GAME) src/plat_fb.c $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(GAME) src/plat_fb.c -lm

sdl: dungeoncoder-sdl
dungeoncoder-sdl: $(GAME) src/plat_sdl.c $(HEADERS)
	$(CC) $(CFLAGS) $$(sdl2-config --cflags) -o $@ $(GAME) src/plat_sdl.c \
		$$(sdl2-config --libs) -lm

headless: dungeoncoder-headless
dungeoncoder-headless: $(GAME) src/plat_headless.c $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(GAME) src/plat_headless.c -lm

test: test_sim
	./test_sim
test_sim: tests/test_sim.c $(CORE) $(HEADERS)
	$(CC) $(CFLAGS) -o $@ tests/test_sim.c $(CORE)

# The stock launcher lists every .desktop file in its applications folder and
# gives an app started from there the whole screen.
APPLAUNCH ?= /usr/share/APPLaunch

install: dungeoncoder
	install -d $(APPLAUNCH)/bin $(APPLAUNCH)/applications $(APPLAUNCH)/share/images
	install -m 644 assets/dungeoncoder_100.png $(APPLAUNCH)/share/images/dungeoncoder_100.png
	install -m 755 dungeoncoder $(APPLAUNCH)/bin/dungeoncoder
	install -m 644 dungeoncoder.desktop $(APPLAUNCH)/applications/dungeoncoder.desktop
	@# The game was first installed under the name "cardpop": take that out.
	$(RM) $(APPLAUNCH)/bin/cardpop $(APPLAUNCH)/applications/cardpop.desktop \
		$(APPLAUNCH)/share/images/cardpop_100.png

uninstall:
	$(RM) $(APPLAUNCH)/bin/dungeoncoder $(APPLAUNCH)/applications/dungeoncoder.desktop \
		$(APPLAUNCH)/share/images/dungeoncoder_100.png

# The app store installs this package. GitHub Actions builds it for the
# device (make deb CC=aarch64-linux-gnu-gcc ARCH=arm64); built on the
# CardputerZero itself, plain "make deb" works too. VERSION must match
# app-builder.json.
VERSION ?= 0.2.0
ARCH    ?= $(shell dpkg --print-architecture)
PKG     := build/pkg

deb: dungeoncoder
	$(RM) -r $(PKG)
	install -D -m 755 dungeoncoder $(PKG)/usr/share/APPLaunch/bin/dungeoncoder
	install -D -m 644 assets/dungeoncoder_100.png \
		$(PKG)/usr/share/APPLaunch/share/images/dungeoncoder_100.png
	install -D -m 644 dungeoncoder.desktop \
		$(PKG)/usr/share/APPLaunch/applications/dungeoncoder.desktop
	mkdir -p $(PKG)/DEBIAN
	printf '%s\n' \
		'Package: dungeoncoder' \
		'Version: $(VERSION)' \
		'Architecture: $(ARCH)' \
		'Maintainer: AiiyyMan <aiiyyman@users.noreply.github.com>' \
		'Depends: alsa-utils' \
		'Section: APPLaunch' \
		'Priority: optional' \
		'Homepage: https://github.com/AiiyyMan/BGS-DungeonCoder' \
		'Description: Dungeon Coder, a first coding game for the CardputerZero' \
		' Write a short program and watch Pip run it through the dungeon.' \
		> $(PKG)/DEBIAN/control
	dpkg-deb --root-owner-group -b $(PKG) build/dungeoncoder_$(VERSION)_$(ARCH).deb
	$(RM) -r $(PKG)

clean:
	$(RM) dungeoncoder dungeoncoder-sdl dungeoncoder-headless test_sim
	$(RM) -r build

.PHONY: all sdl headless test clean install uninstall deb
