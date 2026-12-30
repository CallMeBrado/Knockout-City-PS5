"""Reads a PS5 module (.prx) the app ships: what it exports and where, and what it needs from others."""
import base64, hashlib, struct
SALT = bytes.fromhex("518D64A635DED8C1E6B039B1C3E55230")
def nid(name): return base64.b64encode(hashlib.sha1(name.encode() + SALT).digest()[:8][::-1]).decode().rstrip("=").replace("/", "-")
class Prx:
    def __init__(self, path):
        d = open(path, "rb").read(); count, = struct.unpack_from("<H", d, 0x18); elf = 0x20 + 32 * count
        assert d[elf:elf + 4] == b"\x7fELF", "no ELF header behind the segment table"
        off, = struct.unpack_from("<Q", d, elf + 32); n, = struct.unpack_from("<H", d, elf + 56)
        self.heads = [struct.unpack_from("<IIQQQQQQ", d, elf + off + 56 * i) for i in range(n)]
        parts = {}
        for i in range(count):
            flags, at, size, _ = struct.unpack_from("<QQQQ", d, 0x20 + 32 * i)
            if flags & 0x800: parts[flags >> 20 & 0xfff] = d[at:at + size]
        self.parts = parts
        self.image = [(h[3], parts[i]) for i, h in enumerate(self.heads) if i in parts]
        dyn = next(h for h in self.heads if h[0] == 2)
        table = self.read(dyn[3], dyn[5]) or d[self.offset(d, dyn):][:dyn[5]]
        self.dynamic = [struct.unpack_from("<QQ", table, i) for i in range(0, len(table) - 15, 16)]
    def offset(self, d, dyn): return len(d) - (max(h[2] + h[5] for h in self.heads) - dyn[2])
    def read(self, va, size):
        for base, data in self.image:
            if base <= va and va + size <= base + len(data): return data[va - base:va - base + size]
        return None
