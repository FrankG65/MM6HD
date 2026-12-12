# Quelltext / Source code

| Ordner / folder | Inhalt / contents |
| --- | --- |
| `mm6hd` | die Erweiterung / the add-on (`mm6hd.dll`): `core.c`, `render.c`, `test.c`, `mm6hd.h`, `Makefile` |
| `werkzeug` | das Werkzeug / the tool (`MM6HD-Tool.exe`, gebaut als / built as `MM6-HD-Werkzeug.exe`): `werkzeug.c`, `werkzeug.rc`, `resource.h`, `werkzeug.manifest`, `werkzeug.ico`, `symbol.py`, `Makefile` |

## Bauen / Building

Unter Linux mit GCC für MinGW-w64 (32 Bit) und GNU Make. On Linux with GCC for MinGW-w64
(32 bit) and GNU Make:

```sh
make -C mm6hd
make -C werkzeug
```

Das Ziel `install` im Makefile von `mm6hd` kopiert die DLL in eine Arbeitskopie des Spiels
und ist nur für die Entwicklung gedacht. `symbol.py` zeichnet das Programmsymbol neu
(Python mit Pillow).

The target `install` in the Makefile of `mm6hd` copies the DLL into a working copy of the
game and is only meant for development. `symbol.py` redraws the program icon (Python with
Pillow).

## Hinweise / Notes

Kommentare im Quelltext sind deutsch. Die Oberfläche des Werkzeugs ist deutsch und englisch,
das Protokoll der Erweiterung (`mm6hd.log`) deutsch. Die Adressen im Quelltext gelten für
die `MM6.exe` und die `MM6patch.dll`, die der GrayFace MM6 Patch 2.5.7 installiert.

Comments in the source are in German. The tool's user interface is German and English, the
add-on's log (`mm6hd.log`) is German. The addresses in the source refer to the
`MM6.exe` and `MM6patch.dll` installed by GrayFace MM6 Patch 2.5.7.

Lizenz / license: GNU GPL Version 2 oder später / version 2 or later, siehe / see
[../NOTICE.md](../NOTICE.md)
