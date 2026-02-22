CC ?= cc
CFLAGS = -std=c89 -Wall -Wextra -pedantic
PREFIX ?= /usr/local

mpath: mpath.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f mpath

install: mpath
	install -d $(PREFIX)/bin
	install -m 755 mpath $(PREFIX)/bin/mpath

.PHONY: clean install
