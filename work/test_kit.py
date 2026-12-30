"""Tests koc_ps5.py against PC5's own web page server (work/build/web-serve, run in WSL) and a
stand-in for kocity.cc on this PC. Nothing here contacts the real service or a console.

  python work/test_kit.py
"""
import http.server
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

WORK = Path(__file__).resolve().parent
KIT = WORK.parent / "koc_ps5.py"
DISTRO = "PS5Build"
LOGIN = "stored-login-" + "a" * 59        # as long as the launcher's; must never be shown
KEY = "0123456789abcdef"
checks = 0


def check(good, what, detail=""):
    global checks
    if not good:
        raise SystemExit(f"FAILED: {what}\n{detail}")
    checks += 1
    print(f"ok  {what}")


def wsl_path(path):
    path = Path(path).resolve()
    return f"/mnt/{path.drive[0].lower()}{path.as_posix()[2:]}"


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def library(root, folder="KnockoutCity", game="knockoutcity"):
    """A game as PC5 leaves it after installing: its profile, its record, its Windows and its files."""
    top = root / "prefixes" / game / "drive_c" / "Games" / folder
    top.mkdir(parents=True)
    (top / "KnockoutCity.exe").write_bytes(b"MZ")
    (root / "prefixes" / game / "system.reg").write_text("WINE REGISTRY Version 2\n")
    (root / "prefixes" / game / "pc5").mkdir()
    (root / "prefixes" / game / "pc5" / "info.txt").write_text(
        f"title=Knockout City\nfolder={folder}\nexe=KnockoutCity.exe\nbits=64\napi=vulkan\nbytes=1\nfiles=1\n", newline="\n")
    (root / "profiles").mkdir(exist_ok=True)
    (root / "profiles" / f"{game}.profile").write_text(PROFILE.format(game=game, folder=folder), newline="\n")
    (root / "logs").mkdir(exist_ok=True)
    return top / "launch.txt"


PROFILE = (WORK / "test-profile.txt").read_text(encoding="utf-8")


class PC5Server:
    def __init__(self, root, install, login=()):
        self.port = free_port()
        command = ["wsl", "-d", DISTRO, "-u", "root", "--", wsl_path(WORK / "build" / "web-serve"), wsl_path(root),
                   wsl_path(install), str(self.port), *login]
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        line = self.process.stdout.readline().strip()
        if line != "ready":
            raise SystemExit(f"PC5's server didn't start: {line!r}")
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", self.port), timeout=0.2).close()
                return
            except OSError:
                time.sleep(0.1)
        raise SystemExit("PC5's server in WSL can't be reached from Windows on 127.0.0.1")

    def stop(self):
        self.process.stdin.close()
        self.process.wait(timeout=10)


class Service(http.server.BaseHTTPRequestHandler):
    """kocity.cc's two calls, as its docs describe them."""
    asked = []
    mode = "good"

    def log_message(self, *_):
        pass

    def answer(self, code, value, headers=()):
        body = json.dumps(value).encode()
        self.send_response(code)
        for name, text in headers:
            self.send_header(name, text)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/stats/servers":
            self.answer(200, [{"name": "TCNS", "ip": "203.0.113.7:23600", "region": "NA", "status": "online", "players": 7, "maxPlayers": 100},
                              {"name": "DOWN", "ip": "203.0.113.8:23600", "region": "EU", "status": "offline", "players": 0, "maxPlayers": 24}])
        else:
            Service.asked.append(("GET", self.path, None))
            self.answer(404, {})

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        Service.asked.append(("POST", self.path, body))
        if Service.mode == "stale":
            self.answer(403, {"message": "Invalid token"})
        elif Service.mode == "redirect":
            self.answer(302, {}, [("Location", "/elsewhere")])
        elif Service.mode == "injected":
            self.answer(200, {"authkey": "abc -backend=evil:1"})
        else:
            self.answer(200, {"authkey": KEY})


def main():
    base = Path(tempfile.mkdtemp(prefix="kit-test-", dir=WORK))
    servers = []
    service = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Service)
    threading.Thread(target=service.serve_forever, daemon=True).start()
    try:
        # A copy of the kit, so the user's own settings.json is never touched.
        kit = base / "kit"
        kit.mkdir()
        shutil.copy(KIT, kit / "koc_ps5.py")
        config = base / "config"
        config.mkdir()
        (config / "account-storage.json").write_text(json.dumps({"state": {"accounts": [
            {"type": "xyz", "name": "KOCity.xyz"},
            {"type": "kocitycc", "name": "KOCity.cc", "credentials": {"username": "TestPlayer", "token": LOGIN}}]}, "version": 0}))
        root, install, empty = base / "root", base / "install", base / "empty"
        for d in (root, install, empty / "profiles", empty / "logs"):
            d.mkdir(parents=True)
        launch = library(root)
        (root / "logs" / "log-2026-12-29_10-00_knockoutcity.zip").write_bytes(b"PK test log")

        env = {**os.environ, "KOC_KIT_TEST_AUTH": f"http://127.0.0.1:{service.server_port}", "KOC_KIT_TEST_CONFIG": str(config),
               "PYTHONDONTWRITEBYTECODE": "1"}
        env.pop("PC5_USER", None), env.pop("PC5_PASSWORD", None)
        output = []

        def run(*args, port=None, extra=None):
            settings = {"ps5": f"127.0.0.1:{port}", "player": "Brad"} if port else {}
            (kit / "settings.json").write_text(json.dumps({**settings, **(extra or {})}))
            r = subprocess.run([sys.executable, str(kit / "koc_ps5.py"), *args], env=run.env, capture_output=True, text=True,
                               timeout=60, input="")
            output.append(r.stdout + r.stderr)
            return r.returncode, r.stdout + r.stderr
        run.env = env

        pc5 = PC5Server(root, install)
        servers.append(pc5)
        with urllib.request.urlopen(f"http://127.0.0.1:{pc5.port}/api/games", timeout=20) as r:
            games = json.loads(r.read())
        check(len(games) == 1 and games[0]["editable"] and games[0]["playable"], "PC5 lists the installed game", games)

        code, text = run("lan", port=pc5.port)
        written = launch.read_bytes().decode()
        check(code == 0 and re.fullmatch(r"# Written by koc_ps5\.py\n-username=Brad -backend=[\d.]+:23600 -lang=en -log_level=info\n", written),
              "lan writes the options where PC5 reads them", text + written)
        check("no server answers" in text, "lan says when the server isn't running", text)

        code, text = run("lan", "--backend", "192.168.1.50:23600", "--dx12", port=pc5.port)
        check(code == 0 and "-backend=192.168.1.50:23600 " in launch.read_text() and "-gpu_backend=dx12" in launch.read_text(),
              "lan takes another server and the DirectX 12 option", text)

        code, text = run("online", port=pc5.port)
        written = launch.read_text()
        check(code == 0 and f"-username={KEY} -backend=203.0.113.7:23600 -lang=en -log_level=info" in written, "online writes the token and the server's current address", text + written)
        check(Service.asked[-1] == ("POST", "/auth/getkey/", {"username": "TestPlayer", "authToken": LOGIN, "server": "203.0.113.7:23600"}),
              "the token request matches the documented form", Service.asked[-1:])
        check("Press Play in PC5 before" in text and KEY not in text, "online gives the deadline and doesn't show the token", text)

        before = len(Service.asked)
        code, text = run("online", "--server", "DOWN", port=pc5.port)
        check(code == 1 and "offline" in text and len(Service.asked) == before, "an offline server uses up no token", text)
        code, text = run("online", "--server", "nowhere", port=pc5.port)
        check(code == 1 and "no server called" in text and len(Service.asked) == before, "an unknown server uses up no token", text)

        written = launch.read_text()
        for mode, says in (("stale", "log out and in again"), ("redirect", "KOCity.cc answered 302"), ("injected", "command line can't take")):
            Service.mode = mode
            code, text = run("online", port=pc5.port)
            check(code == 1 and says in text and launch.read_text() == written, f"a {mode} answer is refused and changes nothing", text)
        check(not [a for a in Service.asked if a[0] == "GET"], "the saved login never follows a redirect", Service.asked)
        Service.mode = "good"

        launch.write_bytes(b"-windowed\r\n")
        run("lan", port=pc5.port)
        kept = kit / "launch-before-kit.txt"
        check(kept.is_file() and kept.read_bytes() == b"-windowed\r\n", "options set by hand are saved first")

        code, text = run("log", port=pc5.port)
        logs = list((kit / "logs").glob("*.zip")) if (kit / "logs").is_dir() else []
        check(code == 0 and len(logs) == 1 and logs[0].read_bytes() == b"PK test log", "log downloads the newest log", text)
        code, text = run("clear", port=pc5.port)
        check(code == 0 and not launch.exists(), "clear removes the options", text)

        before = len(Service.asked)
        code, text = run("online", port=free_port())
        check(code == 1 and "Open PC5 on the console" in text and len(Service.asked) == before, "a closed PC5 is explained and uses up no token", text)
        code, text = run("online", extra={"ps5": "8.8.8.8", "player": "Brad"})
        check(code == 1 and "isn't a home-network address" in text, "an internet address is refused", text)

        nothing, locked = PC5Server(empty, install), PC5Server(root, install, ("me", "secret"))
        servers += [nothing, locked]
        code, text = run("lan", port=nothing.port)
        check(code == 1 and "isn't in PC5's library" in text, "a missing game is explained", text)
        code, text = run("lan", port=locked.port)
        check(code == 1 and "refused the username or password" in text, "a PC5 password is respected", text)
        run.env = {**env, "PC5_USER": "me", "PC5_PASSWORD": "secret"}
        code, text = run("lan", port=locked.port)
        check(code == 0, "the right PC5 password works", text)
        run.env = env

        (config / "account-storage.json").write_text(json.dumps({"state": {"accounts": []}}))
        code, text = run("online", port=pc5.port)
        check(code == 1 and "isn't logged in" in text, "no saved login is explained", text)

        everything = "\n".join(output)
        check(LOGIN not in everything and KEY not in everything, "neither the saved login nor a token is ever printed")
        check("Traceback" not in everything, "no error shows a Python traceback", everything)
        print(f"\nAll {checks} checks passed.")
    finally:
        for s in servers:
            s.stop()
        service.shutdown()
        shutil.rmtree(base, ignore_errors=True)


if __name__ == "__main__":
    main()
