include config.mk

all: rec rec-keys recorder

config.h:
	cp config.def.h $@

rec: rec.c config.h config.mk
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ rec.c $(LDFLAGS) $(LDLIBS)

rec-keys: keys.c config.h config.mk
	$(CC) $(CPPFLAGS) -DKEYS $(CFLAGS) -Wno-unused-variable -Wno-unused-const-variable `pkg-config --cflags $(KEYSDEPS)` -o $@ keys.c $(LDFLAGS) `pkg-config --libs $(KEYSDEPS)` -lm

recorder:
	sh recorder.sh

test:
	sh test.sh
	sh test_share.sh

install: all
	mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(LIBDIR)
	install -m 755 rec $(DESTDIR)$(PREFIX)/bin/rec
	install -m 755 build/recorder/gpu-screen-recorder $(DESTDIR)$(LIBDIR)/gpu-screen-recorder
	install -m 755 rec-keys $(DESTDIR)$(LIBDIR)/rec-keys
	install -m 755 share.sh $(DESTDIR)$(LIBDIR)/share
	install -m 644 trim.lua $(DESTDIR)$(LIBDIR)/trim.lua

helper: recorder
	sudo install -o root -g root -m 755 build/recorder/gsr-kms-server $(HELPERDIR)/gsr-kms-server
	sudo setcap cap_sys_admin+ep $(HELPERDIR)/gsr-kms-server

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/rec $(DESTDIR)$(LIBDIR)/gpu-screen-recorder $(DESTDIR)$(LIBDIR)/rec-keys $(DESTDIR)$(LIBDIR)/share $(DESTDIR)$(LIBDIR)/trim.lua
	-rmdir $(DESTDIR)$(LIBDIR)

clean:
	rm -f rec rec-keys

.PHONY: all recorder test install helper uninstall clean
