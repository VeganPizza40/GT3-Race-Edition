#!/usr/bin/env python3
"""Draws GT3: Race Edition's application icon (original artwork, no game assets).

GT3 in the menu's heavy type (Barlow Condensed ExtraBold Italic, third_party/fonts) cut by the menu's red blade, dark above
it and red below. Writes packaging/icon.png (1024x1024), packaging/icon_256.png (the Linux window icon), packaging/icon.ico
(Windows) and the Android launcher icons. Needs Pillow:
python3 packaging/make_icon.py
"""
import os

from PIL import Image, ImageChops, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
FONT = os.path.join(ROOT, "third_party", "fonts", "barlow", "BarlowCondensed-ExtraBoldItalic.ttf")
S = 1024   # the icon's size; every coordinate below is in this space
SS = 4     # drawn this many times larger, then reduced (smooth edges)
BIG = S * SS

INK = (243, 233, 204, 255)
PALE = (255, 225, 210, 255)
RED = (220, 58, 18, 255)
DARK = (23, 18, 20, 255)
RAMP = ((0.0, (255, 106, 58)), (0.55, (220, 58, 18)), (1.0, (143, 34, 6)))


def poly(points):
    m = Image.new("L", (BIG, BIG), 0)
    ImageDraw.Draw(m).polygon([(x * SS, y * SS) for x, y in points], fill=255)
    return m


def ramp(top, bottom):
    img = Image.new("RGBA", (1, BIG))
    for y in range(BIG):
        t = min(max((y / SS - top) / (bottom - top), 0), 1)
        for (t0, a), (t1, b) in zip(RAMP, RAMP[1:]):
            if t <= t1:
                k = (t - t0) / (t1 - t0)
                img.putpixel((0, y), tuple(round(a[i] + (b[i] - a[i]) * k) for i in range(3)) + (255,))
                break
    return img.resize((BIG, BIG))


def letter(dx, dy):
    m = Image.new("L", (BIG, BIG), 0)
    font = ImageFont.truetype(FONT, 540 * SS)
    x = (478 + dx) * SS - (font.getlength("GT3") - 18 * SS) / 2  # (each letter 6 units closer)
    for c in "GT3":
        ImageDraw.Draw(m).text((x, (706 + dy) * SS), c, font=font, fill=255, anchor="ls")
        x += font.getlength(c) - 6 * SS
    return m


def draw():
    art = Image.new("RGBA", (BIG, BIG), DARK)
    art.paste(ramp(489, 1060), (0, 0), poly([(-20, 770), (1060, 489), (1060, 1060), (-20, 1060)]))
    # The word's halves, moved apart along the cut.
    line = lambda dx, dy: [(-200 + dx, 768 + dy), (1300 + dx, 378 + dy)]
    a, b = line(20, -18)
    art.paste(INK, (0, 0), ImageChops.multiply(letter(20, -18), poly([(-300, -300), (1400, -300), b, a])))
    a, b = line(-8, 18)
    art.paste(INK, (0, 0), ImageChops.multiply(letter(-8, 18), poly([a, b, (1400, 1400), (-300, 1400)])))
    art.paste(PALE, (0, 0), poly([(-20, 722), (1060, 424), (1060, 472), (-20, 748)]))
    art.paste(RED, (0, 0), poly([(-20, 734), (1060, 448), (1060, 476), (-20, 752)]))
    mask = Image.new("L", (BIG, BIG), 0)
    ImageDraw.Draw(mask).rounded_rectangle((40 * SS, 40 * SS, 984 * SS, 984 * SS), radius=212 * SS, fill=255)
    img = Image.new("RGBA", (BIG, BIG), (0, 0, 0, 0))
    img.paste(art, (0, 0), mask)
    return img.resize((S, S), Image.LANCZOS)


def main():
    icon = draw()
    icon.save(os.path.join(HERE, "icon.png"))
    icon.resize((256, 256), Image.LANCZOS).save(os.path.join(HERE, "icon_256.png"))  # Linux window icon
    icon.save(os.path.join(HERE, "icon.ico"), sizes=[(16, 16), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    res = os.path.join(ROOT, "android", "app", "src", "main", "res")
    for name, px in {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}.items():
        out = os.path.join(res, "mipmap-" + name)
        os.makedirs(out, exist_ok=True)
        icon.resize((px, px), Image.LANCZOS).save(os.path.join(out, "ic_launcher.png"))
    print("icons written")


if __name__ == "__main__":
    main()
