#include "koc_unpack.h"
#include <immintrin.h>
#include <string.h>

/* The decoders as their authors publish them (third_party/), inside this file so nothing else sees their names. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#ifdef __clang__
#pragma GCC diagnostic ignored "-Weverything"
#endif
#include "third_party/zstd/zstddeclib.c"
#include "third_party/lzma/LzmaDec.c"
#pragma GCC diagnostic pop

static uint32_t le(const uint8_t *at, int bytes) { uint32_t v = 0; while (bytes--) v = v << 8 | at[bytes]; return v; }

/* ---- AES-256, with the processor's own instructions -------------------------------------------- */

#define KOC_AES __attribute__((target("aes,sse2")))

KOC_AES static __m128i spread(__m128i a, __m128i word)
{
    a = _mm_xor_si128(a, _mm_slli_si128(a, 4)); a = _mm_xor_si128(a, _mm_slli_si128(a, 4)); a = _mm_xor_si128(a, _mm_slli_si128(a, 4));
    return _mm_xor_si128(a, word);
}

KOC_AES void koc_key(KocKey *key, const uint8_t secret[32])
{
    __m128i k[15], a = _mm_loadu_si128((const __m128i *)secret), b = _mm_loadu_si128((const __m128i *)(secret + 16));
    k[0] = a; k[1] = b;
#define KOC_EVEN(n, rcon) k[n] = a = spread(a, _mm_shuffle_epi32(_mm_aeskeygenassist_si128(b, rcon), 0xff))
#define KOC_ODD(n) k[n] = b = spread(b, _mm_shuffle_epi32(_mm_aeskeygenassist_si128(a, 0), 0xaa))
    KOC_EVEN(2, 0x01); KOC_ODD(3); KOC_EVEN(4, 0x02); KOC_ODD(5); KOC_EVEN(6, 0x04); KOC_ODD(7); KOC_EVEN(8, 0x08); KOC_ODD(9);
    KOC_EVEN(10, 0x10); KOC_ODD(11); KOC_EVEN(12, 0x20); KOC_ODD(13); KOC_EVEN(14, 0x40);
    /* Kept the way decrypting uses them, last one first. */
    _mm_storeu_si128((__m128i *)key->round[0], k[14]);
    for (int i = 1; i < 14; i++) _mm_storeu_si128((__m128i *)key->round[i], _mm_aesimc_si128(k[14 - i]));
    _mm_storeu_si128((__m128i *)key->round[14], k[0]);
}

KOC_AES static void blocks(const KocKey *key, __m128i *b, int count)
{
    __m128i k = _mm_loadu_si128((const __m128i *)key->round[0]);
    for (int i = 0; i < count; i++) b[i] = _mm_xor_si128(b[i], k);
    for (int r = 1; r < 14; r++) { k = _mm_loadu_si128((const __m128i *)key->round[r]); for (int i = 0; i < count; i++) b[i] = _mm_aesdec_si128(b[i], k); }
    k = _mm_loadu_si128((const __m128i *)key->round[14]);
    for (int i = 0; i < count; i++) b[i] = _mm_aesdeclast_si128(b[i], k);
}

/* The chain, in place, eight blocks at a time. */
KOC_AES static void chain(const KocKey *key, __m128i before, uint8_t *data, size_t count)
{
    while (count) {
        int n = count < 8 ? (int)count : 8;
        __m128i in[8], out[8];
        for (int i = 0; i < n; i++) in[i] = out[i] = _mm_loadu_si128((const __m128i *)(data + 16 * i));
        blocks(key, out, n);
        for (int i = 0; i < n; i++) _mm_storeu_si128((__m128i *)(data + 16 * i), _mm_xor_si128(out[i], i ? in[i - 1] : before));
        before = in[n - 1]; data += 16 * n; count -= (size_t)n;
    }
}

KOC_AES long koc_decrypt(const KocKey *key, uint8_t *data, size_t size)
{
    __m128i first;
    uint8_t pad;
    if (size < 32 || size % 16) return -1;
    first = _mm_loadu_si128((const __m128i *)data);
    blocks(key, &first, 1);
    chain(key, first, data + 16, size / 16 - 1);
    pad = data[size - 1];
    if (!pad || pad > 16) return -1;
    for (int i = 1; i <= pad; i++) if (data[size - (size_t)i] != pad) return -1;
    return (long)(size - 16 - pad);
}

/* ---- SHA-1 --------------------------------------------------------------------------------------- */

static uint32_t turn(uint32_t v, int by) { return v << by | v >> (32 - by); }

static void sha1_block(uint32_t h[5], const uint8_t *p)
{
    uint32_t w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 80; i++) w[i] = turn(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
#define KOC_ROUNDS(from, to, mix, add) \
    for (int i = from; i < to; i++) { uint32_t t = turn(a, 5) + (mix) + e + add + w[i]; e = d; d = c; c = turn(b, 30); b = a; a = t; }
    KOC_ROUNDS(0, 20, (b & c) | (~b & d), 0x5a827999u)
    KOC_ROUNDS(20, 40, b ^ c ^ d, 0x6ed9eba1u)
    KOC_ROUNDS(40, 60, (b & c) | (b & d) | (c & d), 0x8f1bbcdcu)
    KOC_ROUNDS(60, 80, b ^ c ^ d, 0xca62c1d6u)
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

void koc_sha1(const void *data, size_t size, uint8_t out[20])
{
    uint32_t h[5] = { 0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u };
    const uint8_t *p = data;
    uint8_t last[128];
    size_t left = size, end;
    for (; left >= 64; p += 64, left -= 64) sha1_block(h, p);
    end = left < 56 ? 64 : 128;
    memset(last, 0, sizeof(last)); if (left) memcpy(last, p, left);
    last[left] = 0x80;
    for (int i = 0; i < 8; i++) last[end - 1 - (size_t)i] = (uint8_t)((uint64_t)size * 8 >> (8 * i));
    sha1_block(h, last); if (end == 128) sha1_block(h, last + 64);
    for (int i = 0; i < 20; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}

/* ---- unpacking ------------------------------------------------------------------------------------ */

typedef struct { ISzAlloc calls; uint8_t *at; size_t left; } Room;

static void *room_take(ISzAllocPtr p, size_t size)
{
    Room *room = (Room *)(uintptr_t)p; void *at = room->at;
    size = (size + 15) & ~(size_t)15;
    if (size > room->left) return NULL;
    room->at += size; room->left -= size; return at;
}

static void room_give(ISzAllocPtr p, void *at) { (void)p; (void)at; }

long koc_unzip(const uint8_t *in, size_t packed, uint8_t *out, size_t capacity)
{
    size_t at, size;
    if (packed < 30 || memcmp(in, "PK\3\4", 4)) return -1;
    at = 30 + le(in + 26, 2) + le(in + 28, 2);
    if (at >= packed) return -1;
    if (le(in + 8, 2) == 8) return koc_inflate(in + at, packed - at, out, capacity);   /* it knows its own end */
    size = le(in + 18, 4);
    if (le(in + 8, 2) || size > packed - at || size > capacity) return -1;
    memcpy(out, in + at, size); return (long)size;
}

long koc_gunzip(const uint8_t *in, size_t packed, uint8_t *out, size_t capacity)
{
    size_t at = 10;
    if (packed < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8) return -1;
    if (in[3] & 4) at += 2 + le(in + 10, 2);
    for (int bit = 8; bit <= 16; bit <<= 1) if (in[3] & bit) { while (at < packed && in[at]) at++; at++; }
    if (in[3] & 2) at += 2;
    return at < packed ? koc_inflate(in + at, packed - at, out, capacity) : -1;
}

size_t koc_unpack_room(void) { size_t zstd = ZSTD_estimateDCtxSize() + 64, lzma = 128 << 10; return zstd > lzma ? zstd : lzma; }

int koc_unpack(const uint8_t *in, size_t packed, uint8_t *out, size_t size, void *room, size_t room_size)
{
    if (packed > 23 && !memcmp(in, "VSZa", 4) && !memcmp(in + packed - 3, "zsv", 3)) {
        ZSTD_DCtx *z = le(in + packed - 11, 4) == size ? ZSTD_initStaticDCtx(room, room_size) : NULL;
        return z && ZSTD_decompressDCtx(z, out, size, in + 8, packed - 23) == size ? 0 : -1;
    }
    if (packed > 22 && !memcmp(in, "VZa", 3) && !memcmp(in + packed - 2, "zv", 2)) {
        Room memory = { { room_take, room_give }, room, room_size };
        SizeT made = size, used = packed - 22;
        ELzmaStatus status;
        return le(in + packed - 6, 4) == size && LzmaDecode(out, &made, in + 12, &used, in + 7, 5, LZMA_FINISH_ANY, &status, &memory.calls) == SZ_OK && made == size ? 0 : -1;
    }
    return koc_unzip(in, packed, out, size) == (long)size ? 0 : -1;
}

KOC_AES int koc_unpack_check(void)
{
    /* FIPS 197, C.3, and FIPS 180's two examples. */
    static const uint8_t plain[16] = { 0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff },
                         secret[16] = { 0x8e,0xa2,0xb7,0xca,0x51,0x67,0x45,0xbf,0xea,0xfc,0x49,0x90,0x4b,0x49,0x60,0x89 },
                         one[20] = { 0xa9,0x99,0x3e,0x36,0x47,0x06,0x81,0x6a,0xba,0x3e,0x25,0x71,0x78,0x50,0xc2,0x6c,0x9c,0xd0,0xd8,0x9d },
                         two[20] = { 0x84,0x98,0x3e,0x44,0x1c,0x3b,0xd2,0x6e,0xba,0xae,0x4a,0xa1,0xf9,0x51,0x29,0xe5,0xe5,0x46,0x70,0xf1 };
    uint8_t bytes[32], data[16 * 11], got[20];
    KocKey key;
    for (int i = 0; i < 32; i++) bytes[i] = (uint8_t)i;
    koc_key(&key, bytes);
    for (int i = 0; i < 11; i++) memcpy(data + 16 * i, secret, 16);
    chain(&key, _mm_setzero_si128(), data, 11);
    if (memcmp(data, plain, 16)) return 1;
    for (int i = 16; i < 16 * 11; i++) if (data[i] != (plain[i % 16] ^ secret[i % 16])) return 2;
    koc_sha1("abc", 3, got); if (memcmp(got, one, 20)) return 3;
    koc_sha1("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, got); if (memcmp(got, two, 20)) return 4;
    return 0;
}
