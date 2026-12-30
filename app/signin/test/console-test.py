"""Walks through the console part with the app's own TLS module. In WSL: console-test.py CONSOLE CONSOLE_TEST_ROOTS MODULE CERTS OUT"""
import http.server, json, os, shutil, ssl, subprocess, sys, tempfile, threading
from concurrent.futures import ThreadPoolExecutor
real, test, module, certs, out = sys.argv[1:]; bad = 0
def check(name, ok, more=""):
    global bad; bad += not ok; print(("ok   " if ok else "FAIL ") + name + ("" if ok else "\n" + str(more)))
SERVERS = [{"name": "TCNS", "ip": "203.0.113.7:23600", "region": "NA", "status": "online", "players": 7, "maxPlayers": 100}, {"name": "RAVE", "ip": "203.0.113.9:23600", "region": "EU", "status": "online", "players": 0, "maxPlayers": 24}]
def service(cert, account=True, ended=False):
    seen = []
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a): pass
        def say(self, code, what): b = json.dumps(what).encode(); self.send_response(code); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
        def do_GET(self): seen.append((self.path, None)); self.say(200, SERVERS)
        def do_POST(self):
            b = json.loads(self.rfile.read(int(self.headers["Content-Length"]))); seen.append((self.path, b))
            if self.path == "/auth/login/": self.say(200, {"authToken": "login-made-up", "username": "Someone"}) if account else self.say(400, {"type": "no_account_found"})
            elif self.path == "/auth/register/": self.say(200, {"authToken": "login-made-up", "username": b["username"]})
            else: self.say(401, {}) if ended else self.say(200, {"authkey": "KEY-made-up.1"})
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H); s.handle_error = lambda *a: None
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(f"{certs}/{cert}.pem", f"{certs}/{cert}.key")
    s.socket = c.wrap_socket(s.socket, server_side=True, do_handshake_on_connect=False); threading.Thread(target=s.serve_forever, daemon=True).start(); return s.server_port, seen
def run(tool, steps, port=None, folder=None, **env):
    folder = folder or tempfile.mkdtemp(); open(folder + "/libgnutls.prx", "a").close(); e = {**os.environ, **env}
    if port: e["KOC_TEST_PORT"] = str(port)
    r = subprocess.run([tool, folder, module, out, *steps.split()], env=e, capture_output=True, text=True, timeout=60); return r.stdout + r.stderr[-3000:] + (f"exit {r.returncode}" if r.returncode else ""), folder
def digits(code): return " ".join(" ".join("U" * (int(d) + 1)) + (" X" if i < 5 else "") for i, d in enumerate(code))
def live():
    r, f = run(real, "?request=servers @live-sign-in S X"); return [("the real Pirate Radio through the app's own TLS module", "secure connection status=0" in r and "request=servers result=0 detail=0 count=" in r and "count=0" not in r, r)]
def first():
    port, seen = service("good", account=False)
    r, f = run(test, f"?request=servers {digits('123450')} @c-code X ?request=login @c-name X =City_Kid @c-typed X ?request=register @c-servers H X", port)
    if not os.path.exists(f + "/koc-account.json"): return [("first launch: signed in", False, r)]
    posts = [s for s in seen if s[1]]; kept = json.load(open(f + "/koc-account.json")); mode = os.stat(f + "/koc-account.json").st_mode & 0o777
    r2, _ = run(test, "?request=servers X", port, f)
    return [("first launch: the code by controller, a new name, join", "start=1 -username=KEY-made-up.1 -backend=203.0.113.9:23600 -lang=en -log_level=info" in r, r), ("the start options work once", "again=0" in r, r),
            ("the service got exactly that", posts[:3] == [("/auth/login/", {"code": "123450"}), ("/auth/register/", {"username": "City_Kid", "code": "123450"}), ("/auth/getkey/", {"username": "City_Kid", "authToken": "login-made-up", "server": "203.0.113.9:23600"})], posts),
            ("the login is kept for its owner only", mode == 0o600 and "login-made-up" in json.dumps(kept), (oct(mode))), ("no login, key, name or code in the log", not any(w in r.split("screen=1")[0] for w in ("made-up", "123450", "City_Kid")), r),
            ("next launch: one press, on the last server", "start=1 -username=KEY-made-up.1 -backend=203.0.113.9:23600" in r2 and "signed_in=1" in r2, r2)]
def typed():
    port, seen = service("good"); r, f = run(test, "?request=servers T =123456 ?request=login X", port)
    return [("the code typed on the PS5's keyboard", "keyboard: 6-digit" in r and "start=1 -username=KEY-made-up.1 -backend=203.0.113.7:23600" in r, r)]
def ended():
    port, seen = service("good", ended=True); f = tempfile.mkdtemp(); json.dump({"username": "Someone", "token": "old"}, open(f + "/koc-account.json", "w"))
    r, f = run(test, "?request=servers X ?request=key @c-ended S X", port, f); return [("an ended login asks to sign in again", "signed_in=1" in r and "request=key result=2" in r and "start=1 -username=Player1" in r and not os.path.exists(f + "/koc-account.json"), r)]
def fake():
    port, seen = service("stranger"); r, f = run(test, f"?request=servers @c-fake {digits('123456')} X ?request=login S X", port)
    return [("a fake Pirate Radio is refused and gets nothing", "request=login result=-5" in r and not seen, (r, seen))]
def offline():
    r, f = run(real, "?request=servers @c-offline S X", KOC_TEST_OFFLINE="1"); return [("no internet: the private server still starts", "result=-2" in r and "start=1 -username=Player1 -backend=172.30.0.106:23600" in r, r)]
def broken():
    a, _ = run(real, "?request=servers S X", KOC_TEST_NO_MODULE="1"); b, _ = run(real, "", KOC_TEST_NO_VIDEO="1"); c, _ = run(real, "?request=servers T @c-no-keyboard S X", KOC_TEST_NO_KEYBOARD="1")
    f = tempfile.mkdtemp(); open(f + "/koc-skip", "w").close(); open(f + "/koc-start", "w").write("-username=stale"); d, _ = run(real, "", None, f)
    return [("without the TLS module: said, and the private server starts", "secure connection status=-1" in a and "request=servers result=-1" in a and "start=1" in a, a), ("without a screen: the game starts as before", "screen=0 start=0" in b, b),
            ("without a keyboard: said, and it goes on", "start=1" in c and "keyboard: " not in c, c), ("koc-skip: straight to the game, once, and nothing stale", "screen=0 start=0" in d and not os.path.exists(f + "/koc-skip"), d)]
with ThreadPoolExecutor(4) as pool:
    for results in pool.map(lambda t: t(), (live, first, typed, ended, fake, offline, broken)):
        for r in results: check(*r)
print("failures:", bad); sys.exit(bool(bad))
