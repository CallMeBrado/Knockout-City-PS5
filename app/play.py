#!/usr/bin/env python3
"""Opens Knockout City on the PS5 on a Pirate Radio server, or on the private server on this PC.

  python play.py servers                   the Pirate Radio servers and who is on
  python play.py online [--server TCNS]    sign in with the Pirate Radio launcher's saved login and join
  python play.py lan [--player NAME]       back to the private server on this PC

"online" is needed before every start: the key it gets works once, for about ten minutes. The key is never
printed or saved on this PC; it goes only into the app's start options on the PS5.
--dry-run does everything but touch the PS5.
"""
import argparse, ftplib, importlib.util, io, os, re, subprocess, sys, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
HOST = os.environ.get("PS5_HOST", "172.30.0.212")
PROFILE = "resources/profiles/knockout-city.profile"
spec = importlib.util.spec_from_file_location("koc_ps5", HERE.parent / "koc_ps5.py")
kit = importlib.util.module_from_spec(spec); spec.loader.exec_module(kit)


def profile_with(username, backend):
    """The app's own profile, starting the game as this player on this server."""
    if not re.fullmatch(r"[A-Za-z0-9._~+/=:-]{3,400}", username):
        raise kit.KitError("The sign-in value holds signs the game's start options can't take.")
    if not re.fullmatch(r"[A-Za-z0-9.-]{1,253}:\d{1,5}", backend):
        raise kit.KitError("The server's address isn't in the form address:port.")
    text = (HERE / "out" / "PPSA94050" / PROFILE).read_bytes().decode("utf-8")
    line = f"arguments = -username={username} -backend={backend} -lang=en -log_level=info"
    text, count = re.subn(r"(?m)^arguments = [^\r\n]*", lambda _: line, text)
    if count != 1: raise kit.KitError("The app's profile has no start options to change.")
    return text.encode("utf-8")


def ps5(command):
    if subprocess.run([sys.executable, "-I", str(HERE / "ps5.py"), command]).returncode:
        raise kit.KitError(f"The PS5 didn't {command} the game. Is it on, with the control payload loaded?")


def start(profile, dry):
    if dry: return
    with ftplib.FTP() as ftp:
        ftp.connect(HOST, 2121, timeout=20); ftp.login()
        ftp.storbinary(f"STOR /data/homebrew/PPSA94050/{PROFILE}", io.BytesIO(profile))
        ftp.storbinary("STOR /data/homebrew/PPSA94050/resources/koc-skip", io.BytesIO(b"1"))     # this start only: past the start screen
        back = io.BytesIO(); ftp.retrbinary(f"RETR /data/homebrew/PPSA94050/{PROFILE}", back.write)
    if back.getvalue() != profile: raise kit.KitError("The start options didn't arrive whole on the PS5.")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", choices=("servers", "online", "lan"))
    parser.add_argument("--server", default="TCNS"); parser.add_argument("--player", default="Player1")
    parser.add_argument("--backend", default="172.30.0.106:23600"); parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    if args.what == "servers": return kit.show_servers(kit.server_list())
    if args.what == "online":
        servers = kit.server_list()
        server = next((s for s in servers if args.server.lower() in (s["name"].lower(), s["ip"].lower())), None)
        if not server:
            kit.show_servers(servers); raise kit.KitError(f"There is no server called '{args.server}' now. Pick one of these.")
        if server.get("status") != "online": raise kit.KitError(f"{server['name']} is {server.get('status', 'not online')}.")
        name, key = kit.session_key(server)          # before closing the game, so a refused login changes nothing
        profile = profile_with(key, server["ip"])
        where = f"{server['name']} ({server.get('players', '?')} playing) as {name}"
    else:
        profile, where = profile_with(args.player, args.backend), f"the private server on this PC as {args.player}"
    print(f"Joining {where}.")
    if not args.dry_run: ps5("close")
    closed = time.time(); start(profile, args.dry_run)
    if args.dry_run: return print("Dry run: the PS5 was left alone.")
    time.sleep(max(0, 13 - (time.time() - closed))); ps5("open")
    print("The game is opening on the PS5.")


try:
    main()
except kit.KitError as e:
    sys.exit(str(e))
except (OSError, ftplib.Error) as e:
    sys.exit(f"The PS5 or the network didn't answer ({type(e).__name__}).")
