"""Writes koc_qr.h: the QR code of the sign-in page (version 3, level Q, so a quarter of it may be unreadable).
   python make-qr.py URL OUT.h      Then reads its own drawing back the long way round, as a phone would."""
import sys
URL, OUT = sys.argv[1], sys.argv[2]
N, DATA, EC, BLOCKS = 29, 34, 18, 2                                     # version 3-Q: 2 blocks of 17 + 18 codewords
EXP, LOG = [0] * 512, [0] * 256
x = 1
for i in range(255):
    EXP[i] = EXP[i + 255] = x; LOG[x] = i; x = x << 1 ^ (0x11d if x & 128 else 0)
mul = lambda a, b: EXP[LOG[a] + LOG[b]] if a and b else 0

def ec(data):
    gen = [1]
    for i in range(EC): gen = [a ^ b for a, b in zip(gen + [0], [0] + [mul(g, EXP[i]) for g in gen])]
    rest = list(data) + [0] * EC
    for i in range(len(data)):
        f = rest[i]
        for j, g in enumerate(gen): rest[i + j] ^= mul(g, f)
    return rest[-EC:]

raw = URL.encode("ascii"); assert len(raw) <= 32
bits = "0100" + f"{len(raw):08b}" + "".join(f"{b:08b}" for b in raw) + "0000"
bits = bits[:DATA * 8]; bits += "0" * (-len(bits) % 8)
words = [int(bits[i:i + 8], 2) for i in range(0, len(bits), 8)]
words += [0xEC, 0x11] * DATA; words = words[:DATA]
blocks = [words[:17], words[17:]]; codes = [ec(b) for b in blocks]
stream = [b[i] for i in range(17) for b in blocks] + [c[i] for i in range(EC) for c in codes]

def frame():
    m = [[None] * N for _ in range(N)]
    for r, c in ((0, 0), (0, N - 7), (N - 7, 0)):
        for i in range(-1, 8):
            for j in range(-1, 8):
                if 0 <= r + i < N and 0 <= c + j < N:
                    m[r + i][c + j] = int(0 <= i < 7 and 0 <= j < 7 and (i in (0, 6) or j in (0, 6) or (2 <= i <= 4 and 2 <= j <= 4)))
    for i in range(8, N - 8): m[6][i] = m[i][6] = int(i % 2 == 0)
    for i in range(-2, 3):
        for j in range(-2, 3): m[22 + i][22 + j] = int(max(abs(i), abs(j)) != 1)
    m[N - 8][8] = 1
    return m

FORMAT = [(8, i) for i in (0, 1, 2, 3, 4, 5, 7, 8)] + [(i, 8) for i in (7, 5, 4, 3, 2, 1, 0)]     # first copy, bit 14 first
FORMAT2 = [(N - 1 - i, 8) for i in range(7)] + [(8, N - 8 + i) for i in range(8)]
MASKS = [lambda r, c: (r + c) % 2 == 0, lambda r, c: r % 2 == 0, lambda r, c: c % 3 == 0, lambda r, c: (r + c) % 3 == 0,
         lambda r, c: (r // 2 + c // 3) % 2 == 0, lambda r, c: r * c % 2 + r * c % 3 == 0,
         lambda r, c: (r * c % 2 + r * c % 3) % 2 == 0, lambda r, c: ((r + c) % 2 + r * c % 3) % 2 == 0]

def path(m):
    up, c = True, N - 1
    while c > 0:
        if c == 6: c -= 1
        for r in (range(N - 1, -1, -1) if up else range(N)):
            for k in (c, c - 1):
                if m[r][k] is None: yield r, k
        up, c = not up, c - 2

def format_bits(mask):
    v = (0b11 << 3 | mask) << 10; r = v
    for i in range(14, 9, -1):
        if r >> i & 1: r ^= 0b10100110111 << (i - 10)
    return (v | r) ^ 0b101010000010010

def draw(mask):
    m = frame(); f = format_bits(mask)
    for k, (r, c) in enumerate(FORMAT): m[r][c] = f >> (14 - k) & 1
    for k, (r, c) in enumerate(FORMAT2): m[r][c] = f >> (14 - k) & 1
    m[N - 8][8] = 1
    bits = "".join(f"{b:08b}" for b in stream) + "0" * 7
    for (r, c), b in zip(list(path(m)), bits): m[r][c] = int(b) ^ int(MASKS[mask](r, c))
    return m

def penalty(m):
    p = 0; lines = m + [list(c) for c in zip(*m)]
    for l in lines:
        run = 1
        for a, b in zip(l, l[1:] + [2]):
            if a == b: run += 1
            else: p += run - 2 if run >= 5 else 0; run = 1
        s = "".join(map(str, l)); p += 40 * sum(s[i:i + 11] in ("10111010000", "00001011101") for i in range(N - 10))
    p += 3 * sum(m[r][c] == m[r + 1][c] == m[r][c + 1] == m[r + 1][c + 1] for r in range(N - 1) for c in range(N - 1))
    return p + 10 * int(abs(sum(map(sum, m)) * 100 / N / N - 50) // 5)

best = min((draw(k) for k in range(8)), key=penalty)

# Read it back: the format from both copies, the mask off, the blocks apart, every checksum zero, then the text.
got = [int("".join(str(best[r][c]) for r, c in f), 2) for f in (FORMAT, FORMAT2)]
assert got[0] == got[1]; plain = got[0] ^ 0b101010000010010; assert plain >> 13 == 0b11
mask = plain >> 10 & 7; assert format_bits(mask) == got[0]
blank = frame()
for r, c in FORMAT + FORMAT2: blank[r][c] = 0
read = [best[r][c] ^ int(MASKS[mask](r, c)) for r, c in path(blank)]
seen = [int("".join(map(str, read[i * 8:i * 8 + 8])), 2) for i in range(70)]
for b in range(BLOCKS):
    whole = [seen[b + 2 * i] for i in range(17)] + [seen[34 + b + 2 * i] for i in range(EC)]
    for k in range(EC):
        s = 0
        for w in whole: s = mul(s, EXP[k]) ^ w
        assert s == 0
line = "".join(f"{seen[b + 2 * i]:08b}" for b in range(BLOCKS) for i in range(17))
assert line[:4] == "0100"; size = int(line[4:12], 2)
assert bytes(int(line[12 + 8 * i:20 + 8 * i], 2) for i in range(size)) == raw

rows = [sum(v << (N - 1 - c) for c, v in enumerate(r)) for r in best]
open(OUT, "w", newline="\n").write(f"/* Made by make-qr.py: {URL} */\nenum {{ KOC_QR = {N} }};\nstatic const unsigned int koc_qr[KOC_QR] = {{\n    "
                                   + ", ".join(f"0x{r:08x}" for r in rows) + "\n};\n")
print("QR code:", N, "squares, mask", mask, "- reads back as", raw.decode())
