#!/usr/bin/env python3
"""Closes, updates and opens the app on the PS5 through the user's control payload (port 9030).

  python ps5.py status | close | open
  python ps5.py update PATTERN [PATTERN ...]    close, send the files of out/PPSA94050 that match, open
"""
import os, socket, subprocess, sys, time
from pathlib import Path

TITLE, HERE = "PPSA94050", Path(__file__).resolve().parent
# The PS5's address: PS5_HOST, or a file ps5-host.txt beside this one, which stays out of the repository.
HOST = os.environ.get("PS5_HOST") or ((HERE / "ps5-host.txt").read_text().strip() if (HERE / "ps5-host.txt").is_file() else sys.exit("Set PS5_HOST to your PS5's address."))


def ask(command):
    with socket.create_connection((HOST, 9030), timeout=15) as s:
        s.sendall((command + "\n").encode()); return s.recv(256).decode().strip()


def running():
    return ask(f"appid {TITLE}").startswith("ok")


def close():
    if running():
        print("close:", ask(f"kill {TITLE}"))
        end = time.time() + 20
        while running():
            if time.time() > end: sys.exit("The game did not close.")
            time.sleep(0.5)
    else:
        print("not running")


def open_():
    for _ in range(4):                   # "device busy" (0x80940033) for a while after closing or copying
        answer = ask(f"launch {TITLE}"); print("open:", answer)
        if answer.startswith("ok"): return
        time.sleep(8)
    sys.exit("The game did not open.")


command = sys.argv[1] if len(sys.argv) > 1 else "status"
if command == "status": print("running" if running() else "not running")
elif command == "close": close()
elif command == "open": open_()
elif command == "update" and len(sys.argv) > 2:
    close(); closed = time.time()
    only = [x for pattern in sys.argv[2:] for x in ("--only", pattern)]
    subprocess.run([sys.executable, "-I", str(HERE / "push.py"), str(HERE / "out" / TITLE), f"/data/homebrew/{TITLE}", "--overwrite", *only], check=True)
    time.sleep(max(0, 13 - (time.time() - closed))); open_()
else: sys.exit(__doc__)
