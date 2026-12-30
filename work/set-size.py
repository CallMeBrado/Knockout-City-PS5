"""Sets the size the game draws at in its own settings file on the PS5, restarts it and prints how it runs.
   python -I set-size.py WIDTH HEIGHT [SECONDS]"""
import io, json, re, subprocess, sys, time
from ftplib import FTP
APP = r"D:\Knockout City PS5\app"
test = "--test" in sys.argv   # the test version of the app presses the buttons that lead into the hideout
n = [int(a) for a in sys.argv[1:] if a.isdigit()]; w, h, wait = n[0], n[1], n[2] if len(n) > 2 else 42
PRESSES = "".join(f"{t} pad a 1\n{t + 120} pad a 0\n" for t in (12000, 15000, 18000, 21000))
def tool(*a): return subprocess.run([sys.executable, "-I", *a], cwd=APP, capture_output=True, text=True).stdout
def find(ftp, folder, depth):
    rows = []; ftp.retrlines("LIST " + folder, rows.append)
    for r in rows:
        p = r.split(None, 8)
        if len(p) < 9 or p[8] in (".", ".."): continue
        path = folder + "/" + p[8]
        if p[8] == "window-layout.json": return path
        if r[0] == "d" and depth and (got := find(ftp, path, depth - 1)): return got
ftp = FTP(); ftp.connect("172.30.0.212", 2121, 15); ftp.login()
base = "/data/homebrew/PPSA94050/resources/prefixes/knockout-city/drive_c/users"
path = find(ftp, base, 6) or sys.exit("window-layout.json not found")
print(path); print(tool("ps5.py", "close").strip()); closed = time.time()
b = io.BytesIO(); ftp.retrbinary("RETR " + path, b.write); d = json.loads(b.getvalue())
for e in d["entries"]:
    for p in e["window_prefs"]["per_display_prefs"]:
        if p["display_key"].startswith("3840x2160"): p["fullscreen_exclusive_width"], p["fullscreen_exclusive_height"] = w, h
ftp.storbinary("STOR " + path, io.BytesIO(json.dumps(d, indent="\t").encode()))
if test:
    ftp.storbinary("STOR /data/homebrew/PPSA94050/resources/pw_script_input", io.BytesIO(PRESSES.encode()))
    with open(APP + r"\out\title-test\eboot.bin", "rb") as f: ftp.storbinary("STOR /data/homebrew/PPSA94050/eboot.bin", f)
else:              # the normal version, and no scripted presses left behind
    with open(APP + r"\out\PPSA94050\eboot.bin", "rb") as f: ftp.storbinary("STOR /data/homebrew/PPSA94050/eboot.bin", f)
    if any("pw_script_input" in x for x in ftp.nlst("/data/homebrew/PPSA94050/resources")): ftp.delete("/data/homebrew/PPSA94050/resources/pw_script_input")
ftp.quit()
time.sleep(max(0, 13 - (time.time() - closed))); print(tool("ps5.py", "open").strip()); time.sleep(wait)
print(tool("ps5.py", "status").strip()); out = tool("get-logs.py"); print(out[out.find("latest start"):])

import glob, os
log = open(max(glob.glob(APP + r"\logs\KnockoutCity\logs\*-log.txt"), key=os.path.basename), encoding="utf-8", errors="replace").read()
print("in the hideout:", "yes" if "hideout_balls/" in log else "NO, still on the title screen")
