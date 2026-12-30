"""Reads the QR maker's codes back from the picture, as a phone does: format, mask, words, checksums, text."""
import random, subprocess, sys
tool = sys.argv[1]; EXP, LOG = [0] * 512, [0] * 256; x = 1
for i in range(255): EXP[i] = EXP[i + 255] = x; LOG[x] = i; x = x << 1 ^ (0x11d if x & 128 else 0)
KIND = {(29, 0): (44, 26), (33, 1): (80, 20), (37, 1): (108, 26)}
M = [lambda r, c: (r + c) % 2 == 0, lambda r, c: r % 2 == 0, lambda r, c: c % 3 == 0, lambda r, c: (r + c) % 3 == 0, lambda r, c: (r // 2 + c // 3) % 2 == 0,
     lambda r, c: r * c % 2 + r * c % 3 == 0, lambda r, c: (r * c % 2 + r * c % 3) % 2 == 0, lambda r, c: ((r + c) % 2 + r * c % 3) % 2 == 0]
def read(m):
    n = len(m); assert all(len(l) == n for l in m)
    a = [(8, i) for i in (0, 1, 2, 3, 4, 5, 7, 8)] + [(i, 8) for i in (7, 5, 4, 3, 2, 1, 0)]; b = [(n - 1 - i, 8) for i in range(7)] + [(8, n - 8 + i) for i in range(8)]
    fa, fb = (int("".join(m[r][c] for r, c in f), 2) for f in (a, b)); assert fa == fb; p = fa ^ 0x5412; v = p
    for i in range(14, 9, -1): v ^= 0x537 << (i - 10) if v >> i & 1 else 0
    assert v == 0, "format checksum"; level, mask = p >> 13, p >> 10 & 7; data, check = KIND[n, level]
    skip = lambda r, c: (r < 9 and c < 9) or (r < 9 and c > n - 9) or (r > n - 9 and c < 9) or r == 6 or c == 6 or (abs(r - n + 7) < 3 and abs(c - n + 7) < 3)
    for k in range(8, n - 8): assert m[6][k] == m[k][6] == "10"[k % 2]
    finder = ["1111111", "1000001", "1011101", "1011101", "1011101", "1000001", "1111111"]
    for r, c in ((0, 0), (0, n - 7), (n - 7, 0)): assert [m[r + i][c:c + 7] for i in range(7)] == finder
    bits, c, up = "", n - 1, True
    while c > 0:
        c -= c == 6
        for r in (range(n - 1, -1, -1) if up else range(n)):
            for k in (c, c - 1):
                if not skip(r, k): bits += str(int(m[r][k]) ^ M[mask](r, k))
        c -= 2; up = not up
    w = [int(bits[i:i + 8], 2) for i in range(0, (data + check) * 8, 8)]; assert len(bits) - 8 * (data + check) == 7
    for s in range(check):
        t = 0
        for b in w: t = (EXP[LOG[t] + s] if t else 0) ^ b
        assert t == 0, "checksum"
    s = "".join(f"{b:08b}" for b in w[:data]); assert s[:4] == "0100"; k = int(s[4:12], 2); return bytes(int(s[12 + 8 * i:20 + 8 * i], 2) for i in range(k)).decode()
random.seed(5); texts = ["http://172.30.0.212:8080/?key=012345", "https://s.team/q/1/9223372036854775807", "x", "a" * 42, "a" * 43, "b" * 78, "b" * 79, "c" * 106] + ["".join(chr(random.randint(33, 126)) for _ in range(random.randint(1, 106))) for _ in range(300)]
out = subprocess.run([tool, *texts, "d" * 107], capture_output=True, text=True, check=True).stdout.split("\n"); i = 0
for t in texts: n = int(out[i]); assert read(out[i + 1:i + 1 + n]) == t, t; i += 1 + n
assert out[i] == "0"; print(f"ok   {len(texts)} QR codes read back, one too long refused")
