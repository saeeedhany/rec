VERSION = 0.1
PREFIX = $(HOME)/.local
LIBDIR = $(PREFIX)/lib/rec

CC = cc
CPPFLAGS = -D_GNU_SOURCE -DVERSION=\"$(VERSION)\" -DPLUGIN=\"$(LIBDIR)/popups.so\"
CFLAGS = -std=c99 -Wall -Wextra -pedantic -O2
LDFLAGS =
LDLIBS = -lX11 -lXrandr
PLUGINLIBS = -lEGL -lGLESv2 -lX11 -lX11-xcb -lxcb -lXcomposite -lXfixes
