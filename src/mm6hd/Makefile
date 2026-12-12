# MM6HD - Erweiterung fuer Might and Magic VI
# Aufruf:
#   make -C src            (baut src/mm6hd.dll)
#   make -C src install    (kopiert die DLL nach build/MM6-HD/ExeMods)
CC      = i686-w64-mingw32-gcc
CFLAGS  = -O2 -Wall -Wextra -std=gnu11 -march=pentium4 -mfpmath=sse -fno-strict-aliasing
LDFLAGS = -shared -static-libgcc -Wl,--enable-stdcall-fixup -Wl,--kill-at
SRC     = core.c render.c test.c
OBJ     = $(SRC:.c=.o)
OUT     = mm6hd.dll
DEST    = ../build/MM6-HD/ExeMods

all: $(OUT)

$(OUT): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) -luser32 -lgdi32 -lkernel32 -lm
	i686-w64-mingw32-strip --strip-unneeded $@

%.o: %.c mm6hd.h
	$(CC) $(CFLAGS) -c -o $@ $<

install: $(OUT)
	mkdir -p $(DEST)
	cp $(OUT) $(DEST)/

clean:
	rm -f $(OBJ) $(OUT)

.PHONY: all install clean
