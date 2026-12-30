#include "koc_qr_make.h"
#include <stdlib.h>
#include <string.h>

/* The versions whose words are one block: 3-M, 4-L, 5-L. bits: the correction level as the code names it. */
static const struct { int across, data, check, bits; } kinds[] = { { 29, 44, 26, 0 }, { 33, 80, 20, 1 }, { 37, 108, 26, 1 } };
static uint8_t power[512], logarithm[256];
static int n;
static uint64_t dark[KOC_QR_MAX], fixed[KOC_QR_MAX];

static void set(int r, int c, int on) { if (r < 0 || c < 0 || r >= n || c >= n) return; fixed[r] |= 1ull << c; if (on) dark[r] |= 1ull << c; else dark[r] &= ~(1ull << c); }
static int at(int r, int c) { return (int)(dark[r] >> c & 1); }
static uint8_t times(uint8_t a, uint8_t b) { return a && b ? power[logarithm[a] + logarithm[b]] : 0; }

static int masked(int mask, int r, int c)
{
    switch (mask) {
    case 0: return (r + c) % 2 == 0;
    case 1: return r % 2 == 0;
    case 2: return c % 3 == 0;
    case 3: return (r + c) % 3 == 0;
    case 4: return (r / 2 + c / 3) % 2 == 0;
    case 5: return r * c % 2 + r * c % 3 == 0;
    case 6: return (r * c % 2 + r * c % 3) % 2 == 0;
    default: return ((r + c) % 2 + r * c % 3) % 2 == 0;
    }
}

static void format(int level, int mask)
{
    int v = (level << 3 | mask) << 10, rest = v;
    for (int i = 14; i > 9; i--) if (rest >> i & 1) rest ^= 0x537 << (i - 10);
    v = (v | rest) ^ 0x5412;
    for (int k = 0; k < 15; k++) {
        static const int8_t line[15] = { 0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8 }, down[15] = { 8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0 };
        int on = v >> (14 - k) & 1;
        set(down[k], line[k], on);
        if (k < 7) set(n - 1 - k, 8, on); else set(8, n - 15 + k, on);
    }
    set(n - 8, 8, 1);
}

static void frame(void)
{
    static const int8_t corner[3][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 } };
    memset(dark, 0, sizeof(dark)); memset(fixed, 0, sizeof(fixed));
    for (int k = 0; k < 3; k++)
        for (int i = -1; i < 8; i++) for (int j = -1; j < 8; j++) {
            int in = i >= 0 && i < 7 && j >= 0 && j < 7;
            set(corner[k][0] * (n - 7) + i, corner[k][1] * (n - 7) + j, in && (i == 0 || i == 6 || j == 0 || j == 6 || (i > 1 && i < 5 && j > 1 && j < 5)));
        }
    for (int i = 8; i < n - 8; i++) { set(6, i, i % 2 == 0); set(i, 6, i % 2 == 0); }
    for (int i = -2; i < 3; i++) for (int j = -2; j < 3; j++) set(n - 7 + i, n - 7 + j, (abs(i) > abs(j) ? abs(i) : abs(j)) != 1);
}

static int penalty(void)
{
    int p = 0, count = 0, share;
    for (int turn = 0; turn < 2; turn++)
        for (int a = 0; a < n; a++) {
            int run = 0, last = 2; unsigned seen = 0;
            for (int b = 0; b < n; b++) {
                int v = turn ? at(b, a) : at(a, b);
                if (v == last) { if (++run == 5) p += 3; else if (run > 5) p++; } else { run = 1; last = v; }
                seen = (seen << 1 | (unsigned)v) & 0x7ff;
                if (b >= 10 && (seen == 0x5d0 || seen == 0x05d)) p += 40;
            }
        }
    for (int r = 0; r < n; r++) for (int c = 0; c < n; c++) {
        count += at(r, c);
        if (r + 1 < n && c + 1 < n && at(r, c) == at(r + 1, c) && at(r, c) == at(r, c + 1) && at(r, c) == at(r + 1, c + 1)) p += 3;
    }
    share = count * 100 / (n * n) - 50;
    return p + 10 * (abs(share) / 5);
}

int koc_qr_make(const char *text, uint64_t rows[KOC_QR_MAX])
{
    uint8_t words[134], maker[27] = { 1 }, rest[134];
    size_t length = strlen(text), used = 0;
    int kind = 0, best = -1, lowest = 0;

    while (kind < 3 && (int)length > kinds[kind].data - 2) kind++;
    if (kind == 3) return 0;
    const int data = kinds[kind].data, check = kinds[kind].check;
    n = kinds[kind].across;
    for (int i = 0, x = 1; i < 255; i++) { power[i] = power[i + 255] = (uint8_t)x; logarithm[x] = (uint8_t)i; x = x << 1 ^ (x & 128 ? 0x11d : 0); }

    /* 4 bits of kind, 8 of length, the text, 4 bits of end, then padding. */
    words[used++] = (uint8_t)(0x40 | length >> 4);
    for (size_t i = 0; i <= length; i++) { uint8_t before = i ? (uint8_t)text[i - 1] : (uint8_t)length; words[used++] = (uint8_t)(before << 4 | (i < length ? (uint8_t)text[i] >> 4 : 0)); }
    for (int pad = 0; (int)used < data; pad ^= 1) words[used++] = pad ? 0x11 : 0xec;
    for (int i = 0; i < check; i++) for (int j = i + 1; j; j--) maker[j] ^= times(maker[j - 1], power[i]);
    memcpy(rest, words, (size_t)data); memset(rest + data, 0, (size_t)check);
    for (int i = 0; i < data; i++) { uint8_t f = rest[i]; for (int j = 0; j <= check; j++) rest[i + j] ^= times(maker[j], f); }
    memcpy(words + data, rest + data, (size_t)check);

    for (int turn = 0; turn < 9; turn++) {              /* the eight masks, then the best again */
        int mask = turn < 8 ? turn : best, bit = 0, up = 1, score;
        frame(); format(kinds[kind].bits, mask);
        for (int c = n - 1; c > 0; c -= 2, up = !up) {
            if (c == 6) c--;
            for (int k = 0; k < n; k++) for (int side = 0; side < 2; side++) {
                int r = up ? n - 1 - k : k, x = c - side, on;
                if (fixed[r] >> x & 1) continue;
                on = bit < (data + check) * 8 ? words[bit / 8] >> (7 - bit % 8) & 1 : 0; bit++;
                if (on ^ masked(mask, r, x)) dark[r] |= 1ull << x; else dark[r] &= ~(1ull << x);
            }
        }
        if (turn < 8 && ((score = penalty()) < lowest || best < 0)) { lowest = score; best = mask; }
    }
    memcpy(rows, dark, sizeof(dark));
    return n;
}
