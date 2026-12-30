"""The secure client against servers of our own: right and wrong certificates, and answers whole and broken. In WSL."""
import http.server, json, os, socket, ssl, subprocess, sys, tempfile, threading, time
tool, bad, posts = sys.argv[1], 0, []
def check(name, ok, more=""):
    global bad; bad += not ok; print(("ok   " if ok else "FAIL ") + name + ("" if ok else f"   {more!r}"))
t = tempfile.mkdtemp(); os.chdir(t)
def ossl(*a): subprocess.run(["openssl", *a], check=True, capture_output=True)
def certificate(name, host, days=("-days", "30"), ca="ca"):
    open(name + ".ext", "w").write(f"subjectAltName=DNS:{host}\nextendedKeyUsage=serverAuth\nbasicConstraints=CA:FALSE\n")
    ossl("req", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-keyout", name + ".key", "-out", name + ".csr", "-subj", "/CN=" + host)
    ossl("x509", "-req", "-in", name + ".csr", "-CA", ca + ".pem", "-CAkey", ca + ".key", "-CAcreateserial", "-out", name + ".pem", "-extfile", name + ".ext", *days)
for ca in ("ca", "other"): ossl("req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes", "-keyout", ca + ".key", "-out", ca + ".pem", "-subj", "/CN=Test " + ca, "-days", "30", "-addext", "basicConstraints=critical,CA:TRUE")
certificate("good", "api.kocity.cc"); certificate("wrong", "example.com"); certificate("stranger", "api.kocity.cc", ca="other")
certificate("old", "api.kocity.cc", ("-not_before", "20240101000000Z", "-not_after", "20240201000000Z"))
answers = {}
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def go(self, body):
        code, data, how = answers.get(self.path, (404, b"{}", ""))
        self.close_connection = True
        if how == "raw": self.wfile.write(data); return
        self.send_response(code); self.send_header("Content-Type", "application/json")
        if how == "chunked":
            self.send_header("Transfer-Encoding", "chunked"); self.end_headers()
            for i in range(0, len(data), 7): self.wfile.write(b"%x\r\n%s\r\n" % (len(data[i:i + 7]), data[i:i + 7]))
            self.wfile.write(b"0\r\n\r\n"); return
        self.send_header("Content-Length", str(len(data) + (50 if how == "cut" else 0))); self.end_headers()
        if how == "slow": time.sleep(3)
        self.wfile.write(data)
    def do_GET(self): self.go(None)
    def do_POST(self): b = self.rfile.read(int(self.headers["Content-Length"])); posts.append((self.path, json.loads(b))); self.go(b)
def serve(name):
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H); s.handle_error = lambda *a: None
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(name + ".pem", name + ".key")
    s.socket = c.wrap_socket(s.socket, server_side=True, do_handshake_on_connect=False); threading.Thread(target=s.serve_forever, daemon=True).start(); return s.server_port
port = {n: serve(n) for n in ("good", "wrong", "stranger", "old")}
def run(what, server="good", roots="ca.pem", **env):
    e = {**os.environ, **env}
    if server: e["KOC_TEST_PORT"] = str(port.get(server, server))
    return subprocess.run([tool, roots, what], env=e, capture_output=True, text=True, timeout=30).stdout.strip()
servers = json.dumps([{"name": "TCNS", "ip": "203.0.113.7:23600", "region": "NA", "status": "online", "players": 7, "maxPlayers": 100, "extra": {"a": [1, {"name": "x"}]}},
                      {"name": "Caf\u00e9 \"1\"", "ip": "example.org:23600", "region": "EU", "status": "offline"}, {"name": "Evil", "ip": "1.2.3.4:1 -x"}, {"ip": "1.2.3.4:5"}]).encode()
want = "servers 0 count 2 [TCNS|NA|203.0.113.7:23600|7/100|1] [Caf\u00e9 \"1\"|EU|example.org:23600|0/0|0]"
answers["/stats/servers"] = (200, servers, ""); check("list of servers, odd ones left out", run("servers") == want, run("servers"))
answers["/stats/servers"] = (200, servers, "chunked"); check("the same in pieces (chunked)", run("servers") == want, run("servers"))
answers["/stats/servers"] = (200, servers, "cut"); check("an answer cut short is not used", run("servers") == "servers -6 count 0", run("servers"))
answers["/stats/servers"] = (200, servers[:-9], ""); check("broken JSON is not used", run("servers") == "servers 3 count 0", run("servers"))
answers["/stats/servers"] = (200, b"[" * 5000, ""); check("very deep JSON is not used", run("servers") == "servers 3 count 0", run("servers"))
answers["/stats/servers"] = (200, b"[]", ""); check("no servers", run("servers") == "servers 0 count 0", run("servers"))
answers["/stats/servers"] = (200, b"SSH-2.0-x\r\n\r\n", "raw"); check("not HTTP", run("servers") == "servers -6 count 0", run("servers"))
answers["/stats/servers"] = (503, b"<html>", ""); check("the service is down", run("servers") == "servers 3 count 0", run("servers"))
answers["/big"] = (200, b"x" * 300000, ""); check("too long an answer", run("/big").startswith("get -6"), run("/big"))
answers["/slow"] = (200, b"{}", "slow"); check("too slow an answer", run("/slow", KOC_TEST_WAIT="1000").startswith("get -4"), run("/slow", KOC_TEST_WAIT="1000"))
answers["/auth/login/"] = (200, b'{"authToken":"T0ken","username":"Someone"}', ""); check("signing in", run("login") == "login 0 name Someone token 5 message" and posts[-1] == ("/auth/login/", {"code": "123456"}), posts[-1:])
answers["/auth/login/"] = (400, b'{"type":"no_account_found","message":"none"}', ""); check("signed in but no player yet", run("login").startswith("login 1 "), run("login"))
answers["/auth/login/"] = (400, b'{"type":"invalid_code","message":"Bad code"}', ""); check("a wrong code", run("login").startswith("login 2 ") and run("login").endswith("Bad code"), run("login"))
answers["/auth/register/"] = (200, b'{"authToken":"T","username":"New_Player"}', ""); check("a new player", run("register").startswith("register 0 name New_Player") and posts[-1] == ("/auth/register/", {"username": "New_Player", "code": "123456"}), posts[-1:])
answers["/auth/getkey/"] = (200, b'{"authkey":"K_ey-1."}', ""); check("a key for the server", run("key") == "key 0 K_ey-1." and posts[-1] == ("/auth/getkey/", {"username": "TestPlayer", "authToken": "made-up-login", "server": "203.0.113.7:23600"}), posts[-1:])
answers["/auth/getkey/"] = (200, b'{"authkey":"a -backend=1.1.1.1:1"}', ""); check("an odd key is refused", run("key") == "key 3", run("key"))
answers["/auth/getkey/"] = (401, b'{}', ""); check("an ended login", run("key") == "key 2", run("key"))
count = len(posts)
for name, why in (("wrong", "another site's certificate"), ("stranger", "an unknown authority"), ("old", "an expired certificate")): check(f"{why}: refused", run("key", name) == "key -5", run("key", name))
check("our own server against the app's real list: refused", run("key", "good", "-") == "key -5", run("key", "good", "-"))
check("and none of those ever saw the login", len(posts) == count, posts[count:])
quiet = socket.socket(); quiet.bind(("127.0.0.1", 0)); quiet.listen(); check("a server that says nothing", run("key", quiet.getsockname()[1], KOC_TEST_WAIT="700") == "key -4", run("key", quiet.getsockname()[1], KOC_TEST_WAIT="700"))
free = socket.socket(); free.bind(("127.0.0.1", 0)); p = free.getsockname()[1]; free.close(); check("nobody there", run("key", p) == "key -3", run("key", p))
live = subprocess.run([tool, "-", "servers", "x"], capture_output=True, text=True, timeout=40).stdout; check("the real Pirate Radio, with the app's own list of authorities", live.startswith("servers 0 count ") and "TCNS" in live, live); print("     " + live.strip().replace("\n", "\n     "))
print("failures:", bad); sys.exit(bool(bad))
