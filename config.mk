VERSION = 0.1
PREFIX = $(HOME)/.local
LIBDIR = $(PREFIX)/lib/rec
MANDIR = $(PREFIX)/share/man
HELPERDIR = /usr/local/bin

CC = cc
CPPFLAGS = -D_GNU_SOURCE -DVERSION=\"$(VERSION)\" -DLIBDIR=\"$(LIBDIR)\"
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2
LDFLAGS =
LDLIBS = -lX11 -lXrandr -lXss
KEYSDEPS = pangocairo cairo-xlib xkbcommon xi xext xfixes xrandr x11
