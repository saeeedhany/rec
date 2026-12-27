include config.mk

all: rec recorder

config.h:
	cp config.def.h $@

rec: rec.c config.h config.mk
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ rec.c $(LDFLAGS) $(LDLIBS)

recorder:
	sh recorder.sh

test:
	sh test.sh

install: all
	mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(LIBDIR)
	install -m 755 rec $(DESTDIR)$(PREFIX)/bin/rec
	install -m 755 build/recorder/gpu-screen-recorder $(DESTDIR)$(LIBDIR)/gpu-screen-recorder

helper: recorder
	sudo install -o root -g root -m 755 build/recorder/gsr-kms-server $(HELPERDIR)/gsr-kms-server
	sudo setcap cap_sys_admin+ep $(HELPERDIR)/gsr-kms-server

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/rec $(DESTDIR)$(LIBDIR)/gpu-screen-recorder

clean:
	rm -f rec

.PHONY: all recorder test install helper uninstall clean
