#!/usr/bin/env python3
"""Knockout City on PS5: test kit for PC5.

Sets the game's launch options on the console through PC5's own web page, either for a server
on this PC (lan) or for a Pirate Radio server (online). Only Python's standard library is used.

  python koc_ps5.py            menu
  python koc_ps5.py setup      save the PS5's address and your player name
  python koc_ps5.py check      check the game folder before you copy it to the console
  python koc_ps5.py server     run a private server on this PC
  python koc_ps5.py lan        point the PS5 at this PC's server
  python koc_ps5.py online     get a fresh Pirate Radio token and point the PS5 at that server
  python koc_ps5.py servers    list the Pirate Radio servers
  python koc_ps5.py log        download the game's newest log from the PS5
  python koc_ps5.py clear      remove the launch options
"""
import argparse
import base64
import getpass
import ipaddress
import json
import os
import re
import socket
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
SETTINGS = HERE / "settings.json"
LOGS = HERE / "logs"
MARK = "# Written by koc_ps5.py"
AGENT = "koc-ps5-kit/1.0"
AUTH_URL = "https://api.kocity.cc"
STEAM_APP = "2915930"
GAME_NAME = "Knockout City - Private Server Edition"
PC5_PORT = 8125
GAME_PORT = 23600
GAME_PORT_LAST = 23699
TOKEN_MINUTES = 10
LAUNCH_LIMIT = 500  # PC5 reads this much of the options line

DEFAULTS = {"ps5": "", "player": "", "server": "TCNS", "lang": "en", "extra_args": "", "game_folder": ""}


class KitError(Exception):
    """A problem to show the user as one plain message."""


# ---- settings -------------------------------------------------------------------------------

def load_settings():
    settings = dict(DEFAULTS)
    if SETTINGS.is_file():
        try:
            saved = json.loads(SETTINGS.read_text(encoding="utf-8"))
        except (OSError, ValueError) as e:
            raise KitError(f"{SETTINGS} can't be read ({e}). Fix it or delete it, then run setup.")
        settings.update({k: str(v) for k, v in saved.items() if k in DEFAULTS})
    return settings


def save_settings(settings):
    SETTINGS.write_text(json.dumps(settings, indent=2) + "\n", encoding="utf-8")


def ask(question, current=""):
    shown = f" [{current}]" if current else ""
    return input(f"{question}{shown}: ").strip() or current


def ps5_address(text):
    """(host, port) for the console. Only a home-network address: the token goes there unencrypted."""
    host, _, port = text.strip().removeprefix("http://").rstrip("/").partition(":")
    try:
        address = ipaddress.IPv4Address(host)
    except ValueError:
        raise KitError(f"'{text}' isn't an IP address. Use the one PC5 shows in Settings > Network > Web page.")
    if not address.is_private:
        raise KitError(f"{address} isn't a home-network address, so nothing was sent to it.")
    if port and not (port.isdigit() and 0 < int(port) < 65536):
        raise KitError(f"'{port}' isn't a port number.")
    return str(address), int(port or PC5_PORT)


def player_name(text):
    if not re.fullmatch(r"[A-Za-z0-9_]{3,16}", text):
        raise KitError("The LAN player name needs 3 to 16 letters, digits or underscores.")
    return text


# ---- the PS5: PC5's web page ----------------------------------------------------------------

class PC5:
    def __init__(self, address):
        self.host, self.port = ps5_address(address)
        self.base = f"http://{self.host}:{self.port}/"
        self.login = None
        if os.environ.get("PC5_USER") or os.environ.get("PC5_PASSWORD"):
            self.login = (os.environ.get("PC5_USER", ""), os.environ.get("PC5_PASSWORD", ""))
        # Straight to the console, never through a proxy set on this PC.
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    def request(self, path, method="GET", body=None, retry=True):
        req = urllib.request.Request(self.base + path, data=body, method=method, headers={"User-Agent": AGENT})
        if self.login:
            pair = base64.b64encode(":".join(self.login).encode()).decode()
            req.add_header("Authorization", "Basic " + pair)
        try:
            with self.opener.open(req, timeout=20) as answer:
                return answer.read()
        except urllib.error.HTTPError as e:
            text = e.read(300).decode("utf-8", "replace").strip()
            if e.code == 401 and retry and sys.stdin.isatty():
                print("PC5 asks for the username and password set in its Settings > Network.")
                self.login = (input("  Username (Enter for none): ").strip(), getpass.getpass("  Password: "))
                return self.request(path, method, body, retry=False)
            if e.code == 401:
                raise KitError("PC5 refused the username or password.")
            raise KitError(f"PC5 answered {e.code}: {text or 'no reason given'}")
        except (urllib.error.URLError, OSError) as e:
            reason = getattr(e, "reason", e)
            raise KitError(f"PC5 doesn't answer at {self.base} ({reason}).\n"
                           "Open PC5 on the console, turn on Settings > Network > Web page, and stay in PC5:\n"
                           "the page stops while a game runs.")

    def game(self):
        """The Knockout City entry in PC5's library."""
        games = json.loads(self.request("api/games"))
        found = [g for g in games if any(re.search(r"knock\s*-?_?out[\s_-]*city", str(g.get(k, "")), re.I)
                                         for k in ("title", "folder", "id"))]
        if not found:
            raise KitError("Knockout City isn't in PC5's library yet. Install it in PC5 first.")
        usable = [g for g in found if g.get("editable")]
        if not usable:
            raise KitError("PC5 lists Knockout City but didn't install it itself, so its options can't be set here.")
        if len(usable) > 1:
            print("PC5 has more than one Knockout City:")
            for i, g in enumerate(usable, 1):
                print(f"  {i}. {g['title']} ({g.get('folder', '')})")
            pick = ask("Which one", "1")
            if not pick.isdigit() or not 1 <= int(pick) <= len(usable):
                raise KitError("That isn't one of the numbers.")
            return usable[int(pick) - 1]
        return usable[0]

    def option_path(self, game):
        return f"api/games/{urllib.parse.quote(game['id'], safe='')}/launch"

    def set_options(self, game, line):
        if len(line) > LAUNCH_LIMIT or re.search(r"[\r\n\0]", line):
            raise KitError("The launch options are too long or hold a line break.")
        old = self.request(self.option_path(game))
        if old.strip() and not old.startswith(MARK.encode()):
            kept = HERE / "launch-before-kit.txt"
            if not kept.exists():
                kept.write_bytes(old)
                print(f"Your earlier launch options were saved to {kept}")
        text = f"{MARK}\n{line}\n"
        self.request(self.option_path(game), "PUT", text.encode())
        if self.request(self.option_path(game)).decode("utf-8", "replace") != text:
            raise KitError("PC5 said it saved the launch options, but reading them back gave something else.")


def launch_line(username, backend, settings, dx12=False):
    if not re.fullmatch(r"[A-Za-z0-9_-]{3,200}", username):
        raise KitError("The sign-in value holds signs the game's command line can't take.")
    if not re.fullmatch(r"[A-Za-z0-9.-]{1,253}:\d{1,5}", backend):
        raise KitError(f"The server address '{backend}' isn't in the form address:port.")
    if not re.fullmatch(r"[a-z]{2}", settings["lang"]):
        raise KitError("The language in settings.json needs two letters, such as en.")
    # The same options, in the same order, as the Pirate Radio launcher uses on a PC.
    parts = [f"-username={username}", f"-backend={backend}", f"-lang={settings['lang']}", "-log_level=info"]
    if dx12:
        parts.append("-gpu_backend=dx12")
    if settings["extra_args"].strip():
        parts.append(settings["extra_args"].strip())
    return " ".join(parts)


# ---- Pirate Radio ---------------------------------------------------------------------------

class NoRedirect(urllib.request.HTTPRedirectHandler):
    """The saved login is only ever sent to the address asked for."""

    def redirect_request(self, *args, **kwargs):
        return None


def api(url, body=None):
    headers = {"User-Agent": AGENT, "Accept": "application/json"}
    data = None
    if body is not None:
        data = json.dumps(body).encode()
        headers["Content-Type"] = "application/json"
    req = urllib.request.Request(url, data=data, headers=headers)
    with urllib.request.build_opener(NoRedirect).open(req, timeout=20) as answer:
        return json.loads(answer.read(1 << 20))


def auth_base():
    """The service's address. The test's stand-in is accepted only on this PC."""
    base = os.environ.get("KOC_KIT_TEST_AUTH", AUTH_URL).rstrip("/")
    if base != AUTH_URL and not re.fullmatch(r"http://127\.0\.0\.1:\d+", base):
        raise KitError("KOC_KIT_TEST_AUTH may only point at this PC.")
    return base


def server_list():
    try:
        servers = api(auth_base() + "/stats/servers")
    except (urllib.error.URLError, OSError, ValueError) as e:
        raise KitError(f"The Pirate Radio server list didn't load ({getattr(e, 'reason', e)}).")
    if not isinstance(servers, list):
        raise KitError("The Pirate Radio server list came back in an unknown form.")
    return [s for s in servers if isinstance(s, dict) and s.get("name") and s.get("ip")]


def show_servers(servers):
    for s in servers:
        print(f"  {s['name']:<12} {s.get('region', '?'):<4} {s.get('status', '?'):<8} "
              f"{s.get('players', '?')}/{s.get('maxPlayers', '?')} players   {s['ip']}")


def saved_login():
    """The kocity.cc login the Pirate Radio launcher saved on this PC. It is never printed."""
    roaming = os.environ.get("KOC_KIT_TEST_CONFIG") or os.path.join(
        os.environ.get("APPDATA", ""), "de.tandashi.pirateradioclient", "config")
    path = Path(roaming) / "account-storage.json"
    again = "Open the Pirate Radio launcher on this PC, log in to KOCity.cc under Accounts, then try again."
    try:
        accounts = json.loads(path.read_text(encoding="utf-8"))["state"]["accounts"]
    except FileNotFoundError:
        raise KitError("No Pirate Radio login was found on this PC. " + again)
    except (OSError, ValueError, KeyError, TypeError):
        raise KitError("The Pirate Radio launcher's account file couldn't be read. " + again)
    for account in accounts:
        login = account.get("credentials") or {}
        if account.get("type") == "kocitycc" and login.get("username") and login.get("token"):
            return login["username"], login["token"]
    raise KitError("The Pirate Radio launcher isn't logged in to KOCity.cc. " + again)


def session_key(server):
    username, token = saved_login()
    body = {"username": username, "authToken": token, "server": server["ip"]}
    try:
        answer = api(auth_base() + "/auth/getkey/", body)
    except urllib.error.HTTPError as e:
        if e.code in (400, 401, 403, 404):
            raise KitError(f"KOCity.cc refused the saved login ({e.code}). Open the Pirate Radio launcher, "
                           "log out and in again under Accounts, then try again.")
        raise KitError(f"KOCity.cc answered {e.code}. Try again in a minute.")
    except (urllib.error.URLError, OSError, ValueError) as e:
        raise KitError(f"KOCity.cc didn't answer properly ({getattr(e, 'reason', type(e).__name__)}).")
    key = answer.get("authkey") if isinstance(answer, dict) else None
    if not isinstance(key, str) or not key:
        raise KitError("KOCity.cc answered without a session token. Its API may have changed.")
    return username, key


# ---- the game folder on this PC -------------------------------------------------------------

def steam_libraries():
    if os.name != "nt":
        return []
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as key:
            steam = Path(winreg.QueryValueEx(key, "SteamPath")[0])
    except OSError:
        return []
    libraries = [steam]
    try:
        text = (steam / "steamapps" / "libraryfolders.vdf").read_text(encoding="utf-8", errors="replace")
        libraries += [Path(p.replace("\\\\", "\\")) for p in re.findall(r'"path"\s+"([^"]+)"', text)]
    except OSError:
        pass
    return libraries


def find_program(settings, name, folder=None):
    roots = [Path(folder)] if folder else []
    if settings["game_folder"]:
        roots.append(Path(settings["game_folder"]))
    roots += [lib / "steamapps" / "common" / GAME_NAME for lib in steam_libraries()]
    for root in roots:
        for path in (root / name, root / Path(name).stem / name, root.parent / Path(name).stem / name):
            if path.is_file():
                return path
    raise KitError(f"{name} wasn't found. Install '{GAME_NAME}' in Steam. If Steam says it's already installed,\n"
                   f"its files are missing: run  start steam://validate/{STEAM_APP}  to download them again.")


def pe_facts(path):
    """What the program is and needs, from its header."""
    data = path.read_bytes()
    try:
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
            raise ValueError
        machine, count = struct.unpack_from("<HH", data, pe + 4)
        optional = struct.unpack_from("<H", data, pe + 20)[0]
        sections = []
        for i in range(count):
            at = pe + 24 + optional + 40 * i
            sections.append((data[at:at + 8].rstrip(b"\0").decode("latin1"),
                             *struct.unpack_from("<IIII", data, at + 8)))

        def offset(rva):
            for _, size, start, raw_size, raw in sections:
                if start <= rva < start + max(size, raw_size):
                    return raw + rva - start
            raise ValueError

        dlls = []
        table = struct.unpack_from("<I", data, pe + 24 + (112 if machine == 0x8664 else 96) + 8)[0]
        at = offset(table) if table else None
        while at is not None:
            name = struct.unpack_from("<I", data, at + 12)[0]
            if not name:
                break
            start = offset(name)
            dlls.append(data[start:data.index(b"\0", start)].decode("latin1"))
            at += 20
    except (struct.error, ValueError):
        raise KitError(f"{path} isn't a Windows program that can be read.")
    return {"x64": machine == 0x8664, "steamstub": any(s[0] == ".bind" for s in sections),
            "dlls": dlls, "vulkan": b"vulkan-1.dll" in data}


# ---- commands -------------------------------------------------------------------------------

def need_ps5(settings):
    if not settings["ps5"]:
        cmd_setup(settings, None)
    return PC5(settings["ps5"])


def cmd_setup(settings, _args):
    print("PC5 shows the PS5's address in Settings > Network > Web page.")
    address = ask("PS5 address, for example 192.168.1.20", settings["ps5"])
    ps5_address(address)
    name = player_name(ask("Player name for the LAN test", settings["player"] or "Player1"))
    settings.update(ps5=address, player=name)
    save_settings(settings)
    print(f"Saved to {SETTINGS}")


def cmd_check(settings, args):
    program = find_program(settings, "KnockoutCity.exe", getattr(args, "folder", None))
    folder = program.parent
    print(f"Game: {program}")
    facts = pe_facts(program)
    problems = []

    def line(good, text, trouble=None):
        print(f"  {'OK  ' if good else 'LOOK'}  {text if good else trouble}")
        if not good:
            problems.append(trouble)

    line(facts["x64"], "64-bit program", "Not a 64-bit program")
    line(facts["vulkan"], "Uses Vulkan", "No sign of Vulkan in the program")
    line(not facts["steamstub"], "No Steam DRM wrapper", "Wrapped in Steam's DRM (SteamStub): PC5 can't start it")
    eac = [p.name for p in folder.iterdir() if "easyanticheat" in p.name.lower()]
    line(not eac, "No anti-cheat folder", f"Anti-cheat found: {', '.join(eac)}")
    runtime = [d for d in facts["dlls"] if re.match(r"(msvcp|vcruntime|mfc|concrt)\d", d, re.I) and not (folder / d).is_file()]
    line(not runtime, "No missing Visual C++ files", "Copy these 64-bit files beside the .exe if it won't start: " + ", ".join(runtime))
    size = sum(f.stat().st_size for f in folder.rglob("*") if f.is_file())
    print(f"  Size  {size / 1e9:.1f} GB (PC5 needs about 1.5 GB more than this free on the PS5)")
    print(f"\nCopy this folder to the console with PC5:\n  {folder}")
    print("Nothing here stops PC5 from trying it." if not problems else "Sort out the LOOK lines first.")
    settings["game_folder"] = str(folder)
    save_settings(settings)


def cmd_server(settings, args):
    program = find_program(settings, "KnockoutCityServer.exe", getattr(args, "folder", None))
    with socket.socket() as probe:
        probe.settimeout(1)
        if probe.connect_ex(("127.0.0.1", GAME_PORT)) == 0:
            raise KitError(f"Something on this PC already uses port {GAME_PORT}. The server may already be running.")
    print(f"Starting {program}\nWait for 'Ready to brawl'. Press Ctrl+C to stop it.\n")
    options = [f"-backend_port={GAME_PORT}", f"-server_min_port={GAME_PORT}", f"-server_max_port={GAME_PORT_LAST}"]
    child = subprocess.Popen([str(program), *options], cwd=program.parent)
    try:
        code = child.wait()
    except KeyboardInterrupt:
        try:
            child.wait(timeout=15)  # Ctrl+C reached it too: let it close its database
        except (subprocess.TimeoutExpired, KeyboardInterrupt):
            child.terminate()
        print("Server stopped.")
        return
    if code:
        raise KitError(f"The server closed by itself (exit code {code}).")


def address_towards(host):
    """This PC's address on the network the PS5 is on (nothing is sent)."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.connect((host, 9))
        return s.getsockname()[0]


def cmd_lan(settings, args):
    pc5 = need_ps5(settings)
    game = pc5.game()
    backend = getattr(args, "backend", None) or f"{address_towards(pc5.host)}:{GAME_PORT}"
    host, _, port = backend.partition(":")
    try:
        socket.create_connection((host, int(port or 0)), timeout=3).close()
    except (OSError, ValueError):
        print(f"Note: no server answers at {backend} yet. Start it before you press Play.")
    pc5.set_options(game, launch_line(player_name(settings["player"]), backend, settings, getattr(args, "dx12", False)))
    print(f"Ready. {game['title']} on the PS5 will join {backend} as {settings['player']}.")
    print("Press Play in PC5. These options keep working, so you can restart the game freely.")


def cmd_servers(_settings, _args):
    show_servers(server_list())


def cmd_online(settings, args):
    pc5 = need_ps5(settings)
    game = pc5.game()  # before the token, whose ten minutes start when it is made
    wanted = getattr(args, "server", None) or settings["server"]
    servers = server_list()
    server = next((s for s in servers if wanted.lower() in (s["name"].lower(), s["ip"].lower())), None)
    if not server:
        show_servers(servers)
        raise KitError(f"There is no server called '{wanted}' now. Pick one:  koc_ps5.py online --server NAME")
    if server.get("status") != "online":
        raise KitError(f"{server['name']} is {server.get('status', 'not online')}.")
    username, key = session_key(server)
    made = time.time()
    pc5.set_options(game, launch_line(key, server["ip"], settings, getattr(args, "dx12", False)))
    until = time.strftime("%H:%M", time.localtime(made + TOKEN_MINUTES * 60))
    print(f"Ready. The PS5 will join {server['name']} ({server.get('players', '?')} playing) as {username}.")
    print(f"Press Play in PC5 before {until}. The token works once: run this again before every start.")


def cmd_log(settings, _args):
    pc5 = need_ps5(settings)
    game = pc5.game()
    data = pc5.request(f"api/games/{urllib.parse.quote(game['id'], safe='')}/log")
    LOGS.mkdir(exist_ok=True)
    path = LOGS / time.strftime("knockout-city_%Y-%m-%d_%H-%M-%S.zip")
    path.write_bytes(data)
    print(f"Saved {path} ({len(data) / 1024:.0f} KB)")


def cmd_clear(settings, _args):
    pc5 = need_ps5(settings)
    game = pc5.game()
    pc5.request(pc5.option_path(game), "PUT", b"\n")
    print("The launch options were removed.")


COMMANDS = {"setup": cmd_setup, "check": cmd_check, "server": cmd_server, "lan": cmd_lan, "online": cmd_online,
            "servers": cmd_servers, "log": cmd_log, "clear": cmd_clear}
MENU = [("setup", "Save the PS5's address"), ("check", "Check the game folder"),
        ("server", "Start a private server on this PC"), ("lan", "Set the PS5 to join this PC's server"),
        ("online", "Set the PS5 to join Pirate Radio (before every start)"),
        ("log", "Get the game's newest log"), ("clear", "Remove the launch options")]


def menu():
    while True:
        print("\nKnockout City on PS5")
        for i, (_, text) in enumerate(MENU, 1):
            print(f"  {i}. {text}")
        choice = input("Number (Enter to quit): ").strip()
        if not choice:
            return
        if choice.isdigit() and 1 <= int(choice) <= len(MENU):
            print()
            try:
                COMMANDS[MENU[int(choice) - 1][0]](load_settings(), None)
            except KitError as e:
                print(f"\n{e}")


def main():
    parser = argparse.ArgumentParser(description="Knockout City on PS5: test kit for PC5")
    commands = parser.add_subparsers(dest="command")
    for name in COMMANDS:
        sub = commands.add_parser(name)
        if name in ("check", "server"):
            sub.add_argument("folder", nargs="?", help="the game's folder, if it isn't in a Steam library")
        if name in ("lan", "online"):
            sub.add_argument("--dx12", action="store_true", help="draw with DirectX 12 instead of Vulkan")
        if name == "lan":
            sub.add_argument("--backend", metavar="ADDRESS:PORT", help="another private server")
        if name == "online":
            sub.add_argument("--server", metavar="NAME", help="a name from the servers list")
    args = parser.parse_args()
    try:
        if args.command:
            COMMANDS[args.command](load_settings(), args)
        else:
            menu()
    except KitError as e:
        print(f"\n{e}", file=sys.stderr)
        return 1
    except (KeyboardInterrupt, EOFError):
        print()
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
