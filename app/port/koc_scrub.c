#include "koc_scrub.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int has(const char *line, const char *const *words)
{
    for (; *words; words++) if (strstr(line, *words)) return 1;
    return 0;
}

void koc_scrub_name(KocScrub *s, const char *name)
{
    if (strlen(name) < 3 || strlen(name) >= sizeof(s->names[0])) return;
    for (unsigned i = 0; i < s->count; i++) if (!strcmp(s->names[i], name)) return;
    if (s->count < 4) snprintf(s->names[s->count++], sizeof(s->names[0]), "%s", name);
}

static int alike(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return 1;
}

/* Only kinds of lines that are known: the title's, Wine's errors, the layer's measurements, and of the game's own its
 * errors. */
static int wanted(KocScrub *s, const char *line)
{
    static const char *const never[] = { "username", "authkey", "auth_key", "password", "token", "-backend", "@", NULL };
    static const char *const title_never[] = { "user=", " args ", "arguments", "touchpad", "fault_top", "mmap=", "record ", "script", NULL };
    static const char *const wine[] = { "koc-layer:", ":err:", "wine:", NULL };
    static const char *const game[] = { "error:", "EXCEPTION_", "Assert", "assert", "Restarting game_app", NULL };
    static const char *const online[] = { "online", "auth", "user", "name:", "player", "chat", "party", "friend", "crew", NULL };

    if (!strncmp(line, "STDOUT ", 7)) {
        const char *at = strstr(line, "auth succeeded for user: "), *end;
        if (at) {               /* the name this player has in the game */
            char name[64];
            at += 25; end = strstr(at, " (");
            if (end && (size_t)(end - at) < sizeof(name)) { memcpy(name, at, (size_t)(end - at)); name[end - at] = 0; koc_scrub_name(s, name); }
            return 0;
        }
        if (has(line, never) || has(line, online)) return 0;
        if (strstr(line, "EXCEPTION_")) { s->crashed = 1; s->after_crash = 60; }
        if (s->after_crash) { s->after_crash--; return 1; }
        return has(line, game);
    }
    if (has(line, never)) return 0;
    if (!strncmp(line, "WINE ", 5)) {
        if (strstr(line, "Unhandled page fault")) s->crashed = 1;
        return has(line, wine);
    }
    if (!strncmp(line, "WINESERVER ", 11)) return 1;
    if (strncmp(line, "PW_WINE64 ", 10) || has(line, title_never)) return 0;
    return !strstr(line, " alive ") || s->alive++ % 10 == 0;
}

/* The length of an address such as 10.0.0.1 at p, else 0. */
static size_t address(const char *p)
{
    size_t n = 0;
    for (int part = 0; part < 4; part++) {
        size_t digits = 0;
        while (isdigit((unsigned char)p[n])) { n++; digits++; }
        if (!digits || digits > 3 || (part < 3 && p[n++] != '.')) return 0;
    }
    return n;
}

int koc_scrub(KocScrub *s, const char *line, char *out, size_t size)
{
    size_t n = 0;
    if (!wanted(s, line)) return 0;
    for (const char *p = line; *p && n + 12 < size;) {
        const char *put = NULL;
        size_t length = 0;
        const int start = p == line || !isalnum((unsigned char)p[-1]);
        for (unsigned i = 0; i < s->count && !put; i++) {
            const size_t name = strlen(s->names[i]);
            if (strlen(p) >= name && alike(p, s->names[i], name)) { put = "<name>"; length = name; }
        }
        if (!put && start) {
            size_t word = 0, hex = 0;
            while (isalnum((unsigned char)p[word]) || p[word] == '_') { hex += isxdigit((unsigned char)p[word]) != 0; word++; }
            if (word && p[word] == '#' && isdigit((unsigned char)p[word + 1])) {      /* the game's own way to write a player */
                put = "<name>"; length = word + 1;
                while (isdigit((unsigned char)p[length])) length++;
            } else if (word >= 16 && hex == word && strncmp(p, "0000", 4)) { put = "<key>"; length = word; }     /* not a place in memory: 0x... or 0000... */
            else if ((length = address(p)) != 0) put = "<address>";
        }
        if (put) { memcpy(out + n, put, strlen(put)); n += strlen(put); p += length; }
        else { out[n++] = isprint((unsigned char)*p) ? *p : '?'; p++; }
    }
    out[n] = 0;
    return n != 0;
}
