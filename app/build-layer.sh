#!/bin/bash
# Builds layer/vulkan-1.c into out/layer/vulkan-1.dll, with every other export forwarded to winevulkan.dll.
set -e
. "$(dirname "$0")/env.sh"
B=$T/layer; rm -rf $B; mkdir -p $B/inc "$APP/out/layer"; cd $B
ln -s /usr/include/vulkan inc/vulkan; [ -d /usr/include/vk_video ] && ln -s /usr/include/vk_video inc/vk_video
tr -d '\r' < "$APP/layer/vulkan-1.c" > layer.c
tr -d '\r' < "$APP/port/koc_overlay.h" > inc/koc_overlay.h
python3 -I - "$APP/release/PPSA99995/win/wine/lib/wine/x86_64-windows/vulkan-1.dll" layer.c <<'EOP'
import re, struct, sys
b = open(sys.argv[1], "rb").read(); source = open(sys.argv[2]).read()
pe = struct.unpack_from("<I", b, 60)[0]; n, opt = struct.unpack_from("<H", b, pe + 6)[0], struct.unpack_from("<H", b, pe + 20)[0]
secs = [struct.unpack_from("<8sIIII", b, pe + 24 + opt + 40 * i) for i in range(n)]
at = lambda r: next(r - s[2] + s[4] for s in secs if s[2] <= r < s[2] + max(s[1], s[3]))
e = at(struct.unpack_from("<I", b, pe + 24 + 112)[0]); names, count = struct.unpack_from("<I", b, e + 32)[0], struct.unpack_from("<I", b, e + 24)[0]
text = lambda q: b[q:b.index(b"\0", q)].decode()
exports = [text(at(struct.unpack_from("<I", b, at(names) + 4 * i)[0])) for i in range(count)]
own = set(re.findall(r"^EXPORT .*?\b(vk\w+)\(", source, re.M))
assert own <= set(exports), own - set(exports)
open("layer.def", "w").write("LIBRARY vulkan-1.dll\nEXPORTS\n" + "".join(f"  {x}\n" if x in own else f"  {x} = winevulkan.{x}\n" for x in exports))
imports = re.findall(r"^IMPORT .*?WINAPI (\w+)\(", source, re.M)
open("kernel32.def", "w").write("LIBRARY kernel32.dll\nEXPORTS\n" + "".join(f"  {x}\n" for x in imports))
print(f"{len(exports)} exports, {len(own)} of them the layer's own")
EOP
llvm-dlltool -m i386:x86-64 -d kernel32.def -l kernel32.lib
clang --target=x86_64-pc-windows-msvc -std=c11 -O2 -Wall -Wextra -Werror -Wno-cast-function-type -ffreestanding -fno-stack-protector -mno-stack-arg-probe -fno-builtin -nostdlibinc -Iinc -c layer.c -o layer.obj
lld-link /dll /nologo /entry:entry /nodefaultlib /subsystem:windows /def:layer.def /noimplib /Brepro /out:vulkan-1.dll layer.obj kernel32.lib
python3 -I - vulkan-1.dll <<'EOP'
import struct, sys
# Wine loads a DLL as its own ("builtin") by this mark after the DOS header.
p = sys.argv[1]; b = bytearray(open(p, "rb").read()); mark = b"Wine builtin DLL\0"
assert struct.unpack_from("<I", b, 60)[0] >= 0x40 + len(mark), hex(struct.unpack_from("<I", b, 60)[0])
b[0x40:0x40 + len(mark)] = mark; open(p, "wb").write(b); print(p, len(b), "bytes, PE header at", hex(struct.unpack_from("<I", b, 60)[0]))
EOP
cp vulkan-1.dll "$APP/out/layer/vulkan-1.dll"; mkdir -p "$APP/layer/test/include"; cp -r /usr/include/vulkan "$APP/layer/test/include/"; [ -d /usr/include/vk_video ] && cp -r /usr/include/vk_video "$APP/layer/test/include/"
sha256sum "$APP/out/layer/vulkan-1.dll"
