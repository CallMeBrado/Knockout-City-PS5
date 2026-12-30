"""Asks Steam, without any account, whether Knockout City's files can be fetched anonymously. Standard library only.
Nothing personal is sent: the anonymous user is what Steam's own server tools use."""
import gzip, json, os, socket, ssl, struct, sys, urllib.request, base64
APP, DEPOT, MANIFEST = 2915930, 2915931, 2008125273549109062
def vi(n):
    o = b""
    while n > 127: o += bytes([n & 127 | 128]); n >>= 7
    return o + bytes([n])
def f(no, v):
    if isinstance(v, int): return vi(no << 3) + vi(v)
    v = v.encode() if isinstance(v, str) else v; return vi(no << 3 | 2) + vi(len(v)) + v
def fx(no, v): return vi(no << 3 | 1) + struct.pack("<Q", v)
def rd(b):
    i, out = 0, {}
    def r():
        nonlocal i; s = n = 0
        while True:
            c = b[i]; i += 1; n |= (c & 127) << s; s += 7
            if c < 128: return n
    while i < len(b):
        k = r(); t = k & 7
        if t == 0: v = r()
        elif t == 1: v = struct.unpack_from("<Q", b, i)[0]; i += 8
        elif t == 5: v = struct.unpack_from("<I", b, i)[0]; i += 4
        else: n = r(); v = b[i:i + n]; i += n
        out.setdefault(k >> 3, []).append(v)
    return out
class Steam:
    def __init__(self):
        j = json.load(urllib.request.urlopen("https://api.steampowered.com/ISteamDirectory/GetCMListForConnect/v1/?cellid=0&cmtype=websockets&maxcount=5", timeout=15))
        host, port = j["response"]["serverlist"][0]["endpoint"].split(":"); print("server", host, port)
        self.s = ssl.create_default_context().wrap_socket(socket.create_connection((host, int(port)), 15), server_hostname=host); self.b = b""
        self.s.sendall(f"GET /cmsocket/ HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {base64.b64encode(os.urandom(16)).decode()}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
        while b"\r\n\r\n" not in self.b: self.b += self.s.recv(4096)
        h, self.b = self.b.split(b"\r\n\r\n", 1); print(h.split(b"\r\n")[0].decode())
        self.steamid, self.session, self.job, self.queue = 1 << 56 | 10 << 52, 0, 0, []
    def send(self, emsg, body, name=None, job=None):
        head = fx(1, self.steamid) + (f(2, self.session) if self.session else b"") + (fx(10, job) if job else b"") + (f(12, name) if name else b"")
        m = struct.pack("<II", emsg | 0x80000000, len(head)) + head + body; mask = os.urandom(4)
        n = bytes([130, 128 | len(m)]) if len(m) < 126 else bytes([130, 254]) + struct.pack(">H", len(m))
        self.s.sendall(n + mask + bytes(c ^ mask[i & 3] for i, c in enumerate(m)))
    def need(self, n):
        while len(self.b) < n:
            d = self.s.recv(65536)
            if not d: raise EOFError
            self.b += d
        d, self.b = self.b[:n], self.b[n:]; return d
    def get(self):
        while not self.queue:
            a, n = self.need(2); n &= 127
            if n == 126: n, = struct.unpack(">H", self.need(2))
            elif n == 127: n, = struct.unpack(">Q", self.need(8))
            d = self.need(n)
            if a & 15 == 8: raise EOFError("closed")
            if a & 15 == 2: self.take(d)
        return self.queue.pop(0)
    def take(self, d):
        e, n = struct.unpack_from("<II", d); e &= 0x7FFFFFFF; h = rd(d[8:8 + n]) if n < len(d) else {}; b = d[8 + n:]
        if e == 1:
            m = rd(b); p = gzip.decompress(m[2][0]) if m.get(1, [0])[0] else m[2][0]; i = 0
            while i < len(p): k, = struct.unpack_from("<I", p, i); self.take(p[i + 4:i + 4 + k]); i += 4 + k
        else: self.queue.append((e, h, b))
    def wait(self, *emsgs):
        while True:
            e, h, b = self.get()
            if e in emsgs: return e, h, b
    def call(self, emsg, answer, body, name=None):
        self.job += 1; self.send(emsg, body, name, self.job)
        while True:
            e, h, b = self.wait(answer)
            if h.get(11, [0])[0] == self.job: return h, rd(b)
def ask(name, what):
    try: print(name, what())
    except TimeoutError: print(name, "no answer in 8 seconds")
if __name__ == "__main__":
    s = Steam(); s.s.settimeout(8)
    s.send(5514, f(1, 65580) + f(7, 20) + f(6, "english"))
    e, h, b = s.wait(751); r = rd(b); print("anonymous sign-in: result", r[1][0]); s.steamid, s.session = h[1][0], h[2][0]
    def licence(): r = s.call(5572, 5573, f(2, APP))[1]; return r.get(1), "given for apps", r.get(3)
    def key(): r = s.call(5438, 5439, f(1, DEPOT) + f(2, APP))[1]; return "result", r.get(1), "key given:", 3 in r
    def files(): h, r = s.call(151, 147, f(1, APP) + f(2, DEPOT) + f(3, MANIFEST) + f(4, "public"), "ContentServerDirectory.GetManifestRequestCode#1"); return "result", h.get(13), "code given:", bool(r.get(1, [0])[0])
    ask("file key:", key); ask("file list:", files); ask("free licence:", licence)
