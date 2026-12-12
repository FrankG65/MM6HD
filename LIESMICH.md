# MM6HD – Might and Magic VI in hoher Auflösung

> **English:** the English guide is in [README.md](README.md).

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
