/* Runs layer/xinput1_4.c's typed letters against the game's own code, without starting the game: its file is only mapped.
 *   letters-test.exe KnockoutCity.exe */
#define entry unused_entry
#include "../xinput1_4.c"
#undef entry
#include <stdio.h>
#include <string.h>
IMPORT void *WINAPI LoadLibraryExA(const char *, void *, uint32_t);
IMPORT void WINAPI Sleep(uint32_t);
static unsigned char io[0x3000];
static uint16_t room[1024];
static char got[4096];

/* Types TEXT a letter every `step` frames; the box looks every `every` frames. fixed = 0: the end of a frame empties the queue. */
static int run(const unsigned char *add, const char *text, int step, int every, int fixed)
{
    Queue *q = (Queue *)(io + QUEUE); size_t n = 0, at = 0, length = strlen(text);
    q->size = 0; q->capacity = 1024; q->letters = room;
    for (int frame = 0; frame < 4000 && (at < length || q->size || frame % 50); frame++) {
        char now[2] = { 0, 0 };
        if (at < length && frame % step == 0) now[0] = text[at++];
        ((void (*)(void *, const char *))(size_t)add)(io, now);
        if (frame % every == every - 1) { for (int i = 0; i < q->size; i++) got[n++] = (char)q->letters[i]; q->size = 0; }
        if (!fixed) q->size = 0;
    }
    got[n] = 0;
    return (int)n;
}

int main(int argc, char **argv)
{
    static const char text[] = "Brawler_McDodge-99 aabbccdd 1122";
    unsigned char *exe = argc > 1 ? LoadLibraryExA(argv[1], 0, 1 /* DONT_RESOLVE_DLL_REFERENCES */) : 0, *add; int bad = 0;
    if (!exe) return printf("can't map the game's file\n"), 1;
    add = exported(exe, "ImGuiIO_AddInputCharactersUTF8");
    printf("before: %d of %d letters\n", run(add, text, 2, 2, 0), (int)strlen(text));
    printf("before, a letter a frame: %d of %d\n", run(add, text, 1, 2, 0), (int)strlen(text));
    if (!keep_letters(exe)) return printf("FAIL the game's code is not what is expected\n"), 1;
    for (int step = 1; step <= 3; step++) for (int every = 1; every <= 8; every++) {
        int n = run(add, text, step, every, 1), ok = n == (int)strlen(text) && !strcmp(got, text);
        if (!ok) { bad = 1; printf("FAIL step %d every %d: %d \"%s\"\n", step, every, n, got); }
    }
    printf("after: every letter in order at every rate: %s\n", bad ? "NO" : "yes");
    { Queue *q = (Queue *)(io + QUEUE); q->size = 0;                      /* nobody looks: gone after a while */
      ((void (*)(void *, const char *))(size_t)add)(io, "wasd"); Sleep(400); ((void (*)(void *, const char *))(size_t)add)(io, "");
      printf("nobody looks: %d left\n", q->size); bad |= q->size != 0;
      ((void (*)(void *, const char *))(size_t)add)(io, "\xc3\xa9\xe2\x82\xac"); printf("two others: %x %x\n", q->letters[0], q->letters[1]); bad |= q->size != 2 || q->letters[0] != 0xe9 || q->letters[1] != 0x20ac; }
    return printf(bad ? "FAIL\n" : "all good\n"), bad;
}
