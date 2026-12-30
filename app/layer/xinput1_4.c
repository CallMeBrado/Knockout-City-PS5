/* The app's own xinput1_4.dll, between the game and Wine's xinput1_3.dll, which does all the work.
 *
 * It is here for the PlayStation button icons. The game picks its icons by the kind of controller SDL reports. SDL looks
 * for the controller's numbers in Windows' list of input devices, and on the PS5 that list is empty, because Wine runs
 * without the process that fills it. SDL then takes no numbers at all, and SDL_GAMECONTROLLERTYPE (port/koc_port.c),
 * which goes by them, is never looked at. With anything in the list SDL falls back to 045e:02fd, and that works.
 *
 * SDL loads this library just before it looks. So on loading, the game's own import of GetRawInputDeviceList is led
 * through list_devices below, which puts a keyboard in the list when there is nothing in it.
 *
 * It also keeps typed letters from getting lost. The game's text boxes are ImGui ones. A letter is given to ImGui for one
 * frame, and at the end of that frame ImGui throws away what no box took. The menus look at their box less often than the
 * game draws, so at a high frame rate many letters fell in between. With keep_letters a letter waits for the box. */
#include <stddef.h>
#include <stdint.h>
#define WINAPI __stdcall
#define IMPORT __declspec(dllimport)
IMPORT void *WINAPI GetModuleHandleA(const char *);
IMPORT void *WINAPI GetProcAddress(void *, const char *);
IMPORT int WINAPI VirtualProtect(void *, size_t, uint32_t, uint32_t *);
IMPORT uint64_t WINAPI GetTickCount64(void);

typedef struct { void *device; uint32_t type; } RawInputDevice;
typedef uint32_t(WINAPI *ListDevices)(RawInputDevice *, uint32_t *, uint32_t);
static ListDevices real;

static void say(const char *text)
{
    int(__cdecl *wine)(const char *) = (int(__cdecl *)(const char *))GetProcAddress(GetModuleHandleA("ntdll.dll"), "__wine_dbg_output");
    if (wine) wine(text);
}

static uint32_t WINAPI list_devices(RawInputDevice *list, uint32_t *count, uint32_t size)
{
    static int said;
    uint32_t none = 0, result;
    if (!count || size != sizeof(RawInputDevice)) return real(list, count, size);
    result = real(0, &none, size);
    if (!said) { said = 1; say(result || none ? "koc-layer: input devices listed=some\n" : "koc-layer: input devices listed=none, so a keyboard is put there\n"); }
    if (result || none) return real(list, count, size);
    if (!list) { *count = 1; return 0; }
    if (!*count) return 0;
    list[0].device = 0; list[0].type = 1;                /* RIM_TYPEKEYBOARD: nobody looks further at those */
    *count = 1;
    return 1;
}

static int same(const char *a, const char *b)            /* whatever the case */
{
    for (; *a && (*a | 32) == (*b | 32); a++, b++) { }
    return !*a && !*b;
}

static int lead_through(unsigned char *exe)
{
    const unsigned char *head = exe + *(const uint32_t *)(exe + 60);
    const uint32_t imports = *(const uint32_t *)(head + 24 + 112 + 8);
    if (!imports) return 0;
    for (const uint32_t *one = (const uint32_t *)(exe + imports); one[3]; one += 5) {
        const uint64_t *names = (const uint64_t *)(exe + one[0]);
        void **to = (void **)(exe + one[4]);
        if (!one[0] || !same((const char *)exe + one[3], "user32.dll")) continue;
        for (; *names; names++, to++) {
            uint32_t before;
            if (*names >> 63 || !same((const char *)exe + (uint32_t)*names + 2, "GetRawInputDeviceList")) continue;
            if (!VirtualProtect(to, sizeof(*to), 4 /* PAGE_READWRITE */, &before)) return 0;
            real = (ListDevices)*to;
            *to = (void *)list_devices;
            VirtualProtect(to, sizeof(*to), before, &before);
            return 1;
        }
    }
    return 0;
}

/* --- Typed letters ---------------------------------------------------------------------------------- */
enum { QUEUE = 0x1540, WAIT_MS = 250, LINES = 40 };      /* where ImGuiIO has InputQueueCharacters; how long a letter waits */
typedef struct { int size, capacity; uint16_t *letters; } Queue;
static void (*add_letter)(void *, uint32_t);
static struct { uint64_t since, last; unsigned given, late, lost, lines; int waiting; } typing;

static char *number(char *to, const char *name, unsigned value)
{
    char digits[10]; int n = 0;
    while (*name) *to++ = *name++;
    do digits[n++] = (char)('0' + value % 10); while (value /= 10);
    while (n) *to++ = digits[--n];
    return to;
}

/* In place of ImGuiIO_AddInputCharactersUTF8, which the game calls once a frame, mostly with nothing typed. */
static void letters(void *io, const unsigned char *text)
{
    Queue *queue = (Queue *)((char *)io + QUEUE);
    const uint64_t now = GetTickCount64();
    if (typing.waiting && queue->size > 0) typing.late++;                    /* a frame in which no box looked */
    if (queue->size > 0 && now - typing.since > WAIT_MS) { typing.lost += (unsigned)queue->size; queue->size = 0; }
    while (text && *text) {
        uint32_t letter = *text++;
        int more = letter >= 0xf0 ? 3 : letter >= 0xe0 ? 2 : letter >= 0xc0 ? 1 : 0;
        if (more) letter &= 0x3fu >> more;
        for (; more && (*text & 0xc0) == 0x80; more--) letter = letter << 6 | (*text++ & 0x3f);
        if (queue->size <= 0) typing.since = now;
        add_letter(io, more ? 0xfffd : letter);
        typing.given++; typing.last = now;
    }
    typing.waiting = queue->size > 0;
    if (typing.given && !typing.waiting && now - typing.last > 1000) {       /* how it went, never what was typed */
        char line[96], *to = number(line, "koc-layer: typed letters=", typing.given);
        to = number(to, " waited_frames=", typing.late); to = number(to, " lost=", typing.lost);
        *to++ = '\n'; *to = 0;
        if (typing.lines < LINES) { typing.lines++; say(line); }
        typing.given = typing.late = typing.lost = 0;
    }
}

static unsigned char *exported(void *exe, const char *name)
{
    unsigned char *at = (unsigned char *)GetProcAddress(exe, name);
    while (at && *at == 0xe9) at += 5 + *(const int32_t *)(at + 1);
    return at;
}

static unsigned char *find(unsigned char *at, int size, const unsigned char *what, int length)
{
    for (int i = 0, j; at && i + length <= size; i++) {
        for (j = 0; j < length && at[i + j] == what[j]; j++) { }
        if (j == length) return at + i;
    }
    return 0;
}

static int put(unsigned char *at, const unsigned char *bytes, int length)
{
    uint32_t before;
    if (!VirtualProtect(at, (size_t)length, 0x40 /* PAGE_EXECUTE_READWRITE */, &before)) return 0;
    for (int i = 0; i < length; i++) ((volatile unsigned char *)at)[i] = bytes[i];
    VirtualProtect(at, (size_t)length, before, &before);
    return 1;
}

/* Only when the game's code is exactly what is expected; otherwise nothing is touched. */
int keep_letters(void *exe)
{
    static const unsigned char add_start[] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3a, 0x00 };
    static const unsigned char one_queue[] = { 0x48, 0x81, 0xc1, QUEUE & 0xff, QUEUE >> 8, 0, 0 };                /* add rcx, QUEUE */
    static const unsigned char end_queue[] = { 0x48, 0x8d, 0xb3, (QUEUE + 8) & 0xff, (QUEUE + 8) >> 8, 0, 0 };    /* lea rsi, [context + 8 + QUEUE] */
    static const unsigned char end_empty[] = { 0x33, 0xd2, 0x89, 0x3e, 0x48, 0x8d, 0x8b, 0x40, 0x03, 0, 0 };      /* xor edx, edx; mov [rsi], edi */
    static const unsigned char nothing[] = { 0x66, 0x90 };
    unsigned char *add = exported(exe, "ImGuiIO_AddInputCharactersUTF8"), *one = exported(exe, "ImGuiIO_AddInputCharacter");
    unsigned char *end = exported(exe, "igEndFrame"), *empty = find(end, 0x209, end_empty, sizeof(end_empty));
    unsigned char jump[12] = { 0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0 };                                  /* mov rax, letters; jmp rax */
    const uint64_t to = (uint64_t)(size_t)letters;
    if (!find(add, sizeof(add_start), add_start, sizeof(add_start)) || !find(one, 0x30, one_queue, sizeof(one_queue)) ||
        !empty || !find(end, 0x209, end_queue, sizeof(end_queue))) return 0;
    for (int i = 0; i < 8; i++) ((volatile unsigned char *)jump)[2 + i] = (unsigned char)(to >> 8 * i);
    add_letter = (void (*)(void *, uint32_t))(size_t)one;
    return put(add, jump, sizeof(jump)) && put(empty + 2, nothing, sizeof(nothing));
}

int WINAPI entry(void *module, uint32_t reason, void *reserved)
{
    (void)module; (void)reserved;
    if (reason == 1 && !real) {                          /* DLL_PROCESS_ATTACH */
        say(lead_through(GetModuleHandleA(0)) ? "koc-layer: PlayStation icons on\n" : "koc-layer: PlayStation icons off, the game asks another way\n");
        say(keep_letters(GetModuleHandleA(0)) ? "koc-layer: typed letters wait for their box\n" : "koc-layer: typed letters left as they were\n");
    }
    return 1;
}
