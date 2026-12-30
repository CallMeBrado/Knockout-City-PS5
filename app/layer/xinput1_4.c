/* The app's own xinput1_4.dll, between the game and Wine's xinput1_3.dll, which does all the work.
 *
 * It is here for the PlayStation button icons. The game picks its icons by the kind of controller SDL reports. SDL looks
 * for the controller's numbers in Windows' list of input devices, and on the PS5 that list is empty, because Wine runs
 * without the process that fills it. SDL then takes no numbers at all, and SDL_GAMECONTROLLERTYPE (port/koc_port.c),
 * which goes by them, is never looked at. With anything in the list SDL falls back to 045e:02fd, and that works.
 *
 * SDL loads this library just before it looks. So on loading, the game's own import of GetRawInputDeviceList is led
 * through list_devices below, which puts a keyboard in the list when there is nothing in it. */
#include <stddef.h>
#include <stdint.h>
#define WINAPI __stdcall
#define IMPORT __declspec(dllimport)
IMPORT void *WINAPI GetModuleHandleA(const char *);
IMPORT void *WINAPI GetProcAddress(void *, const char *);
IMPORT int WINAPI VirtualProtect(void *, size_t, uint32_t, uint32_t *);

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

int WINAPI entry(void *module, uint32_t reason, void *reserved)
{
    (void)module; (void)reserved;
    if (reason == 1 && !real)                            /* DLL_PROCESS_ATTACH */
        say(lead_through(GetModuleHandleA(0)) ? "koc-layer: PlayStation icons on\n" : "koc-layer: PlayStation icons off, the game asks another way\n");
    return 1;
}
