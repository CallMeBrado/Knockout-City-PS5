#!/usr/bin/env python3
"""Makes the app's pictures from title/art: the home screen's icon, the picture the PS5 fades in while the app starts
(pic0.dds and pic1.dds: 3840x2160, BC7), and the one that fades in while the game loads (splash.qoi: 1920x1080).

  python title/make-art.py OUT_FOLDER          (needs Pillow, numpy and etcpak)
"""
import struct, sys
from pathlib import Path

import etcpak
import numpy as np
from PIL import Image

ART, OUT = Path(__file__).resolve().parent / "art", Path(sys.argv[1])


def fit(image, w, h):
    """Scaled to cover w x h, centred, cropped."""
    scale = max(w / image.width, h / image.height)
    big = image.resize((round(image.width * scale), round(image.height * scale)), Image.LANCZOS)
    x, y = (big.width - w) // 2, (big.height - h) // 2
    return big.crop((x, y, x + w, y + h))


def dds(image):
    """One BC7 picture without smaller copies, as the PS5's home screen reads it."""
    w, h = image.size
    head = struct.pack("<4sIIIIIII", b"DDS ", 124, 0xA1007, h, w, w // 4 * (h // 4) * 16, 1, 1) + bytes(44)
    head += struct.pack("<II4sIIIII", 32, 4, b"DX10", 0, 0, 0, 0, 0) + struct.pack("<IIIII", 0x1000, 0, 0, 0, 0)
    head += struct.pack("<IIIII", 98, 3, 0, 1, 1)
    assert len(head) == 148
    return head + etcpak.compress_bc7(image.convert("RGBA").tobytes(), w, h)


def qoi(image):
    """https://qoiformat.org"""
    w, h = image.size
    pixels = np.asarray(image.convert("RGB")).reshape(-1, 3).tolist()
    out, seen, before, run = bytearray(struct.pack(">4sIIBB", b"qoif", w, h, 3, 0)), [None] * 64, [0, 0, 0], 0
    for c in pixels:
        if c == before:
            run += 1
            if run == 62: out.append(0xC0 | 61); run = 0
            continue
        if run: out.append(0xC0 | run - 1); run = 0
        r, g, b = c
        at = (r * 3 + g * 5 + b * 7 + 255 * 11) % 64
        if seen[at] == c: out.append(at)
        else:
            seen[at] = c
            dr, dg, db = ((r - before[0] + 128) & 255) - 128, ((g - before[1] + 128) & 255) - 128, ((b - before[2] + 128) & 255) - 128
            if -2 <= dr <= 1 and -2 <= dg <= 1 and -2 <= db <= 1: out.append(0x40 | dr + 2 << 4 | dg + 2 << 2 | db + 2)
            elif -32 <= dg <= 31 and -8 <= dr - dg <= 7 and -8 <= db - dg <= 7: out += bytes((0x80 | dg + 32, dr - dg + 8 << 4 | db - dg + 8))
            else: out += bytes((0xFE, r, g, b))
        before = c
    if run: out.append(0xC0 | run - 1)
    return bytes(out) + bytes(7) + b"\x01"


OUT.mkdir(parents=True, exist_ok=True)
Image.open(ART / "icon.png").convert("RGB").resize((512, 512), Image.LANCZOS).save(OUT / "icon0.png", optimize=True)
picture = Image.open(ART / "splash.jpg").convert("RGB")
(OUT / "pic0.dds").write_bytes(dds(fit(picture, 3840, 2160)))
(OUT / "splash.qoi").write_bytes(qoi(fit(picture, 1920, 1080)))
# Read back what was written: a picture that can't be read would only show on the TV.
for name, size in (("icon0.png", (512, 512)), ("pic0.dds", (3840, 2160)), ("splash.qoi", (1920, 1080))):
    back = np.asarray(Image.open(OUT / name).convert("RGB")).astype(int)
    want = np.asarray(fit(Image.open(ART / ("icon.png" if name == "icon0.png" else "splash.jpg")).convert("RGB"), *size)).astype(int)
    off = np.abs(back - want).mean()
    assert back.shape[:2][::-1] == size and off < (0.01 if name != "pic0.dds" else 3), (name, back.shape, off)
print("art:", ", ".join(f"{p.name} {p.stat().st_size / 1e6:.1f} MB" for p in sorted(OUT.iterdir())))
