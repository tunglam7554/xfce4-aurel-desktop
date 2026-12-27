# xfce4-controlcenter-applet
PKGS     := libxfce4panel-2.0 libxfce4ui-2 gtk+-3.0 gio-2.0 libxfconf-0 libxfce4util-1.0
KEYBINDER_PKG := $(shell pkg-config --exists keybinder-3.0 && echo keybinder-3.0)
PREFIX   ?= /usr
LIBDIR   ?= $(shell pkg-config --variable=libdir libxfce4panel-2.0)
PLUGDIR   = $(DESTDIR)$(LIBDIR)/xfce4/panel/plugins
DESKDIR   = $(DESTDIR)$(PREFIX)/share/xfce4/panel/plugins
ICONDIR   = $(DESTDIR)$(PREFIX)/share/icons/hicolor

CFLAGS  ?= -O2 -g
CFLAGS  += -Wall -Wextra -Wno-unused-parameter -fPIC -I. \
           -DG_LOG_DOMAIN=\"xfce4-controlcenter\" $(shell pkg-config --cflags $(PKGS))
LIBS     = $(shell pkg-config --libs $(PKGS))
ifneq ($(KEYBINDER_PKG),)
CFLAGS  += -DHAVE_KEYBINDER $(shell pkg-config --cflags $(KEYBINDER_PKG))
LIBS    += $(shell pkg-config --libs $(KEYBINDER_PKG))
endif

CORE     = core/service.c core/manager.c core/log.c
SERVICES = services/dbus-util.c services/registry.c services/wifi.c \
	   services/bluetooth.c services/nightlight.c services/dnd.c \
	   services/vpn.c services/power-profile.c
UI       = ui/tile.c ui/controls.c ui/media.c ui/popup.c
PLUGIN   = plugin/plugin.c

LIB = libxfce4controlcenter.so

all: $(LIB)

$(LIB): $(PLUGIN) $(CORE) $(SERVICES) $(UI)
	$(CC) $(CFLAGS) -shared -o $@ $^ $(LDFLAGS) $(LIBS)

# Standalone window with fake services, for UI work without a panel.
preview: tests/preview.c tests/mock-service.c $(CORE) $(UI)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) $(LIBS)

install: $(LIB)
	install -d $(PLUGDIR) $(DESKDIR) $(ICONDIR)/symbolic/apps
	install -m 755 $(LIB) $(PLUGDIR)/$(LIB)
	install -m 644 data/xfce4-controlcenter.desktop $(DESKDIR)/xfce4-controlcenter.desktop
	install -m 644 data/icons/hicolor/symbolic/apps/xfce4-controlcenter-symbolic.svg \
	        $(ICONDIR)/symbolic/apps/
	-gtk-update-icon-cache -q -t -f $(DESTDIR)$(PREFIX)/share/icons/hicolor

uninstall:
	rm -f $(PLUGDIR)/$(LIB) $(DESKDIR)/xfce4-controlcenter.desktop \
	      $(ICONDIR)/symbolic/apps/xfce4-controlcenter-symbolic.svg
	-gtk-update-icon-cache -q -t -f $(DESTDIR)$(PREFIX)/share/icons/hicolor

clean:
	rm -f $(LIB) preview

.PHONY: all install uninstall clean
