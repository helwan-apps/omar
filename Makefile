# omar - the Omar text editor (GTK3 + GtkSourceView 4)
PREFIX  ?= /usr
DESTDIR ?=
CC      ?= cc
CFLAGS  ?= -O2 -g
override CFLAGS += -std=gnu11 -Wall -Wextra -Wno-unused-parameter $(shell pkg-config --cflags gtk+-3.0 gtksourceview-4 uchardet) -DLOCALEDIR=\"$(PREFIX)/share/locale\"
LIBS    := $(shell pkg-config --libs gtk+-3.0 gtksourceview-4 uchardet)

all: omar build/ar.mo

build/ar.mo: po/ar.po
	@mkdir -p build
	msgfmt --check -o $@ $<

omar: main.c core.c encoding.c core.h encoding.h
	$(CC) $(CFLAGS) -o $@ main.c core.c encoding.c $(LDFLAGS) $(LIBS)

check: build/unit
	./build/unit

build/unit: tests/unit.c core.c core.h
	@mkdir -p build
	$(CC) -std=gnu11 -Wall -Wextra -o $@ tests/unit.c core.c $(shell pkg-config --cflags --libs glib-2.0)

install: all
	install -Dm644 build/ar.mo $(DESTDIR)$(PREFIX)/share/locale/ar/LC_MESSAGES/omar.mo
	install -Dm755 omar $(DESTDIR)$(PREFIX)/bin/omar
	install -Dm644 omar.desktop $(DESTDIR)$(PREFIX)/share/applications/omar.desktop

clean:
	rm -rf omar build

.PHONY: all check install clean
