# PanelMode for AmigaOS 4.1 (PowerBook G4: native panel resolution)
#   make CC=/path/to/ppc-amigaos-gcc
CC      ?= ppc-amigaos-gcc
PanelMode: panelmode.c
	$(CC) -O2 -Wall -std=gnu99 -Wno-deprecated-declarations -o $@ $<
clean:
	rm -f PanelMode
.PHONY: clean
