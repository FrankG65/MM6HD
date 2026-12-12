# MM6-HD-Werkzeug - Einstellungsprogramm fuer den Spielordner MM6-HD
# Aufruf:
#   make -C werkzeug            (baut werkzeug/MM6-HD-Werkzeug.exe)
#   make -C werkzeug symbol     (zeichnet das Programmsymbol werkzeug.ico neu, braucht Python mit Pillow)
CC      = i686-w64-mingw32-gcc
RC      = i686-w64-mingw32-windres
CFLAGS  = -O2 -Wall -Wextra -std=gnu11 -finput-charset=UTF-8
LDFLAGS = -mwindows -static -static-libgcc
LIBS    = -lcomctl32 -lcomdlg32 -lshell32 -lole32 -luuid -luxtheme -lgdi32 -luser32 -lkernel32
OUT     = MM6-HD-Werkzeug.exe

all: $(OUT)

$(OUT): werkzeug.o werkzeug.res.o
	$(CC) $(LDFLAGS) -o $@ werkzeug.o werkzeug.res.o $(LIBS)
	i686-w64-mingw32-strip $@

werkzeug.o: werkzeug.c resource.h
	$(CC) $(CFLAGS) -c -o $@ werkzeug.c

werkzeug.res.o: werkzeug.rc resource.h werkzeug.manifest werkzeug.ico
	$(RC) -c 65001 -O coff -o $@ werkzeug.rc

symbol:
	python3 symbol.py werkzeug.ico

clean:
	rm -f werkzeug.o werkzeug.res.o $(OUT)

.PHONY: all symbol clean
