#!/usr/bin/env python3
"""Packs out/PPSA94050 into out/release: PPSA94050-<version>.zip, with the PPSA94050 folder at its top as RecompStore
and /data/homebrew want it, and SHA256SUMS. The version is port/koc_port.h's.

  python make-release.py
"""
import hashlib, re, sys, zipfile
from pathlib import Path
HERE = Path(__file__).resolve().parent; TITLE = "PPSA94050"; APP, OUT = HERE / "out" / TITLE, HERE / "out" / "release"
version = re.search(r'KOC_VERSION "([\d.]+)"', (HERE / "port" / "koc_port.h").read_text(encoding="utf-8"))[1]
if version.encode() not in (APP / "eboot.bin").read_bytes(): sys.exit(f"eboot.bin isn't version {version}: build it first.")
# Nothing of the game, a player or a console may be in it.
PRIVATE = re.compile(r"(?i)knockoutcity\.exe|data-(shared|gen2)\.zip|koc-(account|choices|start)|install-id|hz\.json|\.(log|dmp|save)$")
files = sorted(APP.rglob("*"), key=lambda p: p.relative_to(APP).as_posix())
bad = [p.name for p in files if PRIVATE.search(p.name)]
if bad: sys.exit(f"These don't belong in a release: {bad}")
OUT.mkdir(parents=True, exist_ok=True); target = OUT / f"{TITLE}-{version}.zip"
with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for p in [APP, *files]:
        name = f"{TITLE}/{p.relative_to(APP).as_posix()}".removesuffix("/.") + ("/" if p.is_dir() else "")
        info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0)); info.create_system = 3; info.compress_type = zipfile.ZIP_DEFLATED
        program = p.suffix in (".bin", ".prx", ".elf")          # the console only starts programs marked as such
        info.external_attr = (0o40755 << 16 | 16) if p.is_dir() else (0o100755 if program else 0o100644) << 16
        z.writestr(info, b"" if p.is_dir() else p.read_bytes())
with zipfile.ZipFile(target) as z:                              # read back, against the folder
    assert z.testzip() is None
    packed = {i.filename[len(TITLE) + 1:]: i for i in z.infolist() if not i.is_dir()}
    assert set(packed) == {p.relative_to(APP).as_posix() for p in files if p.is_file()}
    for name, info in packed.items(): assert z.read(info) == (APP / name).read_bytes(), name
digest = hashlib.sha256(target.read_bytes()).hexdigest()
(OUT / "SHA256SUMS").write_text(f"{digest}  {target.name}\n", newline="\n")
print(f"{target}: {target.stat().st_size / 1e6:.0f} MB, {len(packed)} files\n{digest}")
