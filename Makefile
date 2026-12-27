include config.mk

all: rec popups.so

config.h:
	cp config.def.h $@

rec: rec.c config.h config.mk
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ rec.c $(LDFLAGS) $(LDLIBS)

popups.so: popups.c config.mk
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -shared -o $@ popups.c $(LDFLAGS) $(PLUGINLIBS)

test:
	sh test.sh

install: all
	mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(LIBDIR)
	install -m 755 rec $(DESTDIR)$(PREFIX)/bin/rec
	install -m 755 popups.so $(DESTDIR)$(LIBDIR)/popups.so

recorder:
	sh recorder.sh

patched:
	sh patched.sh $(DESTDIR)$(LIBDIR)

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/rec $(DESTDIR)$(LIBDIR)/popups.so $(DESTDIR)$(LIBDIR)/gpu-screen-recorder

clean:
	rm -f rec popups.so

.PHONY: all test install recorder patched uninstall clean
