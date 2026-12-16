#!/usr/bin/env python3
"""The car lists' strip pictures of the GT4 cars mod, made with the game itself.

    python3 tools/gt4_cars/car_icons.py <gt3r> <GT3 disc> <mods folder> [car label ...]

For each car of <mods folder>/gt4_cars (or only those named), the car viewer renders the car alone twice, on flat
magenta and on its clear colour (GT3R_VIEWER clean=1, key=1 / 0: docs/MODDING.md "Dealers and makers"), from the front
left as the disc cars' photos show them; the two renders give each pixel's cover and colour (glass included: a window
lets either backdrop through), and the car is set on the photos' flat grey, written as images/<label>_icon.png, the file
its car file's [dealer] icon names. The game runs windowless with a data folder of its own (the mod linked in), so
the player's settings are untouched. Plain Python: no imaging library.
"""

import os
import struct
import subprocess
import sys
import tempfile
import time
import zlib

MOD = "gt4_cars"
W, H = 256, 136          # the picture (about the disc photos' 1.88:1)
FILL = 0.82              # the car's share of the picture's width (or height, whichever binds)
GREY = (127, 127, 127)   # the disc photos' backdrop
VIEW = "yaw=3.5,pitch=0.12,zoom=0.85"


def read_png(path):
    """(width, height, rows of RGBA bytes) of an 8-bit RGB or RGBA PNG."""
    data = open(path, "rb").read()
    pos, idat, w, h, ctype = 8, b"", 0, 0, 0
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            if depth != 8 or ctype not in (2, 6):
                raise ValueError(f"{path}: want an 8-bit RGB or RGBA PNG")
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    bpp = 4 if ctype == 6 else 3
    raw, stride, rows, prev = zlib.decompress(idat), w * bpp, [], bytearray(w * bpp)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        if bpp == 3:
            line = bytearray(b for i in range(0, stride, 3) for b in (line[i], line[i + 1], line[i + 2], 255))
        rows.append(line)
    return w, h, rows


def write_png(path, w, h, rgb):
    raw = b"".join(b"\0" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))
    chunk = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def picture(shot_key, shot_clear, out):
    """The picture from the car on magenta (`shot_key`) and on the clear colour (`shot_clear`): where the two differ by
    as much as the backdrops do, the pixel is backdrop (cover 0); where they agree, car (cover 1); between, a window or
    an edge. The car's own colour is the clear render's with the backdrop's share taken out."""
    w, h, rows = read_png(shot_key)
    w2, h2, clear = read_png(shot_clear)
    if (w2, h2) != (w, h):
        raise ValueError("the two renders differ in size")
    sx = w / 1280.0  # (the FPS counter's corner, in the window's 1280 x 720 units)
    back = tuple(clear[h - 1][0:3])  # the clear colour (a corner: never the car)
    span = sum(abs(m - c) for m, c in zip((255, 0, 255), back))
    alpha, colour = [], []
    for y in range(h):
        arow, crow, rk, rc = [], bytearray(w * 3), rows[y], clear[y]
        for x in range(w):
            if x < 140 * sx and y < 40 * sx:
                arow.append(0.0)
                continue
            d = sum(abs(rk[x * 4 + c] - rc[x * 4 + c]) for c in range(3))
            a = min(1.0, max(0.0, 1.0 - d / span))
            arow.append(a)
            if a > 0.02:
                for c in range(3):
                    crow[x * 3 + c] = int(min(max((rc[x * 4 + c] - (1 - a) * back[c]) / a, 0), 255))
        alpha.append(arow)
        colour.append(crow)
    # the car's bounds, aerials left out: rows and columns with a few pixels of car (an aerial is a line or two wide)
    thin = max(3, int(6 * sx))
    ys = [y for y in range(h) if sum(a > 0.5 for a in alpha[y]) >= thin]
    xs = [x for x in range(w) if sum(alpha[y][x] > 0.5 for y in ys) >= thin]
    if not xs:
        raise ValueError(f"{shot}: no car in the render")
    x0, x1, y0, y1 = xs[0], xs[-1] + 1, ys[0], ys[-1] + 1
    scale = min(W * FILL / (x1 - x0), H * FILL / (y1 - y0))
    ox, oy = (W - (x1 - x0) * scale) / 2, (H - (y1 - y0) * scale) / 2 + H * 0.03  # (a touch low, as the photos sit)
    out_rgb = bytearray(GREY * (W * H))
    for Y in range(H):
        for X in range(W):
            # the source area under this pixel, averaged (a box filter: the render is larger than the picture)
            sx0, sx1 = x0 + (X - ox) / scale, x0 + (X + 1 - ox) / scale
            sy0, sy1 = y0 + (Y - oy) / scale, y0 + (Y + 1 - oy) / scale
            ix0, ix1, iy0, iy1 = max(int(sx0), 0), min(int(sx1) + 1, w), max(int(sy0), 0), min(int(sy1) + 1, h)
            if ix0 >= ix1 or iy0 >= iy1:
                continue
            acc, n = [0.0, 0.0, 0.0], 0
            for y in range(iy0, iy1):
                row, arow = colour[y], alpha[y]
                for x in range(ix0, ix1):
                    a = arow[x]
                    for c in range(3):  # the car's colour over the grey, by its cover
                        acc[c] += a * row[x * 3 + c] + (1 - a) * GREY[c]
                    n += 1
            i = (Y * W + X) * 3
            out_rgb[i:i + 3] = bytes(int(v / n + 0.5) for v in acc)
    write_png(out, W, H, out_rgb)


def render(gt3r, disc, data, label, shot, magenta):
    if os.path.exists(shot):
        os.remove(shot)
    env = dict(os.environ, GT3R_DATA_DIR=data, GT3R_VIEWER=f"find=mod:{label},clean=1,key={int(magenta)},{VIEW}",
               GT3R_VIEWER_PAINT="0")
    p = subprocess.Popen([gt3r, disc, "--screen", "cars", "--headless", "--shot", shot], env=env,
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(120):
        time.sleep(0.5)
        if os.path.exists(shot) and os.path.getsize(shot) > 0:
            time.sleep(1)  # (the file written whole)
            break
    p.kill()
    p.wait()
    if not os.path.exists(shot):
        raise RuntimeError(f"{label}: the viewer made no picture")


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    gt3r, disc, mods = sys.argv[1:4]
    root = os.path.join(mods, MOD)
    labels = sys.argv[4:] or sorted(f[:-4] for f in os.listdir(os.path.join(root, "cars")) if f.endswith(".ini"))
    os.makedirs(os.path.join(root, "images"), exist_ok=True)
    with tempfile.TemporaryDirectory() as data:
        os.makedirs(os.path.join(data, "mods"))
        os.symlink(os.path.abspath(root), os.path.join(data, "mods", MOD))
        for label in labels:
            on_key, on_clear = os.path.join(data, "key.png"), os.path.join(data, "clear.png")
            render(gt3r, disc, data, label, on_key, True)
            render(gt3r, disc, data, label, on_clear, False)
            picture(on_key, on_clear, os.path.join(root, "images", label + "_icon.png"))
            print(f"{label}: images/{label}_icon.png")


if __name__ == "__main__":
    main()
