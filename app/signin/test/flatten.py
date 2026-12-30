"""Turns the app's libgnutls.prx into something console.c can put in memory on a PC. python3 flatten.py IN.prx OUT NAMES.so..."""
import struct, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from prx import Prx, nid
p = Prx(sys.argv[1]); d = dict(reversed(p.dynamic)); strings, symbols = p.read(d[5], d[10]), p.read(d[6], d[0x6100003F])
names = {}
for library in sys.argv[3:]:
    for line in subprocess.run(["nm", "-D", library], capture_output=True, text=True, check=True).stdout.splitlines():
        n = line.split()[-1].split("@")[0]; names[nid(n)] = n
loads = [(h[3], h[6], h[1], p.parts[i]) for i, h in enumerate(p.heads) if h[0] == 1 and h[1]]
out = [struct.pack("<I", len(loads))]
for va, size, flags, data in loads: out.append(struct.pack("<QQII", va, size, flags, len(data)) + data)
moves, rela = [], p.read(d[7], d[8])
for i in range(0, len(rela), 24):
    at, info, add = struct.unpack_from("<QQq", rela, i); kind = info & 0xFFFFFFFF; name = b""
    if kind != 8:
        n, _, _, _, value, _ = struct.unpack_from("<IBBHQQ", symbols, 24 * (info >> 32))
        if value: add += value
        else: name = names[strings[n:strings.index(b"\0", n)].decode().split("#")[0]].encode()
    moves.append(struct.pack("<Qq40s", at, add, name))
out.append(struct.pack("<I", len(moves)) + b"".join(moves)); open(sys.argv[2], "wb").write(b"".join(out))
