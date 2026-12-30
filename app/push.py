#!/usr/bin/env python3
"""Copies a folder to the PS5 over FTP: skips files already there with the right size, resumes partial ones,
checks every size at the end, and marks programs executable (the console refuses them otherwise).

  python push.py LOCAL_FOLDER /remote/folder [--host ADDRESS] [--jobs 3] [--overwrite]
"""
import argparse, ftplib, os, queue, sys, threading, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
# The PS5's address: --host, PS5_HOST, or a file ps5-host.txt beside this one, which stays out of the repository.
KNOWN = os.environ.get("PS5_HOST") or ((HERE / "ps5-host.txt").read_text().strip() if (HERE / "ps5-host.txt").is_file() else None)
parser = argparse.ArgumentParser()
parser.add_argument("local"); parser.add_argument("remote")
parser.add_argument("--host", default=KNOWN, required=not KNOWN)
parser.add_argument("--port", type=int, default=2121)
parser.add_argument("--jobs", type=int, default=3)
parser.add_argument("--overwrite", action="store_true", help="send every file again, even if its size matches")
parser.add_argument("--only", action="append", help="send only the files matching this, such as *.profile (repeatable)")
args = parser.parse_args()
root, remote = Path(args.local).resolve(), args.remote.rstrip("/")
if not root.is_dir() or not remote.startswith(("/data/homebrew/PPSA", "/mnt/ext1/KnockoutCity")):
    sys.exit("Give a local folder, and a place under /data/homebrew/PPSA... or /mnt/ext1/KnockoutCity")
PROGRAMS = (".prx", ".sprx", ".elf", ".bin")


def connect():
    ftp = ftplib.FTP()
    ftp.connect(args.host, args.port, timeout=60)
    ftp.login()
    ftp.voidcmd("TYPE I")
    return ftp


def size(ftp, path):
    try:
        return ftp.size(path)
    except ftplib.error_perm:
        return None


files = sorted((p for p in root.rglob("*") if p.is_file()), key=lambda p: -p.stat().st_size)
if args.only:
    files = [f for f in files if any(f.relative_to(root).match(o) for o in args.only)] or sys.exit("Nothing matches --only")
total = sum(p.stat().st_size for p in files)
main = connect()
free = int(main.sendcmd("AVBL " + "/".join(remote.split("/")[:3 if remote.startswith("/mnt") else 2])).split()[1])
if free < total + 500_000_000:
    sys.exit(f"Not enough room: {total / 1e9:.1f} GB to send, {free / 1e9:.1f} GB free")
folders = [] if args.only else sorted({remote, *(f"{remote}/{d.relative_to(root).as_posix()}" for d in root.rglob("*") if d.is_dir())})
parts = remote.split("/")
for folder in ["/".join(parts[:n]) for n in range(4, len(parts))] + folders:
    try:
        main.mkd(folder)
    except ftplib.error_perm:
        pass
work, sent, failed, lock = queue.Queue(), [0], [], threading.Lock()
# The console may register an app as soon as these are there, so they go last.
late = [f for f in files if f.relative_to(root).as_posix().startswith(("sce_sys/", "eboot.bin"))]
for f in files:
    if f not in late:
        work.put(f)


def run():
    ftp = connect()
    while True:
        try:
            f = work.get_nowait()
        except queue.Empty:
            return ftp.quit()
        path, want = f"{remote}/{f.relative_to(root).as_posix()}", f.stat().st_size
        for attempt in range(4):
            try:
                have = None if args.overwrite and attempt == 0 else size(ftp, path)
                if have != want or have is None:
                    start = have if have and have < want else 0
                    with f.open("rb") as data:
                        data.seek(start)

                        def count(block):
                            with lock:
                                sent[0] += len(block)
                        ftp.storbinary("STOR " + path, data, 1 << 20, count, rest=start or None)
                    if size(ftp, path) != want:
                        raise OSError("size differs after sending")
                if f.suffix in PROGRAMS:
                    ftp.sendcmd("SITE CHMOD 755 " + path)
                break
            except (OSError, EOFError, ftplib.Error) as e:
                print(f"retry {f.name}: {e}", flush=True)
                time.sleep(2)
                try:
                    ftp = connect()
                except OSError:
                    pass
        else:
            failed.append(path)


began = time.time()
last = 0
for group in ([], late):
    for f in group:
        work.put(f)
    if group and failed:
        break
    threads = [threading.Thread(target=run) for _ in range(args.jobs)]
    [t.start() for t in threads]
    while any(t.is_alive() for t in threads):
        time.sleep(0.5)
        if time.time() - last > 30:
            last = time.time()
            print(f"{sent[0] / 1e9:.2f} of up to {total / 1e9:.2f} GB, {sent[0] / 1e6 / (time.time() - began):.0f} MB/s", flush=True)
wrong = failed or [p for p in files if size(main, f"{remote}/{p.relative_to(root).as_posix()}") != p.stat().st_size]
if wrong:
    sys.exit(f"{len(wrong)} files did not arrive whole, such as {wrong[0]}")
print(f"Done: {len(files)} files, {total / 1e9:.2f} GB in {remote}, all sizes match ({time.time() - began:.0f} s)")
