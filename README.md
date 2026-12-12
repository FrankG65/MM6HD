# MM6HD – Might and Magic VI in high resolution

**Deutsch:** siehe [LIESMICH.md](LIESMICH.md)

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
