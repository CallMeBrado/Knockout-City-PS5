#!/usr/bin/env python3
"""Gets the app's logs from the PS5 into logs/, and the game's own log.

  python get-logs.py            download what is there now
  python get-logs.py --wait 25  wait up to 25 minutes for a new start, until its log stops growing, then download
  python get-logs.py --wait 25 --play 120   the same, but download 120 seconds into the new start
"""
import argparse, ftplib, io, os, re, sys, time
from pathlib import Path

ROOT = "/data/homebrew/PPSA94050/resources"
PLACES = [f"{ROOT}/logs", f"{ROOT}/prefixes/knockout-city/drive_c/users/prospero/AppData/Local/KnockoutCity"]
HERE = Path(__file__).resolve().parent
OUT = HERE / "logs"
# The PS5's address: PS5_HOST, or a file ps5-host.txt beside this one, which stays out of the repository.
HOST = os.environ.get("PS5_HOST") or ((HERE / "ps5-host.txt").read_text().strip() if (HERE / "ps5-host.txt").is_file() else sys.exit("Set PS5_HOST to your PS5's address."))
parser = argparse.ArgumentParser(); parser.add_argument("--wait", type=float, default=0)
parser.add_argument("--play", type=float, default=0)
args = parser.parse_args()


def connect():
    ftp = ftplib.FTP(); ftp.connect(HOST, 2121, timeout=20); ftp.login()
    return ftp


def listing(ftp, folder, depth=3):
    rows, found = [], {}
    try:
        ftp.retrlines("LIST " + folder, rows.append)
    except ftplib.error_perm:
        return found
    for row in rows:
        parts = row.split(None, 8)
        if len(parts) < 9 or parts[8] in (".", ".."):
            continue
        path = f"{folder}/{parts[8]}"
        if row.startswith("d"):
            found.update(listing(ftp, path, depth - 1) if depth else {})
        elif path.lower().endswith((".log", ".txt", ".dmp", ".json")):
            found[path] = int(parts[4])
    return found


def state():
    ftp = connect()
    found = {}
    for place in PLACES:
        found.update(listing(ftp, place))
    ftp.quit()
    return found


def next_session():
    """The number the app gives its next log: it changes at every start."""
    ftp = connect(); data = io.BytesIO(); ftp.retrbinary(f"RETR {ROOT}/logs/next.txt", data.write); ftp.quit()
    return data.getvalue().strip()


def next_session_or(default):
    try:
        return next_session()
    except (OSError, EOFError, ftplib.Error):
        return default


now = state()
if args.wait and args.play:
    before, end = next_session(), time.time() + args.wait * 60
    while next_session_or(before) == before:
        if time.time() > end:
            sys.exit("The app wasn't started in that time.")
        time.sleep(5)
    print("started", flush=True); time.sleep(args.play); now = state()
elif args.wait:
    before, end, quiet = now, time.time() + args.wait * 60, 0
    while time.time() < end and quiet < 4:
        time.sleep(8)
        try:
            new = state()
        except (OSError, EOFError, ftplib.Error):
            continue
        quiet = quiet + 1 if new == now and new != before else 0
        now = new
    if now == before:
        sys.exit("The app wasn't started in that time.")
ftp = connect()
for path, size in sorted(now.items()):
    target = OUT / path.replace(ROOT + "/", "").replace("prefixes/knockout-city/drive_c/users/prospero/AppData/Local/", "")
    if size > 60_000_000 or (target.is_file() and target.stat().st_size == size):
        continue
    target.parent.mkdir(parents=True, exist_ok=True)
    data = io.BytesIO(); ftp.retrbinary("RETR " + path, data.write)
    # The game logs its start options; a Pirate Radio key in them is a sign-in, so it never reaches this PC.
    data = io.BytesIO(re.sub(rb"(-username=)(?!Player1\b)[^\s\"]+", rb"\1(hidden)", data.getvalue()))
    target.write_bytes(data.getvalue()); print(f"{target}  {len(data.getvalue()) / 1024:.0f} KB")
ftp.quit()
print(f"{len(now)} log files on the console")
# Which one is the latest start (the numbers go round), and what the layer said in it.
def started(path):
    found = re.search(rb"time=(\d+)", path.read_bytes()[:400]); return int(found[1]) if found else 0
latest = max((OUT / "logs").glob("session-?.log"), key=started)
print(f"latest start: {latest}")
for text in re.findall(r"koc-layer:[^\r\n]*", latest.read_text(encoding="utf-8", errors="replace"))[-14:]:
    print("  " + text)
