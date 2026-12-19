CC      ?= gcc
PREFIX  ?= /usr
SYSCONFDIR ?= /etc
DATADIR ?= $(PREFIX)/share/aurel-login-greeter
BIN     = aurel-login-greeter

PKGS    = gtk+-3.0 x11 liblightdm-gobject-1 libpulse libpulse-mainloop-glib
CFLAGS  += -O2 -Wall -Wextra -std=gnu11 $(shell pkg-config --cflags $(PKGS)) \
           -DDATADIR=\"$(DATADIR)\" -DSYSCONFDIR=\"$(SYSCONFDIR)\"
LDLIBS  += $(shell pkg-config --libs $(PKGS)) -lm

SRC = $(wildcard src/*.c)
OBJ = $(SRC:.c=.o)

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

%.o: %.c $(wildcard src/*.h)
	$(CC) $(CFLAGS) -c -o $@ $<

# Try the UI inside your normal desktop session (password: demo)
run: $(BIN)
	AUREL_LOGIN_GREETER_CONF=$(CURDIR)/data/greeter.conf \
	AUREL_LOGIN_GREETER_DATADIR=$(CURDIR)/data \
	./$(BIN) --preview

install: $(BIN)
	install -Dm755 $(BIN) $(DESTDIR)$(PREFIX)/bin/$(BIN)
	install -Dm644 data/greeter.css $(DESTDIR)$(DATADIR)/greeter.css
	install -Dm644 data/greeter.conf $(DESTDIR)$(SYSCONFDIR)/aurel-login-greeter/greeter.conf
	install -Dm644 data/$(BIN).desktop $(DESTDIR)$(PREFIX)/share/xgreeters/$(BIN).desktop
	install -Dm644 data/50-$(BIN).conf $(DESTDIR)$(SYSCONFDIR)/lightdm/lightdm.conf.d/50-$(BIN).conf

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(BIN) $(DESTDIR)$(PREFIX)/share/xgreeters/$(BIN).desktop \
	      $(DESTDIR)$(SYSCONFDIR)/lightdm/lightdm.conf.d/50-$(BIN).conf
	rm -rf $(DESTDIR)$(DATADIR) $(DESTDIR)$(SYSCONFDIR)/aurel-login-greeter

clean:
	rm -f $(OBJ) $(BIN)

.PHONY: all run install uninstall clean
