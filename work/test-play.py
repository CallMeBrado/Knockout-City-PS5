"""play.py online against a stand-in sign-in service on this PC, with a made-up login. Never touches the PS5."""
import http.server, json, os, subprocess, sys, tempfile, threading
from pathlib import Path
APP = Path(__file__).resolve().parent.parent / "app"; LOGIN, KEY, asked, mode = "made-up-login", "K" * 120 + "_-.9", [], {"code": 200, "key": None}
class S(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def out(self, code, d):
        b = json.dumps(d).encode(); self.send_response(code); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self): self.out(200, [{"name": "TCNS", "ip": "203.0.113.7:23600", "status": "online", "players": 7, "maxPlayers": 100, "region": "NA"}, {"name": "OFF", "ip": "203.0.113.8:23600", "status": "offline"}])
    def do_POST(self): asked.append((self.path, json.loads(self.rfile.read(int(self.headers["Content-Length"]))))); self.out(mode["code"], {"authkey": mode["key"] or KEY})
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), S); threading.Thread(target=srv.serve_forever, daemon=True).start(); bad = 0
def check(name, ok, more=""):
    global bad; bad += not ok; print(("ok   " if ok else "FAIL ") + name, more if not ok else "")
with tempfile.TemporaryDirectory() as t:
    f = Path(t) / "account-storage.json"; f.write_text(json.dumps({"state": {"accounts": [{"type": "kocitycc", "credentials": {"username": "TestPlayer", "token": LOGIN}}]}}))
    env = {**os.environ, "KOC_KIT_TEST_AUTH": f"http://127.0.0.1:{srv.server_port}", "KOC_KIT_TEST_CONFIG": t, "PS5_HOST": "127.0.0.1"}
    def run(*a):
        r = subprocess.run([sys.executable, "-I", str(APP / "play.py"), *a], env=env, capture_output=True, text=True, timeout=30); return r.returncode, r.stdout + r.stderr
    c, o = run("online", "--dry-run"); check("joins and names the server and player", c == 0 and "TCNS" in o and "TestPlayer" in o, o)
    check("asks for a key for that server only", asked == [("/auth/getkey/", {"username": "TestPlayer", "authToken": LOGIN, "server": "203.0.113.7:23600"})], asked)
    check("shows neither key nor login", KEY not in o and LOGIN not in o)
    c, o = run("online", "--server", "nope", "--dry-run"); check("unknown server: lists them", c and "TCNS" in o and len(asked) == 1, o)
    c, o = run("online", "--server", "off", "--dry-run"); check("offline server: says so", c and "offline" in o and len(asked) == 1, o)
    mode["code"] = 401; c, o = run("online", "--dry-run"); check("expired login: says log in again", c and "log out and in again" in o and "Traceback" not in o, o)
    mode.update(code=200, key='a" -backend=evil'); c, o = run("online", "--dry-run"); check("odd key refused, not shown", c and "evil" not in o and "Traceback" not in o, o)
    c, o = run("lan", "--dry-run"); check("back to the private server", c == 0 and "this PC as Player1" in o, o)
sys.argv = ["play.py", "servers"]; src = (APP / "play.py").read_text(encoding="utf-8").split("\ntry:\n    main()")[0]
g = {"__file__": str(APP / "play.py"), "__name__": "play"}; exec(compile(src, "play.py", "exec"), g)
p = g["profile_with"](KEY, "203.0.113.7:23600"); (APP / "out" / "profile-test").mkdir(exist_ok=True); (APP / "out" / "profile-test" / "knockout-city.profile").write_bytes(p)
own = (APP / "out/PPSA94050" / g["PROFILE"]).read_bytes(); a, b = own.splitlines(), p.splitlines()
check("only the start options line changes", len(a) == len(b) and [x for x, y in zip(a, b) if x != y] == [x for x in a if x.startswith(b"arguments")])
print("failures:", bad); sys.exit(bool(bad))
