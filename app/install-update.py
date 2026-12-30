#!/usr/bin/env python3
"""Puts out/PPSA94050 over the app that is on the PS5 already. The game's files, the sign-in, the saved games and Wine's
own state stay. It never starts the app.

  python install-update.py         says what it would do
  python install-update.py --go    does it
"""
import ftplib, hashlib, io, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
HERE = Path(__file__).resolve().parent; LOCAL, APP = HERE / "out" / "PPSA94050", "/data/homebrew/PPSA94050"
SYSTEM32, WINE = "resources/prefixes/knockout-city/drive_c/windows/system32", "win/wine/lib/wine/x86_64-windows"
go = "--go" in sys.argv
# The PS5's address: PS5_HOST, or a file ps5-host.txt beside this one, which stays out of the repository.
HOST = os.environ.get("PS5_HOST") or ((HERE / "ps5-host.txt").read_text().strip() if (HERE / "ps5-host.txt").is_file() else sys.exit("Set PS5_HOST to your PS5's address."))


def connect():
    ftp = ftplib.FTP(); ftp.connect(HOST, 2121, timeout=60); ftp.login(); ftp.voidcmd("TYPE I")
    return ftp


def listing(ftp, folder):
    rows = []; ftp.retrlines("LIST " + folder, rows.append)
    return [(r[0] == "d", int(p[4]), p[8]) for r in rows for p in [r.split(None, 8)] if len(p) == 9 and p[8] not in (".", "..")]


def tree(ftp, folder, base=""):
    out = {}
    for is_folder, size, name in listing(ftp, f"{folder}/{base}".rstrip("/")):
        if is_folder: out |= tree(ftp, folder, f"{base}{name}/")
        else: out[base + name] = size
    return out


def split(items, n): return [items[i::n] for i in range(n) if items[i::n]]


state = subprocess.run([sys.executable, "-I", str(HERE / "ps5.py"), "status"], capture_output=True, text=True).stdout.strip()
if state != "not running": sys.exit(f"Stopped: the app is {state or 'in an unknown state'}. Close it first.")
ftp = connect(); there = tree(ftp, APP)
here = {f.relative_to(LOCAL).as_posix(): f for f in LOCAL.rglob("*") if f.is_file()}
# Of the Windows folder only the programs: the rest is Wine's and the player's own state by now.
mine = [n for n in here if not n.startswith("resources/prefixes/") or n.startswith(SYSTEM32 + "/")]
release = {f.name.lower() for f in (HERE / "release" / "PPSA99995" / WINE).iterdir()}
old = [n for n in there if n.rsplit("/", 1)[0] in (SYSTEM32, WINE) and n not in here and n.rsplit("/", 1)[1].lower() in release]
differs = [n for n in mine if there.get(n) != here[n].stat().st_size]


def compare(names):                      # the same size: read it back
    mine_ftp, out = connect(), []
    for n in names:
        h = hashlib.sha256(); mine_ftp.retrbinary(f"RETR {APP}/{n}", h.update, 1 << 20)
        if h.digest() != hashlib.sha256(here[n].read_bytes()).digest(): out.append(n)
    mine_ftp.quit(); return out


with ThreadPoolExecutor(4) as pool:
    same = [n for n in mine if n not in differs]
    changed = differs + [n for part in pool.map(compare, split(same, 4)) for n in part]
print(f"on the PS5: {len(there)} files, {sum(there.values()) / 1e6:.0f} MB")
print(f"to send: {len(changed)}:", ", ".join(sorted(changed)[:40]))
print(f"to delete, Wine files the app no longer has: {len(old)}, {sum(there[n] for n in old) / 1e6:.0f} MB")
if not go: sys.exit(0)
for n in sorted(changed, key=lambda n: n == "eboot.bin"):
    at = f"{APP}/{n}"
    for k in range(4, len(at.split("/"))):
        try: ftp.mkd("/".join(at.split("/")[:k]))
        except ftplib.error_perm: pass
    with here[n].open("rb") as f: ftp.storbinary("STOR " + at, f, 1 << 20)
    if n.endswith((".prx", ".sprx", ".elf", ".bin")): ftp.sendcmd("SITE CHMOD 755 " + at)
for n in old: ftp.delete(f"{APP}/{n}")
wrong = compare(changed); after = tree(ftp, APP)
if wrong or any(n in after for n in old): sys.exit(f"Not right yet: {wrong[:5]}")
print(f"Done: {len(after)} files, {sum(after.values()) / 1e6:.0f} MB. Everything sent was read back and is the same. The app was not started.")
