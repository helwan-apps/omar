# omar - the Omar text editor (GTK3 + GtkSourceView 4)
PREFIX  ?= /usr
DESTDIR ?=
CC      ?= cc
CFLAGS  ?= -O2 -g
override CFLAGS += -std=gnu11 -Wall -Wextra -Wno-unused-parameter $(shell pkg-config --cflags gtk+-3.0 gtksourceview-4 uchardet vte-2.91 gspell-1) -DLOCALEDIR=\"$(PREFIX)/share/locale\"
override CFLAGS += -DOMAR_LANGDIR=\"$(PREFIX)/share/omar/language-specs\"
LIBS    := $(shell pkg-config --libs gtk+-3.0 gtksourceview-4 uchardet vte-2.91 gspell-1)

all: omar build/ar.mo

build/ar.mo: po/ar.po
	@mkdir -p build
	msgfmt --check -o $@ $<

omar: main.c core.c encoding.c features.c smart.c lsp.c ide.c core.h encoding.h features.h smart.h lsp.h ide.h
	$(CC) $(CFLAGS) -o $@ main.c core.c encoding.c features.c smart.c lsp.c ide.c $(LDFLAGS) $(LIBS)

check: build/unit build/smart
	./build/unit
	./build/smart

build/smart: tests/smart.c smart.c smart.h lsp.c lsp.h
	@mkdir -p build
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -o $@ tests/smart.c smart.c lsp.c $(shell pkg-config --cflags --libs gio-2.0)

build/unit: tests/unit.c core.c core.h
	@mkdir -p build
	$(CC) -std=gnu11 -Wall -Wextra -o $@ tests/unit.c core.c $(shell pkg-config --cflags --libs glib-2.0)

install: all
	install -Dm644 build/ar.mo $(DESTDIR)$(PREFIX)/share/locale/ar/LC_MESSAGES/omar.mo
	install -Dm755 omar $(DESTDIR)$(PREFIX)/bin/omar
	install -d $(DESTDIR)$(PREFIX)/share/omar/language-specs
	install -m644 data/language-specs/*.lang $(DESTDIR)$(PREFIX)/share/omar/language-specs/
	install -Dm644 data/omar.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/omar.svg
	install -Dm644 LICENSE $(DESTDIR)$(PREFIX)/share/licenses/omar/LICENSE
	install -Dm644 omar.desktop $(DESTDIR)$(PREFIX)/share/applications/omar.desktop

clean:
	rm -rf omar build

.PHONY: all check install clean
