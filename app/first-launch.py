#!/usr/bin/env python3
"""Makes the PS5 as if Knockout City had never been on it, then puts out/PPSA94050 there. It never starts the app.

  python first-launch.py            says what it would delete on the PS5
  python first-launch.py --go       deletes it, has ShadowMountPlus drop the app, installs the new one and waits until it is mounted
"""
import argparse, ftplib, json, os, subprocess, sys, time, urllib.error, urllib.request
from pathlib import Path

HOST, TITLE, HERE = os.environ.get("PS5_HOST", "172.30.0.212"), "PPSA94050", Path(__file__).resolve().parent
APP, SAVED, GAME = f"/data/homebrew/{TITLE}", f"/data/{TITLE}", "/mnt/ext1/KnockoutCity"
GAME_FILES = {"KnockoutCity.exe", "data-shared.zip", "data-gen2.zip", "vulkan-1.dll"}
parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument("--go", action="store_true")
args = parser.parse_args()


def mounter(route, **body):
    """ShadowMountPlus's own web interface: its answer, also when it says no."""
    request = urllib.request.Request(f"http://{HOST}:10101/api/v1/{route}", json.dumps(body).encode(), {"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(request, timeout=30) as r: return json.load(r)
    except urllib.error.HTTPError as e:
        return json.loads(e.read() or b"{}") | {"http": e.code}


def listing(folder):
    rows = []
    try: ftp.retrlines("LIST " + folder, rows.append)
    except ftplib.error_perm: return None
    found = [(r[0] == "d", int(p[4]), p[8]) for r in rows for p in [r.split(None, 8)] if len(p) == 9 and p[8] not in (".", "..")]
    return found


def tree(folder):
    """Every file and folder below, deepest first."""
    out = []
    for is_folder, size, name in listing(folder) or []:
        if is_folder: out += tree(f"{folder}/{name}")
        out.append((is_folder, size, f"{folder}/{name}"))
    return out


def remove(folder):
    assert folder in (APP, SAVED, GAME)
    for is_folder, _, path in tree(folder): (ftp.rmd if is_folder else ftp.delete)(path)
    if listing(folder) is not None: ftp.rmd(folder)
    assert not listing(folder), folder


def until(what, seconds, check):
    end = time.time() + seconds
    while not (got := check()):
        if time.time() > end: sys.exit(f"Stopped: {what} didn't happen in {seconds} seconds.")
        time.sleep(2)
    return got


ftp = ftplib.FTP(); ftp.connect(HOST, 2121, timeout=60); ftp.login()
state = subprocess.run([sys.executable, "-I", str(HERE / "ps5.py"), "status"], capture_output=True, text=True).stdout.strip()
print("The app is", state or "in an unknown state")
for folder in (GAME, APP, SAVED):
    files = [x for x in tree(folder) if not x[0]]
    print(f"{folder}: {len(files)} files, {sum(x[1] for x in files) / 1e9:.2f} GB")
strange = [p for f, _, p in tree(GAME) if not f and p.split("/")[-1].removesuffix(".part").removesuffix(".size") not in GAME_FILES]
if strange: sys.exit(f"Stopped: {GAME} holds something that isn't the game's: {strange[:5]}")
if not (HERE / "out" / TITLE / "sce_sys" / "param.json").is_file(): sys.exit("There is no built app in out.")
if not args.go: sys.exit(0)
if state != "not running": sys.exit("Stopped: close the game first (python ps5.py close).")

if listing(APP) is not None:
    print("unmount:", mounter("games/unmount", title_id=TITLE).get("error", "ok"))
    remove(APP)
print("app files deleted")
if mounter("games/info", title_id=TITLE).get("installed"):
    answer = mounter("games/uninstall", title_id=TITLE); print("uninstall:", answer.get("error", "ok"))
until("the uninstall", 90, lambda: not mounter("games/info", title_id=TITLE).get("installed"))
print("ShadowMountPlus no longer has the app")
remove(GAME); remove(SAVED)
print("game files and saved data deleted")
subprocess.run([sys.executable, "-I", str(HERE / "push.py"), str(HERE / "out" / TITLE), APP, "--overwrite"], check=True)
mounter("scan", reset_attempts=True)
info = until("the install", 150, lambda: (i := mounter("games/info", title_id=TITLE)).get("installed") and i)
print("installed:", {k: info.get(k) for k in ("title_name", "path", "installed", "managed", "mounted", "source_available")})
print("left there:", {f: len(listing(f) or []) for f in (GAME, SAVED)})
print("The app was not started.")
