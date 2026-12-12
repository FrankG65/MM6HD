#!/usr/bin/env python3
"""Zeichnet das Programmsymbol von MM6-HD-Werkzeug (werkzeug.ico) in mehreren Groessen.

Aufruf:  python3 symbol.py werkzeug.ico
Motiv: dunkelblaues, abgerundetes Quadrat mit goldenem Rand und den Buchstaben HD, darunter ein Schieberegler.
"""
import sys
from PIL import Image, ImageDraw, ImageFont

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
GOLD = (236, 190, 92, 255)
BLAU_OBEN = (38, 58, 110)
BLAU_UNTEN = (16, 24, 52)


def zeichne(groesse: int) -> Image.Image:
    f = 4  # vierfach groesser zeichnen und verkleinern, das glaettet die Kanten
    n = groesse * f
    verlauf = Image.new("RGBA", (n, n))
    d = ImageDraw.Draw(verlauf)
    for y in range(n):
        t = y / (n - 1)
        farbe = tuple(int(a + (b - a) * t) for a, b in zip(BLAU_OBEN, BLAU_UNTEN)) + (255,)
        d.line([(0, y), (n, y)], fill=farbe)
    maske = Image.new("L", (n, n), 0)
    ImageDraw.Draw(maske).rounded_rectangle([0, 0, n - 1, n - 1], radius=n // 5, fill=255)
    bild = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    bild.paste(verlauf, (0, 0), maske)
    d = ImageDraw.Draw(bild)
    rand = max(f, n // 18)
    d.rounded_rectangle([rand // 2, rand // 2, n - 1 - rand // 2, n - 1 - rand // 2], radius=n // 5, outline=GOLD, width=rand)
    schrift = ImageFont.truetype(FONT, int(n * (0.46 if groesse >= 32 else 0.52)))
    kasten = d.textbbox((0, 0), "HD", font=schrift)
    breite, hoehe = kasten[2] - kasten[0], kasten[3] - kasten[1]
    oben = n * (0.20 if groesse >= 32 else 0.24)
    d.text(((n - breite) / 2 - kasten[0], oben - kasten[1]), "HD", font=schrift, fill=GOLD)
    if groesse >= 32:  # Schieberegler als Zeichen fuer "Einstellungen"
        y = int(n * 0.76)
        dicke = max(f, n // 28)
        d.line([(n * 0.22, y), (n * 0.78, y)], fill=(200, 210, 235, 255), width=dicke)
        r = n * 0.07
        x = n * 0.60
        d.ellipse([x - r, y - r, x + r, y + r], fill=GOLD)
    return bild.resize((groesse, groesse), Image.LANCZOS)


def main() -> None:
    ziel = sys.argv[1] if len(sys.argv) > 1 else "werkzeug.ico"
    groessen = [16, 20, 24, 32, 40, 48, 64, 256]
    bilder = [zeichne(g) for g in groessen]
    bilder[-1].save(ziel, format="ICO", sizes=[(g, g) for g in groessen], append_images=bilder[:-1])
    print("geschrieben:", ziel)


if __name__ == "__main__":
    main()
