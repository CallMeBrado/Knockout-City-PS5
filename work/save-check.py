"""Fetches the game's own settings from the PS5 (read only) and prints a fingerprint of each.  -v shows local.save."""
import ftplib, hashlib, io, sys
from pathlib import Path
B = "/data/homebrew/PPSA94050/resources/prefixes/knockout-city/drive_c/users/prospero/AppData/Local/KnockoutCity/"
f = ftplib.FTP(); f.connect("172.30.0.212", 2121, 20); f.login(); keep = Path(__file__).parent / "saves"; keep.mkdir(exist_ok=True)
for name in ("save/local.save", "window-layout.json"):
    b = io.BytesIO(); f.retrbinary("RETR " + B + name, b.write); v = b.getvalue(); tag = hashlib.sha256(v).hexdigest()[:8]
    (keep / f"{tag}-{Path(name).name}").write_bytes(v); print(name, len(v), tag, f.sendcmd("MDTM " + B + name) if "MDTM" in sys.argv else "")
    if "-v" in sys.argv and name.endswith(".save"):
        for i in range(0, len(v), 32): print(f"{i:5} {v[i:i+32].hex(' ', 4)}  " + "".join(chr(c) if 32 <= c < 127 else "." for c in v[i:i+32]))
f.quit()
