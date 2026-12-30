/* Writes koc_font.h: the start screen's letters, drawn once from DejaVu Sans at each size it uses.
 * make-font REGULAR.ttf BOLD.ttf > koc_font.h */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma GCC diagnostic ignored "-Wunused-function"
#include "third_party/imstb_truetype.h"
static const int extra[] = { 0x2013, 0x2019, 0x2022, 0x2026 };
static const struct { const char *name; int bold; float size; } faces[] = {
    { "small", 0, 28 }, { "body", 0, 34 }, { "strong", 1, 34 }, { "title", 1, 62 }, { "digit", 1, 78 } };
int main(int argc, char **argv)
{
    unsigned char *file[2]; stbtt_fontinfo font[2]; size_t at = 0;
    if (argc != 3) return 1;
    for (int i = 0; i < 2; i++) {
        FILE *f = fopen(argv[1 + i], "rb"); long n; if (!f) return 1;
        fseek(f, 0, SEEK_END); n = ftell(f); rewind(f); file[i] = malloc((size_t)n);
        if (fread(file[i], 1, (size_t)n, f) != (size_t)n || !stbtt_InitFont(&font[i], file[i], 0)) return 1;
        fclose(f);
    }
    printf("/* Made by make-font.c from DejaVu Sans (third_party/DejaVu-LICENSE.txt). */\n"
           "typedef struct { unsigned at; short w, h, x, y, advance; } KocGlyph;\ntypedef struct { short ascent, line; const KocGlyph *glyphs; } KocFace;\n"
           "enum { KOC_GLYPHS = %d };\nstatic const unsigned char koc_ink[] = {", 95 + 4);
    struct { size_t at; int w, h, x, y, a; } g[5][99];
    for (int f = 0; f < 5; f++) {
        stbtt_fontinfo *i = &font[faces[f].bold]; float scale = stbtt_ScaleForPixelHeight(i, faces[f].size);
        for (int k = 0; k < 99; k++) {
            int c = k < 95 ? 32 + k : extra[k - 95], advance, left, w = 0, h = 0, x = 0, y = 0;
            stbtt_GetCodepointHMetrics(i, c, &advance, &left);
            unsigned char *b = stbtt_GetCodepointBitmap(i, scale, scale, c, &w, &h, &x, &y);
            g[f][k].at = at; g[f][k].w = w; g[f][k].h = h; g[f][k].x = x; g[f][k].y = y; g[f][k].a = (int)lroundf(advance * scale);
            for (int n = 0; n < w * h; n++, at++) printf("%s%d", at % 40 ? "," : at ? ",\n" : "\n", b[n]);
        }
    }
    printf("\n};\n");
    for (int f = 0; f < 5; f++) {
        printf("static const KocGlyph koc_%s_glyphs[KOC_GLYPHS] = {", faces[f].name);
        for (int k = 0; k < 99; k++) printf("%s{%zu,%d,%d,%d,%d,%d}", k % 6 ? "," : k ? ",\n" : "\n", g[f][k].at, g[f][k].w, g[f][k].h, g[f][k].x, g[f][k].y, g[f][k].a);
        int up, down, gap; float scale = stbtt_ScaleForPixelHeight(&font[faces[f].bold], faces[f].size); stbtt_GetFontVMetrics(&font[faces[f].bold], &up, &down, &gap);
        printf("\n};\nstatic const KocFace koc_%s = { %d, %d, koc_%s_glyphs };\n", faces[f].name, (int)lroundf(up * scale), (int)lroundf(faces[f].size * 1.22f), faces[f].name);
    }
    return 0;
}
