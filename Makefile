include config.mk

unexport CPPFLAGS CFLAGS LDFLAGS

all: deps rec rec-keys recorder

deps:
	@CC="$(CC)" sh deps.sh

config.h:
	cp config.def.h $@

.flags: always
	@echo '$(CC) $(CPPFLAGS) $(CFLAGS)' | cmp -s - $@ || echo '$(CC) $(CPPFLAGS) $(CFLAGS)' > $@

rec: rec.c config.h config.mk .flags
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ rec.c $(LDFLAGS) $(LDLIBS)

rec-keys: keys.c config.h config.mk .flags
	$(CC) $(CPPFLAGS) -DKEYS $(CFLAGS) -Wno-unused-variable -Wno-unused-const-variable `pkg-config --cflags $(KEYSDEPS)` -o $@ keys.c $(LDFLAGS) `pkg-config --libs $(KEYSDEPS)` -lm

recorder: | deps
	sh recorder.sh

test:
	sh test.sh
	sh test_share.sh

test-recorder: recorder
	sh test_recorder.sh

install: all
	mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(LIBDIR) $(DESTDIR)$(MANDIR)/man1 $(DESTDIR)$(MANDIR)/man5
	install -m 755 rec $(DESTDIR)$(PREFIX)/bin/rec
	install -m 755 build/recorder/gpu-screen-recorder $(DESTDIR)$(LIBDIR)/gpu-screen-recorder
	install -m 755 rec-keys $(DESTDIR)$(LIBDIR)/rec-keys
	install -m 755 share.sh $(DESTDIR)$(LIBDIR)/share
	install -m 644 trim.lua $(DESTDIR)$(LIBDIR)/trim.lua
	install -m 644 man/rec.1 $(DESTDIR)$(MANDIR)/man1/rec.1
	install -m 644 man/rec-config.5 $(DESTDIR)$(MANDIR)/man5/rec-config.5

helper: recorder
	sudo install -o root -g root -m 755 build/recorder/gsr-kms-server $(HELPERDIR)/gsr-kms-server
	sudo setcap cap_sys_admin+ep $(HELPERDIR)/gsr-kms-server

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/rec $(DESTDIR)$(LIBDIR)/gpu-screen-recorder $(DESTDIR)$(LIBDIR)/rec-keys $(DESTDIR)$(LIBDIR)/share $(DESTDIR)$(LIBDIR)/trim.lua $(DESTDIR)$(MANDIR)/man1/rec.1 $(DESTDIR)$(MANDIR)/man5/rec-config.5
	-rmdir $(DESTDIR)$(LIBDIR)

site:
	python3 site/build.py

clean:
	rm -f rec rec-keys .flags

.PHONY: all always deps site recorder test test-recorder install helper uninstall clean
