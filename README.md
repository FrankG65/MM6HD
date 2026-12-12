<a name="english"></a>

# MM6HD – Might and Magic VI in high resolution

> **Deutsch:** Die deutsche Anleitung steht [weiter unten auf dieser Seite](#deutsch) und als eigene Datei in [LIESMICH.md](LIESMICH.md).

**PDF:** this guide is also available as a PDF to download and print:
[User guide (English)](docs/MM6HD-User-Guide-en.pdf),
[Handbuch (Deutsch)](docs/MM6HD-Handbuch-de.pdf)

MM6HD is a free, unofficial add-on for *Might and Magic VI: The Mandate of Heaven*.
The game renders its 3D world at 640 × 480 only and scales that picture up. With MM6HD the
3D world is rendered at the resolution of your screen, from 1024 × 768 up to 3840 × 2160.
On wide screens it shows more of the world to the left and right without stretching
anything. The interface panels stay as they are.

This repository contains **no game files** and no third-party files. You need your own,
purchased copy of the game. MM6HD upgrades that copy.

MM6HD is provided **without warranty; you use it at your own risk**. See
[Disclaimer](#disclaimer-use-at-your-own-risk) below.

MM6HD was made by [FrankG65](https://github.com/FrankG65) with the help of the AI assistant
Claude (Anthropic).

## What you need

1. Might and Magic VI, your own purchased copy (for example from GOG).
2. [GrayFace MM6 Patch](https://grayface.github.io/mm/), exactly version 2.5.7. It is free.
   For non-English versions of the game use the edition "for localized versions".
3. Windows 10 or 11.

## Installation

### The easy way: the tool

The folder `copy-into-game-folder` contains a small tool, `MM6HD-Tool.exe`. It speaks
English and German: on a German Windows it starts in German, otherwise in English, and the
button at the bottom switches the language.

1. Download GrayFace MM6 Patch 2.5.7 from <https://grayface.github.io/mm/>. Download only,
   do not run it.
2. Start `MM6HD-Tool.exe` from the folder `copy-into-game-folder`. It shows the tab
   **Set up**.
3. Fill in three fields and click **Set up now**:
   - **Existing game**: the folder containing `MM6.exe`
   - **New game folder**: suggested `C:\Games\MM6-HD`
   - **Patch file**: the downloaded patch file

![The tab "Set up" of the tool](docs/tool-setup-en.png)

The tool copies the game, installs the patch into the copy and adds MM6HD. Your existing
game is only read and never changed. If patch 2.5.7 is already installed in your existing
game, no patch file is needed. Afterwards start the game with the desktop shortcut or with
`MM6.exe` in the new folder.

Neither the tool nor the patch is signed. If Windows asks, answer Yes.

### By hand, in four steps

1. Copy your game folder, for example to `C:\Games\MM6-HD`. Your original installation
   stays untouched. Do not use `C:\Program Files`, the game cannot save there without
   extra rights.
2. Install GrayFace MM6 Patch 2.5.7 into that copy.
3. Copy the **contents** of the folder `copy-into-game-folder` into the copy.
   Afterwards it contains, among others, `ExeMods\mm6hd.dll`.
4. Start `MM6.exe`. The game runs full screen at the resolution of your screen.

### Quick check

Double-click `MM6HD-Selftest.bat` in the game folder or click **Start self-test** in the
tool. The game clicks its own way into the game world, takes screenshots (subfolder
`shots`) and quits after about one minute. Do not touch mouse and keyboard meanwhile.

## Settings

The easiest way is `MM6HD-Tool.exe` in the game folder:

| Tab | What it does |
| --- | --- |
| Set up | turn your existing game into a high-resolution copy |
| Overview | status, start game, self-test, desktop shortcut, verify files |
| Copy | copy the whole game folder to another place |
| Texture pack | switch finer textures on and off (see below) |
| Settings | high resolution, widescreen, render quality |
| Log | view `mm6hd.log` with a summary of the last game start |
| Add-on | swap `mm6hd.dll` for another version |

The tool only writes into the game folder. Before it replaces an existing file with a
different one, it asks first and offers three answers: **Back up and replace** (the current
file is first moved to the subfolder `Sicherung`, German for "backup"), **Replace without
backup**, or **Cancel** (nothing is changed). Settings files and `mm6hd.dll` are always
backed up before they are changed. What the tool did is recorded in `werkzeug.log`.

By hand: open `mm6hd.ini` with a text editor.

| Setting | Meaning |
| --- | --- |
| `Enabled=1` | high resolution on (`0` = off, the game then runs as with the patch alone) |
| `Widescreen=1` | widescreen (`0` = 4:3 with black bars) |
| `Scale=0` | automatic render quality (`50` to `100` = fixed, `100` = sharpest picture) |
| `TargetMs=20` | time budget of the automatic mode in milliseconds per frame |

Keys of the GrayFace patch: F4 toggles window and full screen, F11 quick save, F2 doubles
the game speed.

## Finer textures (optional)

GrayFace offers "MM6 Upscaled Textures" and the required "MMExtension" on
[his site](https://grayface.github.io/mm/). Both work together with MM6HD but are not part
of this repository. Download both archives and extract them into one common folder named
`MM6HD-Textures` next to the game folder. Then open the tab **Texture pack** in the tool
and click **Switch on**. On the first start MMExtension tells you that it is
going to generate tables: confirm with OK.

## Tested with

- GOG version 2.1.0.42 (German edition) with GrayFace MM6 Patch 2.5.7
- Windows 11, screen 3840 × 2160: about 37 frames per second on an older CPU
- Wine 10 on Linux, 1024 × 768 up to 3840 × 2160, aspect ratios 4:3, 16:10, 16:9, 21:9

Both editions of the patch (English and "for localized versions") install the same
`MM6.exe`. Both editions were tested, each with the German game data. MM6HD should
therefore work with every language version of the game.

The tab **Set up** of the tool is new and has so far only been tested under Wine, not yet
on Windows. If it does not work there, the four manual steps lead to the same result.

On start MM6HD checks whether `MM6.exe` and `MM6patch.dll` match version 2.5.7. If
something does not match, high resolution stays off and the game runs as with the patch
alone. The reason is then written to `mm6hd.log` in the game folder. The log is written in
German; the tab **Log** of the tool shows an English summary. The lines that matter:

| Line in `mm6hd.log` | Meaning |
| --- | --- |
| `MM6patch.dll passt nicht zu Version 2.5.7, hochaufgeloestes 3D-Bild bleibt aus` | the installed GrayFace patch is not version 2.5.7, high resolution stays off |
| `MM6.exe hat an ... unerwarteten Code, hochaufgeloestes 3D-Bild bleibt aus` | `MM6.exe` is not the one installed by patch 2.5.7, high resolution stays off |
| `bild: im Mittel ... (N Bilder je Sekunde)` | N frames per second on average |
| `FEHLER` | error |

## Good to know

- The game renders its 3D world on a single CPU core. The higher the resolution, the more
  time it needs. The automatic mode lowers the render quality only as far as needed to stay
  smooth.
- Interface panels, menus and the inventory stay 640 × 480 and are scaled up.
- At 5:4 (1280 × 1024) the patch stretches the picture slightly.
- MM6HD stores the game's settings (volume, keys) in its own branch of the Windows registry
  (`MM6HD`), so another installation is not affected.
- Little tested so far: fog, water, flying and very long sessions.

## Removal

Delete from the game folder: `ExeMods\mm6hd.dll`, `mm6hd.ini`, `mm6hd.log`, `MM6HD-Tool.exe`,
`werkzeug.log`, `MM6HD-Selftest.bat`, `checksums-mm6hd.sha256` and the folders `selftest`,
`shots` and `Sicherung`. Or simply delete the copy of the game folder.

## Source code

The folder [`src`](src) contains the complete source code of the add-on (`src/mm6hd`) and
of the tool (`src/werkzeug`). Both are written in C and built on Linux with GCC for
MinGW-w64, see [src/README.md](src/README.md). Comments and messages are in German.

## What MM6HD does and what it does not do

- It only changes how your own copy of the game draws its picture on your own PC. The
  game is a single-player game; its rules and its content stay as they are.
- It contains no files of the game, of the GrayFace patch or of anyone else. You need your
  own, legally acquired copy of the game.
- It does not remove or bypass any copy protection and does not unlock anything.
- It works on a copy of your game folder. Your original installation is only read and
  never changed.
- The programs do not connect to the internet and collect no data. The tool only opens
  the GrayFace website in your browser when you click the button for it.

## Disclaimer: use at your own risk

MM6HD is provided "as is", **without warranty of any kind**, express or implied. You use
it at your own risk. As far as the law permits, the authors accept no liability for
damage, loss of data or other consequences of using it. Keep a backup of your saved
games. The binding wording is in sections 11 and 12 of the [LICENSE](LICENSE).

MM6HD is an unofficial, private fan project. It is not affiliated with, endorsed by or
supported by Ubisoft, New World Computing, GOG or GrayFace. "Might and Magic" is a
trademark of Ubisoft; the name is used here only to say which game this add-on is for.
If you hold rights in the game and object to something in this repository, please open
an issue here.

## License and thanks

MM6HD and the tool are free software under the GNU General Public License, version 2 or
later. See [NOTICE.md](NOTICE.md) for details and [LICENSE](LICENSE) for the full text.
The GrayFace patch, which MM6HD plugs into, is under the same license.

Many thanks to Sergey Rozhenko (GrayFace): without his patch MM6HD would not exist.

---

<a name="deutsch"></a>

# MM6HD – Might and Magic VI in hoher Auflösung

> **English:** the English guide is at the [top of this page](#english).

**PDF:** Diese Anleitung gibt es auch als PDF zum Herunterladen und Ausdrucken:
[Handbuch (Deutsch)](docs/MM6HD-Handbuch-de.pdf),
[User guide (English)](docs/MM6HD-User-Guide-en.pdf)

MM6HD ist eine kostenlose, inoffizielle Erweiterung für *Might and Magic VI: The Mandate of
Heaven*. Das Spiel berechnet seine 3D-Welt von Haus aus nur mit 640 × 480 Bildpunkten und
vergrößert dieses Bild. Mit MM6HD wird die 3D-Welt in der Auflösung des Bildschirms
berechnet, von 1024 × 768 bis 3840 × 2160. Auf breiten Bildschirmen zeigt sie links und
rechts mehr von der Welt, ohne etwas zu verzerren. Die Bedienfelder bleiben, wie sie sind.

Diese Ablage enthält **kein Spiel** und keine fremden Dateien. Man braucht eine eigene,
gekaufte Kopie des Spiels. MM6HD wertet diese Kopie auf.

**Nutzung ohne Gewähr und auf eigene Verantwortung.** Siehe den Abschnitt
[Nutzung ohne Gewähr](#nutzung-ohne-gewähr) weiter unten.

MM6HD wurde von [FrankG65](https://github.com/FrankG65) mit Hilfe des KI-Assistenten Claude
(Anthropic) umgesetzt.

## Was man braucht

1. Might and Magic VI, eine eigene, gekaufte Kopie (zum Beispiel von GOG).
2. Den [GrayFace MM6 Patch](https://grayface.github.io/mm/) in genau der Version 2.5.7. Er
   ist kostenlos. Für nicht englische Spielfassungen gibt es dort die Fassung "for
   localized versions".
3. Windows 10 oder 11.

## Einbau

### Der einfache Weg: das Werkzeug

Im Ordner `copy-into-game-folder` (deutsch: in den Spielordner kopieren) liegt ein kleines
Programm, das Werkzeug `MM6HD-Tool.exe`. Es spricht Deutsch und Englisch: Auf einem deutschen
Windows startet es deutsch, sonst englisch, und der Knopf unten schaltet die Sprache um.

1. Den GrayFace MM6 Patch 2.5.7 von <https://grayface.github.io/mm/> herunterladen. Nur
   herunterladen, nicht ausführen.
2. `MM6HD-Tool.exe` aus dem Ordner `copy-into-game-folder` starten. Es zeigt den Reiter
   **Einrichten**.
3. Drei Angaben machen und auf **Jetzt einrichten** klicken:
   - **Vorhandenes Spiel**: der Ordner, in dem `MM6.exe` liegt
   - **Neuer Spielordner**: Vorschlag `C:\Spiele\MM6-HD`
   - **Patch-Datei**: die heruntergeladene Datei des Patches

![Der Reiter „Einrichten“ des Werkzeugs](docs/tool-setup-de.png)

Das Werkzeug kopiert das Spiel, installiert den Patch in die Kopie und legt MM6HD dazu. Das
vorhandene Spiel wird dabei nur gelesen und nicht verändert. Ist der Patch 2.5.7 im
vorhandenen Spiel schon installiert, wird keine Patch-Datei gebraucht. Danach startet das
Spiel über die Verknüpfung auf dem Desktop oder mit `MM6.exe` im neuen Ordner.

Weder das Werkzeug noch der Patch sind signiert. Fragt Windows deshalb nach, mit Ja
antworten.

### Von Hand in vier Schritten

1. Den Spielordner kopieren, zum Beispiel nach `C:\Spiele\MM6-HD`. So bleibt die eigene
   Installation unberührt. Bitte nicht unter `C:\Programme` ablegen, dort darf das Spiel
   seine Spielstände nicht ohne Weiteres speichern.
2. Den GrayFace MM6 Patch 2.5.7 in diese Kopie installieren.
3. Den **Inhalt** des Ordners `copy-into-game-folder` in die Kopie kopieren. Danach
   liegt dort unter anderem `ExeMods\mm6hd.dll`.
4. `MM6.exe` starten. Das Spiel läuft im Vollbild in der Auflösung des Bildschirms.

### Kurz prüfen

Im Spielordner `MM6HD-Selftest.bat` doppelklicken oder im Werkzeug auf **Selbsttest
starten** klicken. Das Spiel klickt sich selbst bis in die Spielwelt, macht Bildschirmfotos
(Unterordner `shots`) und beendet sich nach etwa einer Minute. Maus und Tastatur solange
nicht benutzen.

## Einstellen

Am einfachsten mit dem Werkzeug `MM6HD-Tool.exe` im Spielordner:

| Reiter | Was er tut |
| --- | --- |
| Einrichten | aus dem vorhandenen Spiel eine Kopie mit hoher Auflösung machen |
| Übersicht | Zustand, Spiel starten, Selbsttest, Verknüpfung, Dateien prüfen |
| Kopieren | den ganzen Spielordner an einen anderen Ort kopieren |
| Texturpaket | feinere Texturen ein- und ausschalten (siehe unten) |
| Einstellungen | hohe Auflösung, Breitbild, Renderqualität |
| Protokoll | `mm6hd.log` ansehen, mit einer Zusammenfassung des letzten Spielstarts |
| Erweiterung | `mm6hd.dll` gegen eine andere Fassung tauschen |

Das Werkzeug schreibt nur in den Spielordner. Bevor es eine vorhandene Datei durch eine
andere ersetzt, fragt es nach und bietet drei Antworten an: **Sichern und ersetzen** (die
bisherige Datei kommt vorher in den Unterordner `Sicherung`), **Ohne Sicherung ersetzen**
oder **Abbrechen** (nichts wird verändert). Einstellungsdateien und `mm6hd.dll` werden vor
jeder Änderung von selbst gesichert. Was das Werkzeug getan hat, steht in `werkzeug.log`.

Von Hand: die Datei `mm6hd.ini` mit dem Editor öffnen.

| Einstellung | Bedeutung |
| --- | --- |
| `Enabled=1` | hohe Auflösung ein (`0` = aus, das Spiel läuft dann wie mit dem Patch allein) |
| `Widescreen=1` | Breitbild (`0` = 4:3 mit schwarzen Rändern) |
| `Scale=0` | Renderqualität automatisch (`50` bis `100` = fest, `100` = schärfstes Bild) |
| `TargetMs=20` | Zeitrahmen der Automatik in Millisekunden je Bild |

Tasten des GrayFace-Patches: F4 wechselt zwischen Fenster und Vollbild, F11 speichert
schnell, F2 verdoppelt die Spielgeschwindigkeit.

## Feinere Texturen (freiwillig)

GrayFace bietet auf [seiner Seite](https://grayface.github.io/mm/) die "MM6 Upscaled
Textures" und die dafür nötige "MMExtension" an. Beides verträgt sich mit MM6HD, gehört
aber nicht zu dieser Ablage. Beide Archive herunterladen und in einen gemeinsamen Ordner
namens `MM6HD-Textures` entpacken, der neben dem Spielordner liegt. Dann im Werkzeug den
Reiter **Texturpaket** öffnen und auf **Einschalten** klicken. Beim ersten Start danach
meldet MMExtension auf Englisch, dass es Tabellen anlegt: mit OK bestätigen.

## Womit geprüft

- GOG-Version 2.1.0.42 (deutsche Sprachfassung) mit GrayFace MM6 Patch 2.5.7
- Windows 11, Bildschirm 3840 × 2160: rund 37 Bilder pro Sekunde auf einem älteren Prozessor
- Wine 10 unter Linux, 1024 × 768 bis 3840 × 2160, Seitenverhältnisse 4:3, 16:10, 16:9, 21:9

Der Patch installiert in beiden Fassungen (englisch und "for localized versions") dieselbe
`MM6.exe`. Geprüft wurden beide Fassungen des Patches, jeweils mit den deutschen
Spieldaten. MM6HD sollte deshalb mit jeder Sprachfassung des Spiels laufen.

Der Reiter **Einrichten** des Werkzeugs ist neu und bisher nur unter Wine geprüft, noch
nicht unter Windows. Sollte er dort nicht klappen, führen die vier Schritte von Hand zum
selben Ergebnis.

MM6HD prüft beim Start, ob `MM6.exe` und `MM6patch.dll` zur Version 2.5.7 passen. Passt
etwas nicht, bleibt die hohe Auflösung aus und das Spiel läuft wie mit dem Patch allein.
Der Grund steht dann in `mm6hd.log` im Spielordner.

## Gut zu wissen

- Das Spiel rechnet seine 3D-Welt auf einem einzigen Prozessorkern. Je höher die Auflösung,
  desto mehr Rechenzeit. Die Automatik senkt die Renderqualität nur so weit, dass es
  flüssig bleibt.
- Die Bedienfelder, Menüs und das Inventar bleiben 640 × 480 und werden vergrößert.
- Bei 5:4 (1280 × 1024) streckt der Patch das Bild leicht.
- MM6HD legt die Einstellungen des Spiels (Lautstärke, Tasten) in einem eigenen Zweig der
  Windows-Registrierung ab (`MM6HD`), damit eine andere Installation nicht beeinflusst wird.
- Noch wenig erprobt: Nebel, Wasser, Fliegen und sehr langes Spielen.

## Entfernen

Im Spielordner löschen: `ExeMods\mm6hd.dll`, `mm6hd.ini`, `mm6hd.log`, `MM6HD-Tool.exe`,
`werkzeug.log`, `MM6HD-Selftest.bat`, `checksums-mm6hd.sha256` und die Ordner `selftest`,
`shots` und `Sicherung`. Oder einfach die Kopie des Spielordners
löschen.

## Quelltext

Im Ordner [`src`](src) liegt der vollständige Quelltext der Erweiterung (`src/mm6hd`) und
des Werkzeugs (`src/werkzeug`). Beide sind in C geschrieben und werden unter Linux mit GCC
für MinGW-w64 gebaut, siehe [src/README.md](src/README.md).

## Was MM6HD tut und was nicht

- Es ändert nur, wie die eigene Kopie des Spiels auf dem eigenen PC ihr Bild zeichnet. Das
  Spiel ist ein Spiel für eine Person; seine Regeln und Inhalte bleiben, wie sie sind.
- Es enthält keine Dateien des Spiels, des GrayFace-Patches oder anderer. Man braucht eine
  eigene, rechtmäßig erworbene Kopie des Spiels.
- Es entfernt oder umgeht keinen Kopierschutz und schaltet nichts frei.
- Es arbeitet mit einer Kopie des Spielordners. Die ursprüngliche Installation wird nur
  gelesen und nie verändert.
- Die Programme verbinden sich nicht mit dem Internet und sammeln keine Daten. Das Werkzeug
  öffnet nur dann die Seite von GrayFace im Browser, wenn man den Knopf dafür drückt.

## Nutzung ohne Gewähr

MM6HD wird so bereitgestellt, wie es ist, **ohne jede Gewährleistung**, weder ausdrücklich
noch stillschweigend. Die Nutzung geschieht auf eigene Verantwortung. Soweit das gesetzlich
zulässig ist, haften die Autoren nicht für Schäden, Datenverlust oder andere Folgen der
Nutzung. Bitte die Spielstände sichern. Maßgeblich ist der Wortlaut der Abschnitte 11 und
12 der [LICENSE](LICENSE).

MM6HD ist ein inoffizielles, privates Fanprojekt. Es steht in keiner Verbindung zu Ubisoft,
New World Computing, GOG oder GrayFace und wird von ihnen weder unterstützt noch empfohlen.
"Might and Magic" ist eine Marke von Ubisoft; der Name wird hier nur benutzt, um zu sagen,
für welches Spiel diese Erweiterung gedacht ist. Wer Rechte am Spiel hält und mit etwas in
dieser Ablage nicht einverstanden ist, eröffnet bitte hier ein Issue.

## Lizenz und Dank

MM6HD und das Werkzeug sind freie Software unter der GNU General Public License, Version 2
oder später. Einzelheiten stehen in [NOTICE.md](NOTICE.md), der vollständige Text in
[LICENSE](LICENSE). Der GrayFace-Patch, in den sich MM6HD einhängt, steht unter derselben Lizenz.

Großer Dank an Sergey Rozhenko (GrayFace): Ohne seinen Patch gäbe es MM6HD nicht.
