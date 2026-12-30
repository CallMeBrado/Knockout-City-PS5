"""Sends made-up game files to the import the way the page does, and the ways it shouldn't be done. In WSL as root: import-test.py TOOL PAGE"""
import http.client, json, os, shutil, socket, struct, subprocess, sys, tempfile, threading, time
tool, page = sys.argv[1:]; bad = 0; root = tempfile.mkdtemp(dir="/dev/shm")
def check(name, ok, more=""):
    global bad; bad += not ok; print(("ok   " if ok else "FAIL ") + name + ("" if ok else "\n" + str(more)[:1500]), flush=True)
def zipped(size, seed, tail=0):
    body = b"VZIP" + bytes((i * seed + (i >> 8)) & 255 for i in range(65536)) * (size // 65536 + 1); at = size - 98 - 300; body = bytearray(body[:size]); r = at + 300
    body[r:] = b"PK\6\6" + struct.pack("<QHHIIQQQQ", 44, 45, 45, 0, 0, 3, 3, 300 + tail, at) + b"PK\6\7" + struct.pack("<IQI", 0, r, 1) + b"PK\5\6" + struct.pack("<HHHHIIH", 0, 0, 3, 3, 300, 0xffffffff, 0); assert len(body) == size; return bytes(body)
exe = b"MZ" + bytes(range(256)) * 210000; shared = zipped(90_000_001, 3); gen2 = zipped(70_123_457, 5); GAME = [("KnockoutCity.exe", exe), ("data-shared.zip", shared), ("data-gen2.zip", gen2)]; ALL = sum(len(b) for _, b in GAME)
class Import:
    def __init__(self, where, drive=0):
        self.p = subprocess.Popen([tool, where, str(drive)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1); self.lines = []; self.first = json.loads(self.p.stdout.readline()); self.now = {}
        threading.Thread(target=self.read, daemon=True).start(); self.until(lambda s: s.get("port"))
    def read(self):
        for l in self.p.stdout: self.now = json.loads(l); self.lines.append(self.now)
    def until(self, test, seconds=6):
        end = time.time() + seconds
        while time.time() < end:
            if test(self.now): return True
            time.sleep(.02)
        return False
    def ask(self, method, path, body=None, headers={}):
        c = http.client.HTTPConnection("127.0.0.1", self.now["port"], timeout=30); c.request(method, path, body, headers); r = c.getresponse(); t = r.read(); c.close(); return r.status, json.loads(t) if t[:1] == b"{" else t, r
    def path(self, name, size, key=None, **q): return f"/file?key={key or self.now['key']}&name={name}&size={size}" + "".join(f"&{k if k != 'start' else 'from'}={v}" for k, v in q.items())
    def end(self): self.p.stdin.write("q"); self.p.stdin.flush(); self.p.wait(10); time.sleep(.1); return self.now
    def next(self): self.p.stdin.write("n"); self.p.stdin.flush(); time.sleep(1.2)
def drives(name, *mounts):
    r = f"{root}/{name}"; [os.makedirs(r + m) for m in ("/mnt", *mounts)]; return r
try:
    r = drives("a", "/mnt/ext1", "/data", "/mnt/usb0"); i = Import(r); n = i.now
    check("nothing there yet: the profile's place stays", i.first["found"] == 0 and i.first["exe"].startswith("Z:\\mnt\\ext1") and n["port"] >= 8080 and len(n["key"]) == 6 and [d[0] for d in i.first["drives"]] == ["M.2 drive", "the PS5's own storage", "USB drive"], (i.first, n))
    s, t, h = i.ask("GET", "/"); want = "\n".join(l.strip() for l in open(page, encoding="utf-8").read().split("\n") if l.strip()) + "\n"
    check("the page is served whole", s == 200 and t.decode() == want and "text/html" in h.headers["Content-Type"], (s, t[:200]))
    wrong = f"{(int(n['key']) + 1) % 1000000:06}"; size = len(exe)
    check("another code gets nothing", i.ask("GET", i.path("KnockoutCity.exe", size, wrong))[0] == 403 and i.ask("GET", f"/file?name=KnockoutCity.exe&size={size}")[0] == 403 and i.ask("PUT", i.path("KnockoutCity.exe", size, wrong, start=0), b"x" * 100)[0] == 403 and i.ask("GET", i.path("KnockoutCity.exe", size, n["key"] + "0"))[0] == 403)
    odd = ["../x", "KnockoutCityServer.exe", "data.zip", "data-shared.zip.part", "knockoutcity.exe", "", "a" * 60]
    check("only the game's three files", all(i.ask("GET", i.path(o, 5000))[0] == 400 for o in odd) and all(i.ask("GET", i.path("data-gen2.zip", z))[0] == 400 for z in ("1", "-5", "99999999999999", "5e9", "9" * 40)) and i.ask("POST", i.path("data-gen2.zip", 5000))[0] == 404 and i.ask("GET", "/etc/passwd")[0] == 404, "")
    check("and no folder outside the game's", sorted(os.listdir(r)) == ["data", "mnt"] and not os.path.exists(r + "/data/KnockoutCity"))
    idle = [socket.create_connection(("127.0.0.1", n["port"])) for _ in range(3)]; t0 = time.time(); s = i.ask("GET", i.path("KnockoutCity.exe", size)); t1 = time.time() - t0
    check("silent connections hold nobody up", s[:2] == (200, {**s[1], "have": 0, "done": False, "complete": False, "place": "M.2 drive"}) and s[1]["free"] > 0 and t1 < 1, (s, t1))
    many = [socket.create_connection(("127.0.0.1", n["port"])) for _ in range(20)]; check("nor do many", i.ask("GET", "/")[0] == 200); [c.close() for c in idle + many]
    for raw in (b"GET / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", b"\0" * 50 + b"\r\n\r\n", b"GET /" + b"a" * 9000, b"PUT / HTTP/1.1\r\nContent-Length: 99999999999999999999\r\n\r\n", b"GET / HTTP/1.1\r\nContent-Length: 5\r\n\r\n123456789"):
        c = socket.create_connection(("127.0.0.1", n["port"])); c.sendall(raw); c.settimeout(6)
        try: got = c.recv(200)
        except OSError: got = b""
        check("not HTTP it knows: refused", b" 400 " in got or got == b"", got); c.close()
    # a piece that breaks off, then the rest
    p = i.path("data-shared.zip", len(shared), start=0, before=0, all=ALL, n=2, of=3); c = socket.create_connection(("127.0.0.1", n["port"])); c.sendall(f"PUT {p} HTTP/1.1\r\nHost: x\r\nContent-Length: {64 << 20}\r\n\r\n".encode() + shared[:30_000_000]); time.sleep(.5); c.close()
    a = i.ask("GET", i.path("data-shared.zip", len(shared)))[1]; check("a broken connection keeps what arrived", a["have"] == 30_000_000, a)
    check("the TV shows how far it is", i.until(lambda x: x["received"] == 30_000_000) and i.now["active"] == 1 and i.now["file"] == "data-shared.zip" and i.now["part"] == 2 and i.now["total"] == ALL, i.now);
    s = i.ask("PUT", i.path("data-shared.zip", len(shared), start=0), b"y" * 1000); check("a piece from the wrong place: told the right one", s[0] == 409 and s[1]["have"] == 30_000_000, s)
    check("a piece past the end is refused", i.ask("PUT", i.path("data-shared.zip", len(shared), start=30_000_000), shared[30_000_000:] + b"z")[0] == 400)
    check("closing the app keeps it too", i.end().get("ended") == 1); i = Import(r); check("a new code each time, and it knows what is there", i.now["key"] != n["key"] and i.first["drives"][0][2] == 30_000_000, (i.first, i.now)); a = i.ask("GET", i.path("data-shared.zip", len(shared)))[1]; check("the last piece, up to 64 MB, comes again after opening again", a["have"] == 0, a)
    s = i.ask("GET", i.path("data-shared.zip", len(shared) + 5))[1]; check("another version starts anew", s["have"] == 0, s)
    def whole(i, name, data, before=0, piece=64 << 20):
        at = i.ask("GET", i.path(name, len(data)))[1]["have"]; s = None
        while at < len(data): s = i.ask("PUT", i.path(name, len(data), start=at, before=before, all=ALL, n=1, of=3), data[at:at + piece]); at += piece; assert s[0] == 200 or at >= len(data), s
        return s
    damaged = bytearray(shared); damaged[-50] ^= 1; s = whole(i, "data-shared.zip", bytes(damaged)); check("a damaged file isn't kept", s[0] == 422 and i.ask("GET", i.path("data-shared.zip", len(shared)))[1]["have"] == 0 and not os.path.exists(r + "/mnt/ext1/KnockoutCity/game/data-shared.zip"), s)
    s = [whole(i, *f) for f in GAME[:2]]; check("two of three isn't all", s[1][1]["done"] and not s[1][1]["complete"] and not i.now["complete"], s)
    s = whole(i, *GAME[2]); check("three is", s[1]["complete"] and i.until(lambda x: x.get("complete")), s)
    where = r + "/mnt/ext1/KnockoutCity/game"; check("byte for byte, and nothing left over", sorted(os.listdir(where)) == sorted(f for f, _ in GAME) and all(open(f"{where}/{f}", "rb").read() == b for f, b in GAME), os.listdir(where))
    s = i.ask("GET", i.path("data-gen2.zip", len(gen2)))[1]; check("what is there isn't sent twice", s["done"] and s["complete"]); check("it is found when it ends", i.end() == {"ended": 1, "found": 1}, i.now)
    os.rename(r + "/mnt/ext1/KnockoutCity", r + "/mnt/usb0/KnockoutCity"); i = Import(r); check("and on another drive too", i.first["found"] == 1 and i.first["applied"] == 1 and i.first["exe"].endswith("\\mnt\\usb0\\KnockoutCity\\game\\KnockoutCity.exe") and i.first["drives"][2][2] == ALL, i.first); i.end()
    os.truncate(r + "/mnt/usb0/KnockoutCity/game/data-gen2.zip", len(gen2) - 1); i = Import(r); check("a cut-off file isn't the game", i.first["found"] == 0 and i.first["applied"] == 0); i.end(); shutil.rmtree(r)
    # large files: the last piece of one the size of the real thing
    r = drives("b", "/data"); g = r + "/data/KnockoutCity/game"; os.makedirs(g); big = 13_219_789_379; at = big - (20 << 20); sure = at - (64 << 20); tail = bytes(64 << 20) + zipped(20 << 20, 7); f = bytearray(tail); f[-98 + 40:-98 + 56] = struct.pack("<QQ", 300, big - 98 - 300)
    with open(g + "/data-gen2.zip.part", "wb") as o: o.write(b"VZIP"); o.truncate(at)
    open(g + "/data-gen2.zip.size", "w").write(str(big)); i = Import(r); s = i.ask("GET", i.path("data-gen2.zip", big))[1]; i.ask("PUT", i.path("data-gen2.zip", big, start=sure), bytes(f[:64 << 20])); s2 = i.ask("PUT", i.path("data-gen2.zip", big, start=at), bytes(f[64 << 20:])); check("beyond 4 GB", s["have"] == sure and s2[1]["done"] and os.path.getsize(g + "/data-gen2.zip") == big and s2[1]["place"] == "the PS5's own storage", (s, s2)); i.end(); shutil.rmtree(r)
    # a full drive
    r = drives("c", "/mnt/usb0", "/data"); subprocess.run(["mount", "-t", "tmpfs", "-o", "size=40m", "none", r + "/mnt/usb0"], check=True)
    try:
        i = Import(r, 1); key = i.now["key"]; check("and the TV which drives are too small", [d[3] for d in i.first["drives"]] == [int(d[1] > 23.7e9) for d in i.first["drives"]] and i.first["drives"][1][3] == 0, i.first); s = i.ask("GET", i.path("data-shared.zip", len(shared)))[1]; check("the page hears how much room there is", s["free"] <= 40 << 20 and s["place"] == "USB drive", s)
        try: s = i.ask("PUT", i.path("data-shared.zip", len(shared), start=0), shared[:64 << 20])
        except OSError: s = None
        i.until(lambda x: x["bad"]); a = i.ask("GET", i.path("data-shared.zip", len(shared))); check("a full drive is said, on both", a[0] == 507 and "full" in a[1]["message"] and i.now["bad"] and "full" in i.now["message"], (s, a, i.now))
        i.next(); a = i.ask("GET", i.path("data-shared.zip", len(shared))); check("another drive, and it goes on", a[0] == 200 and a[1]["place"] == "the PS5's own storage" and not i.now["bad"] and i.now["key"] == key, (a, i.now)); i.end()
    finally: subprocess.run(["umount", r + "/mnt/usb0"])
finally: shutil.rmtree(root, ignore_errors=True)
print("failures:", bad); sys.exit(bool(bad))
