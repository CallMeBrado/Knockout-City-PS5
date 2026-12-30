"""Writes koc_gnutls.h: where the functions the start screen uses are inside the app's own libgnutls.prx.
   python make-gnutls.py libgnutls.prx koc_net.c OUT.h"""
import re, struct, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from prx import Prx, nid
p = Prx(sys.argv[1]); d = dict(reversed(p.dynamic))
strings, symbols, exports = p.read(d[5], d[10]), p.read(d[6], d[0x6100003F]), {}
for i in range(0, len(symbols), 24):
    name, info, _, _, value, size = struct.unpack_from("<IBBHQQ", symbols, i)
    if value: exports[strings[name:strings.index(b"\0", name)].decode().split("#")[0]] = (value, size, info & 15)
needed = re.findall(r'\{ "(gnutls_\w+)", &tls\.', Path(sys.argv[2]).read_text())
assert len(needed) == 18, len(needed)
text_end = len(p.image[0][1]); found = {}
for name in needed:
    at, size, kind = exports[nid(name)]
    assert kind == 2 and 0 < at < text_end and size, (name, at, size, kind)
    found[name] = at
# The module's own table of names, whose addresses are filled in when it is loaded: both must say the same.
moves = {}
rela = p.read(d[7], d[8])
for i in range(0, len(rela), 24):
    at, info, add = struct.unpack_from("<QQq", rela, i)
    if info & 0xFFFFFFFF == 8: moves[at] = add
named, tables = {}, 0
for base, data in p.image:
    for m in re.finditer(b"PRXDESC1", data):
        version, count = struct.unpack_from("<II", data, m.start() + 8)
        if version != 1 or not 0 < count <= 4096: continue
        tables += 1
        for i in range(count):
            entry = base + m.start() + 16 + 16 * i
            text = next(da[moves[entry] - b:] for b, da in p.image if b <= moves[entry] < b + len(da))
            named[text[:text.index(b"\0")].decode()] = moves[entry + 8]
assert tables == 1 and "module_start" in named, (tables, len(named))
same = [n for n in needed if n in named]
assert len(same) >= 5 and all(named[n] == found[n] for n in same), same
with open(sys.argv[3], "w", newline="\n") as f:
    f.write("/* Made by make-gnutls.py from the app's libgnutls.prx: each function's distance from the module's start. */\n#include <stdint.h>\n")
    f.write(f"enum {{ KOC_GNUTLS_NAMED = {len(same)} }};      /* of these, how many the module's own table names */\n")
    f.write("static const struct { const char *name; uint32_t at; } koc_gnutls[] = {\n" + "".join(f'    {{ "{n}", 0x{a:x} }},\n' for n, a in found.items()) + "};\n")
print(f"{len(found)} functions, {len(same)} of them in the module's own table, which agrees")
