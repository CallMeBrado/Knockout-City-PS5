#!/usr/bin/env python3
"""Puts the app together in out/PPSA94050: prospero-win's release, our own title (build-title.sh), and a Windows
folder and profile for Knockout City. No game files go in.

  python build-app.py [--title FOLDER_IN_OUT]
"""
import argparse, re, shutil, struct, subprocess, sys
from pathlib import Path

A = Path(__file__).resolve().parent
TITLE, GAME = "PPSA94050", "knockout-city"
RELEASE, OUT = A / "release" / "PPSA99995", A / "out" / TITLE
SDT = A / "reference-sdt" / "prefix"     # Sonic Dream Team for PS5 (LGPL-2.1): its clean registry and file layout
DXVK = A / "downloads" / "dxvk" / "dxvk-2.6.2" / "x64"
PE = RELEASE / "win" / "wine" / "lib" / "wine" / "x86_64-windows"
parser = argparse.ArgumentParser()
parser.add_argument("--title", default="title")
args = parser.parse_args()

shutil.rmtree(OUT, ignore_errors=True)
# The game is 64-bit and draws with Vulkan: no 32-bit Wine and no OpenGL driver.
shutil.copytree(RELEASE, OUT, ignore=lambda d, names: [n for n in names if n in ("i386-windows", "mesa-zink")])
title = A / "out" / args.title
for name in ("eboot.bin", "lapy.elf", "sce_sys/param.json"):
    shutil.copy(title / name, OUT / name)
# The icon, and the picture the PS5 fades in while the app starts.
art = A / "out" / "art"
subprocess.run([sys.executable, str(A / "title" / "make-art.py"), str(art)], check=True)
shutil.copy(art / "icon0.png", OUT / "sce_sys" / "icon0.png")
for name in ("pic0.dds", "pic1.dds"):
    shutil.copy(art / "pic0.dds", OUT / "sce_sys" / name)
(OUT / "mesa-zink-manifest.json").unlink()
shutil.copytree(A / "reference-sdt" / "LICENSES" / "dxvk", OUT / "LICENSES" / "dxvk")
THIRD = A / "signin" / "third_party"     # what the app's own start screen and menu are built with
for name, text in (("DejaVu.txt", "DejaVu-LICENSE.txt"), ("zlib.txt", "zlib/LICENSE"), ("zstd.txt", "zstd/LICENSE"), ("LZMA-SDK.txt", "lzma/README.txt")):
    shutil.copy(THIRD / text, OUT / "LICENSES" / name)
shutil.copy(A.parent / "TELEMETRY.md", OUT / "TELEMETRY.md")
with open(OUT / "THIRD_PARTY.md", "a", encoding="utf-8", newline="\n") as notes:
    notes.write((A / "title" / "THIRD_PARTY-knockout-city.md").read_text(encoding="utf-8"))

resources = OUT / "resources"
prefix = resources / "prefixes" / GAME
shutil.copytree(SDT / "template", prefix)
# Git on Windows may have given the template's text files Windows line endings. Wine on the console reads the
# drive links (c: and z:) literally, so with those it finds no Z: drive and can't open the game.
for f in prefix.rglob("*"):
    if f.is_file() and f.name in (".pw-symlinks", ".update-timestamp", "winevulkan.json", "win.ini", "system.ini"):
        f.write_bytes(f.read_bytes().replace(b"\r\n", b"\n"))
assert (prefix / "dosdevices" / ".pw-symlinks").read_bytes() == b"c:\t../drive_c\nz:\t/\n"
windows = prefix / "drive_c" / "windows"
system32 = windows / "system32"
placed = set()
for line in (SDT / "manifest.tsv").read_text(encoding="utf-8").splitlines():
    rel, source, _ = line.split("\t")
    if source.startswith("wine:usr/"):
        origin = RELEASE / "win" / "wine" / source[len("wine:usr/"):]
    elif source.startswith("dxvk:"):
        origin = DXVK / source.split("/")[-1]
    else:
        continue                         # that game's own two DLLs, and files already in the template
    if not origin.is_file():
        assert origin.name == "winex11.drv", f"missing {origin}"     # PC only
        continue
    target = prefix / "drive_c" / rel
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy(origin, target)
    placed.add(target.name.lower())
# Wine's programs and old helper libraries that this game never asks for: it is 64-bit, draws with Vulkan, and has no
# use for a browser, a debugger, installers, video players or the DirectX extras of other games. Left out of both places.
UNUSED = re.compile(r"(?i)^(xactengine\d.*|xaudio2_[0-6]|x3daudio1_.*|xapofx1_.*|d3dx9_\d+|d3dx10.*|d3dx11.*|d3dcompiler_(3\d|4[0-2])|"
                    r"winedbg|winecfg|winefile|winemine|winhlp32|wordpad|taskmgr|iexplore|ieframe|mshtml|jscript|vbscript|msxml\d.*|"
                    r"quartz|wmp|wmplayer|wmphoto|msi|msiexec|msihnd|dplayx|dpnet|dpnhpast|dpnhupnp|hhctrl|"
                    r"msvcp(60|70|71|80|90|100|110|120)|msvcr(70|71|80|90|100|110|120))\.(dll|exe|ocx|acm|ax|drv)$")
def imports(p):                          # the libraries a program names in its import and delayed import tables
    b = p.read_bytes()
    if b[:2] != b"MZ": return set()
    pe = struct.unpack_from("<I", b, 60)[0]
    n, o = struct.unpack_from("<H", b, pe + 6)[0], struct.unpack_from("<H", b, pe + 20)[0]
    secs = [struct.unpack_from("<8sIIII", b, pe + 24 + o + 40 * i) for i in range(n)]
    at = lambda r: next(r - s[2] + s[4] for s in secs if s[2] <= r < s[2] + max(s[1], s[3]))
    names = set()
    for directory, step, name in ((1, 20, 12), (13, 32, 4)):
        entry = struct.unpack_from("<I", b, pe + 24 + 112 + 8 * directory)[0]
        if not entry: continue
        entry = at(entry)
        while (r := struct.unpack_from("<I", b, entry + name)[0]):
            names.add(b[at(r):b.index(b"\0", at(r))].decode("latin-1").lower()); entry += step
    return names
extra = 0
for f in PE.iterdir():                   # and the rest of Wine's own programs: which ones this game uses isn't known yet
    if f.suffix in (".dll", ".exe", ".drv", ".ocx", ".cpl", ".acm", ".ax", ".sys") and f.name.lower() not in placed:
        folder = system32 / "drivers" if f.suffix == ".sys" else system32
        folder.mkdir(exist_ok=True)
        shutil.copy(f, folder / f.name)
        extra += 1
# The app's own layer between the game and the graphics driver: shorter delay and the frame counter (build-layer.sh).
for folder in (system32, OUT / "win" / "wine" / "lib" / "wine" / "x86_64-windows"):
    for name in ("vulkan-1.dll", "xinput1_4.dll"):     # the second for the PlayStation icons
        assert (folder / name).is_file(), folder
        shutil.copy(A / "out" / "layer" / name, folder / name)
for name in ("explorer.exe",):
    if not (windows / name).is_file():
        shutil.copy(PE / name, windows / name)

dropped = [f for folder in (system32, OUT / "win" / "wine" / "lib" / "wine" / "x86_64-windows") for f in folder.iterdir() if UNUSED.match(f.name)]
gone = {f.name.lower() for f in dropped}
while True:                              # nothing that stays may need one that goes: what does, stays (and what that needs)
    asked = set().union(*(imports(f) for f in PE.iterdir() if f.is_file() and f.name.lower() not in gone)) & gone
    if not asked: break
    gone -= asked
saved = 0
for f in dropped:
    if f.name.lower() in gone: saved += f.stat().st_size; f.unlink()
print(f"left out {len(gone)} unused Windows files: {saved / 1e6:.0f} MB")

for reg in prefix.glob("*.reg"):
    text = reg.read_bytes().decode("utf-8")
    text = text.replace("PPSA99977", TITLE).replace("C:\\\\users\\\\root", "C:\\\\users\\\\prospero")
    if reg.name == "user.reg":           # that game's crash fix isn't used here
        text, n = re.subn(r'"version"="native,builtin"\n', "", text)
        text, m = re.subn(r"(?ms)^\[Software\\\\HARDlight.*?(?=^\[|\Z)", "", text)
        assert n == 1 and m >= 1
    assert "sonic" not in text.lower(), reg
    reg.write_bytes(text.encode("utf-8"))
for folder in ("AppData/Local/Temp", "AppData/LocalLow", "AppData/Roaming", "Desktop", "Documents", "Saved Games"):
    (prefix / "drive_c" / "users" / "prospero" / folder).mkdir(parents=True)
(prefix / "drive_c" / "ProgramData").mkdir()

shutil.copy(art / "splash.qoi", resources / "splash.qoi")
(resources / "profiles").mkdir()
line = "-username=Player1 -lang=en -log_level=info"      # no server: the start screen asks
profile = (A / "title" / f"{GAME}.profile").read_text(encoding="utf-8").replace("@ARGUMENTS@", line)
(resources / "profiles" / f"{GAME}.profile").write_text(profile, encoding="utf-8", newline="\n")
(resources / "profiles" / "profiles.lst").write_text(f"{GAME}.profile\n", newline="\n")
# Wine tells the game every screen is 60 Hz (patch 0400: mode.dmDisplayFrequency = 60). Say 120, so its settings show
# and offer it. The instruction is "mov dword [rbp-0x88], 60", after the same structure's width, height and flags.
wine = OUT / "win" / "wine" / "lib" / "wine" / "x86_64-unix" / "win32u.prx"
data = wine.read_bytes()
was = bytes.fromhex("c78578ffffff3c000000")
assert data.count(was) == 1
wine.write_bytes(data.replace(was, was[:6] + (120).to_bytes(4, "little")))
# The graphics driver asks the TV for 120 Hz when both of these bits are set, and stays at 60 if it says no.
# It reads them from /app0/sce_sys/param.json, which is gone once the title has left its sandbox (it runs elevated),
# so this copy of the driver reads a file under /data instead. A driver from source needs only PS5_VIDEOOUT_PARAM_JSON.
driver = OUT / "win" / "wine" / "lib" / "wine" / "x86_64-unix" / "libvulkan.prx"
was, now = b"/app0/sce_sys/param.json\0", b"/data/PPSA94050/hz.json\0"     # the app makes that file (signin/koc_ps5.c)
data = driver.read_bytes()
assert data.count(was) == 1 and len(now) <= len(was)
driver.write_bytes(data.replace(was, now.ljust(len(was), b"\0")))
param = OUT / "sce_sys" / "param.json"
text = param.read_text(encoding="utf-8")
text, n = re.subn(r'("attribute3":\s*)\d+', lambda m: m[1] + str(0x80040), text)
assert n == 1
param.write_text(text, encoding="utf-8", newline="\n")
size = sum(f.stat().st_size for f in OUT.rglob("*") if f.is_file())
print(f"{OUT}: {size / 1e6:.0f} MB, {len(placed)} listed and {extra} more Wine files")
