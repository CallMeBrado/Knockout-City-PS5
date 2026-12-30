#include "koc_splash.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

enum { W = KOC_SPLASH_WIDTH, H = KOC_SPLASH_HEIGHT, RING_X = 1796, RING_Y = 956, RING = 30, DOT = 5 };

static uint32_t number(const uint8_t *at) { return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | at[3]; }

/* QOI (https://qoiformat.org), written by title/make-art.py. */
static int decode(const uint8_t *in, size_t size, uint32_t *out)
{
    uint8_t seen[64][4], c[4] = { 0, 0, 0, 255 };
    size_t at = 14, end = size - 8;
    int again = 0;

    if (size < 22 || memcmp(in, "qoif", 4) || number(in + 4) != W || number(in + 8) != H) return -1;
    memset(seen, 0, sizeof(seen));
    for (size_t i = 0; i < (size_t)W * H; i++) {
        if (again) again--;
        else {
            uint8_t b;
            if (at >= end) return -1;
            b = in[at++];
            if (b == 0xfe) { if (end - at < 3) return -1; memcpy(c, in + at, 3); at += 3; }
            else if (b == 0xff) { if (end - at < 4) return -1; memcpy(c, in + at, 4); at += 4; }
            else if (b >> 6 == 0) memcpy(c, seen[b], 4);
            else if (b >> 6 == 1) { c[0] = (uint8_t)(c[0] + (b >> 4 & 3) - 2); c[1] = (uint8_t)(c[1] + (b >> 2 & 3) - 2); c[2] = (uint8_t)(c[2] + (b & 3) - 2); }
            else if (b >> 6 == 2) {
                int green = (b & 63) - 32, more;
                if (at >= end) return -1;
                more = in[at++];
                c[0] = (uint8_t)(c[0] + green - 8 + (more >> 4)); c[1] = (uint8_t)(c[1] + green); c[2] = (uint8_t)(c[2] + green - 8 + (more & 15));
            } else again = b & 63;
            memcpy(seen[(c[0] * 3 + c[1] * 5 + c[2] * 7 + c[3] * 11) & 63], c, 4);
        }
        out[i] = 0xff000000u | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
    }
    return 0;
}

/* The picture and, after it, the frame that is shown. */
static uint32_t *load(const char *folder)
{
    const size_t bytes = (size_t)W * H * 4;
    char path[256]; struct stat info; uint32_t *pixels = NULL; uint8_t *data; int file;

    snprintf(path, sizeof(path), "%s/splash.qoi", folder);
    if ((file = open(path, O_RDONLY)) < 0) return NULL;
    if (!fstat(file, &info) && info.st_size > 22 && info.st_size < 16 << 20) {
        const size_t size = (size_t)info.st_size; size_t have = 0; ssize_t got;
        data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (data != MAP_FAILED) {
            while (have < size && (got = read(file, data + have, size - have)) > 0) have += (size_t)got;
            pixels = mmap(NULL, 2 * bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
            if (pixels == MAP_FAILED) pixels = NULL;
            else if (have != size || decode(data, size, pixels)) { munmap(pixels, 2 * bytes); pixels = NULL; }
            munmap(data, size);
        }
    }
    close(file);
    return pixels;
}

static uint32_t shade(uint32_t c, uint32_t level) { return 0xff000000u | ((c & 0xff00ffu) * level >> 8 & 0xff00ffu) | ((c & 0xff00u) * level >> 8 & 0xff00u); }

const uint32_t *koc_splash(const char *folder, uint64_t ms, uint32_t step)
{
    /* The twelve places of the ring, clockwise from the top, in thousandths. */
    static const int16_t ring[12][2] = { { 0, -1000 }, { 500, -866 }, { 866, -500 }, { 1000, 0 }, { 866, 500 }, { 500, 866 },
                                         { 0, 1000 }, { -500, 866 }, { -866, 500 }, { -1000, 0 }, { -866, -500 }, { -500, -866 } };
    static uint32_t *art; static int tried, whole;
    uint32_t *frame, level = 256;

    if (!tried) { tried = 1; art = load(folder); }
    if (!art) return NULL;
    frame = art + (size_t)W * H;
    if (ms < KOC_SPLASH_FADE_MS) {              /* slowly at both ends */
        const uint32_t t = (uint32_t)(ms * 256 / KOC_SPLASH_FADE_MS);
        level = t * t * (768 - 2 * t) >> 16;
    }
    if (!whole) for (size_t i = 0; i < (size_t)W * H; i++) frame[i] = shade(art[i], level);
    whole = level == 256;
    for (int i = 0; i < 12; i++) {
        const uint32_t age = (step % 12 + 12 - (uint32_t)i) % 12, bright = 255 - age * 19;
        const int x = RING_X + RING * ring[i][0] / 1000, y = RING_Y + RING * ring[i][1] / 1000;
        for (int dy = -DOT - 2; dy <= DOT + 2; dy++) for (int dx = -DOT - 2; dx <= DOT + 2; dx++) {
            const int far = dx * dx + dy * dy; const size_t at = (size_t)(y + dy) * W + (size_t)(x + dx);
            if (far > (DOT + 2) * (DOT + 2)) continue;
            frame[at] = far <= DOT * DOT ? shade(bright * 0x010101u, level) : shade(art[at], level / 3);     /* a dark rim: it shows on any colour */
        }
    }
    return frame;
}
