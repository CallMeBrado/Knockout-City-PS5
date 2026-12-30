/* The app's own vulkan-1.dll, between the game and Wine's winevulkan.dll.
 *
 * 1. Shorter delay. The console's driver shows every frame in order, and the game runs ahead of the
 *    screen: finished frames wait in line behind each other after the controller was read for them.
 *    This layer lets the game start a frame only when the one before it is on the screen (tight), or
 *    when at most one is still waiting (loose), whichever gives the better frame rate. It knows a frame
 *    is on the screen from the images it can acquire: all but the one shown are then free.
 * 2. A frame counter in the top-left corner (a setting of the app's menu), and that menu's picture over the game: the
 *    title draws it (port/koc_port.c) and the layer copies it onto the frame.
 * 3. A line in the log every five seconds.
 * 4. A small copy of a frame when the title asks for one (the anonymous reports, TELEMETRY.md). The graphics chip makes
 *    it with the frame's own work, and nothing waits for it.
 *
 * Everything else goes straight to winevulkan.dll (build-layer.py writes the forwards).
 * Environment: PW_KOC_PACE=0 turns 1 off, PW_KOC_WARMUP=n leaves the first n frames alone. */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "koc_overlay.h"

/* --- Windows, without its headers or a C library ------------------------------------------------ */
#define WINAPI __stdcall
#define IMPORT __declspec(dllimport)
#define EXPORT __declspec(dllexport)
typedef void *HANDLE;
typedef struct { void *p; } SRWLOCK;
IMPORT void *WINAPI LoadLibraryA(const char *);
IMPORT void *WINAPI GetModuleHandleA(const char *);
IMPORT void *WINAPI GetProcAddress(void *, const char *);
IMPORT uint32_t WINAPI GetEnvironmentVariableA(const char *, char *, uint32_t);
IMPORT int WINAPI QueryPerformanceCounter(int64_t *);
IMPORT int WINAPI QueryPerformanceFrequency(int64_t *);
IMPORT void WINAPI AcquireSRWLockExclusive(SRWLOCK *);
IMPORT void WINAPI ReleaseSRWLockExclusive(SRWLOCK *);
IMPORT HANDLE WINAPI GetStdHandle(uint32_t);
IMPORT int WINAPI WriteFile(HANDLE, const void *, uint32_t, uint32_t *, void *);
int _fltused;

void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }

static int same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

/* --- State --------------------------------------------------------------------------------------- */
/* The counter's box in dots of its letters; a dot is 4 pixels at 1080p, 8 at 4K. */
enum { IMAGES = 8, BOX_W = 46, BOX_H = 11, BOX_X = 8, BOX_Y = 6, SKIP = 4, TRIAL = 32 };
enum pace { OFF, TIGHT, LOOSE };

static struct {
#define DEVICE_FUNCTIONS(F) \
    F(GetDeviceQueue) F(GetDeviceQueue2) F(CreateSwapchainKHR) F(DestroySwapchainKHR) F(GetSwapchainImagesKHR) \
    F(AcquireNextImageKHR) F(AcquireNextImage2KHR) F(QueuePresentKHR) F(QueueSubmit) F(CreateFence) F(DestroyFence) \
    F(WaitForFences) F(ResetFences) F(CreateSemaphore) F(DestroySemaphore) F(CreateCommandPool) F(DestroyCommandPool) \
    F(AllocateCommandBuffers) F(BeginCommandBuffer) F(EndCommandBuffer) F(CmdPipelineBarrier) F(CmdCopyBufferToImage) \
    F(CreateBuffer) F(DestroyBuffer) F(GetBufferMemoryRequirements) F(AllocateMemory) F(FreeMemory) F(BindBufferMemory) \
    F(MapMemory) F(DestroyDevice) F(CreateImage) F(DestroyImage) F(GetImageMemoryRequirements) F(BindImageMemory) \
    F(CmdBlitImage) F(CmdCopyImageToBuffer)
#define F(name) PFN_vk##name name;
    DEVICE_FUNCTIONS(F)
#undef F
} vk;

struct chain {
    VkSwapchainKHR handle;
    VkDevice device;
    uint32_t count, game_holds;          /* images in all; acquired by the game and not presented yet */
    uint32_t held[IMAGES], held_count;   /* acquired ahead of the game, oldest first */
    VkResult held_result;                /* VK_SUBOPTIMAL_KHR when an acquire said so */
    VkFence acquired;
    int broken;                          /* an acquire failed: the game sees the next one itself */
    /* The frame counter. */
    int counter;
    uint32_t dot;                        /* pixels */
    VkImage image[IMAGES];
    VkCommandPool pool;
    VkCommandBuffer command[IMAGES];
    VkSemaphore drawn[IMAGES];
    VkFence done[IMAGES];
    int submitted[IMAGES];
    VkBuffer buffer;
    VkDeviceMemory memory;
    uint32_t *pixels, black;
    /* The menu's picture: two of them, so that one is never changed while the console still reads it. */
    VkFormat format;
    uint32_t width, height, scale;
    VkBuffer panel;
    VkDeviceMemory panel_memory;
    uint32_t *panel_pixels, panel_width, panel_height, panel_show;
    uint32_t panel_sequence, panel_slot, panel_used[IMAGES];  /* the slot + 1 that image's last frame read */
    int panel_failed;
    int readable;                        /* its images can be copied from */
};

static SRWLOCK lock;
static void *driver;                                     /* winevulkan.dll */
static PFN_vkGetInstanceProcAddr real_instance_proc;
static PFN_vkGetDeviceProcAddr real_device_proc;
static VkPhysicalDevice physical;
static struct { VkQueue queue; uint32_t family; } queues[16];
static uint32_t queue_count;
static VkQueue present_queue;
static struct chain chains[4];
static int64_t frequency;
static int show_counter, pacing = 1;
static KocOverlay *overlay;                              /* the title's, or none */
static uint32_t warmup = 300;
/* The picture of the game for the title. It lives as long as the device: the title reads it at its own pace. */
static struct {
    VkDevice device;
    int failed;
    VkImage image;                                       /* the frame made small */
    VkDeviceMemory image_memory;
    VkBuffer buffer;                                     /* the same where the title can read it */
    VkDeviceMemory memory;
    uint32_t *pixels;
    struct chain *pending;                               /* on its way with this chain's frame `index` */
    uint32_t index, number, width, height;
} shot;

/* The pacing's decision, and the five-second line's sums. */
static struct {
    enum pace mode;
    int trial;                                           /* trying the other mode for TRIAL frames */
    uint32_t frames, all;                                /* in this mode; since the start */
    double sum, usual;                                   /* intervals, ms; the settled mode's average */
    int64_t last, next_trial;
    double backoff;                                      /* seconds between trials */
} pace;
static struct { int64_t from; uint32_t frames, tight, trials; double waited, longest; } line;
static struct { int64_t from; uint32_t frames, shown; } fps;

/* --- Small helpers -------------------------------------------------------------------------------- */
static int64_t now(void) { int64_t t; QueryPerformanceCounter(&t); return t; }
static double ms(int64_t ticks) { return (double)ticks * 1000.0 / (double)frequency; }
static int64_t seconds(double s) { return (int64_t)(s * (double)frequency); }

struct text { char s[256]; uint32_t n; };
static void put(struct text *t, const char *s) { while (*s && t->n < sizeof(t->s) - 2) t->s[t->n++] = *s++; }
static void number(struct text *t, uint64_t v)
{
    char digits[24]; int n = 0;
    do digits[n++] = (char)('0' + v % 10); while ((v /= 10) != 0);
    while (n) { char one[2] = { digits[--n], 0 }; put(t, one); }
}
static void tenths(struct text *t, double v) { uint64_t n = (uint64_t)(v * 10 + 0.5); number(t, n / 10); put(t, "."); number(t, n % 10); }
static void say(struct text *t)
{
    static int(__cdecl *wine)(const char *);
    static int looked;
    if (!looked) { looked = 1; wine = (int(__cdecl *)(const char *))GetProcAddress(GetModuleHandleA("ntdll.dll"), "__wine_dbg_output"); }
    t->s[t->n++] = '\n'; t->s[t->n] = 0;
    if (wine) wine(t->s);
    else { uint32_t wrote; WriteFile(GetStdHandle((uint32_t)-11), t->s, t->n, &wrote, 0); }
}
static int environment(const char *name, char *value, uint32_t size)
{
    uint32_t n = GetEnvironmentVariableA(name, value, size);
    return n && n < size;
}
static struct chain *find(VkSwapchainKHR handle)
{
    for (int i = 0; i < 4; i++) if (handle && chains[i].handle == handle) return &chains[i];
    return 0;
}

/* --- The frame counter ---------------------------------------------------------------------------- */
static const unsigned char font[][7] = { /* 5 x 7, the high bit of five on the left */
    { 14, 17, 19, 21, 25, 17, 14 }, { 4, 12, 4, 4, 4, 4, 14 }, { 14, 17, 1, 2, 4, 8, 31 }, { 31, 2, 4, 2, 1, 17, 14 },
    { 2, 6, 10, 18, 31, 2, 2 }, { 31, 16, 30, 1, 1, 17, 14 }, { 6, 8, 16, 30, 17, 17, 14 }, { 31, 1, 2, 4, 8, 8, 8 },
    { 14, 17, 17, 14, 17, 17, 14 }, { 14, 17, 17, 15, 1, 2, 12 }, { 31, 16, 16, 30, 16, 16, 16 }, { 30, 17, 17, 30, 16, 16, 16 },
    { 15, 16, 16, 14, 1, 1, 30 }, { 0, 0, 0, 0, 0, 0, 0 } };
enum { LETTER_F = 10, LETTER_P, LETTER_S, BLANK };

static void draw_counter(struct chain *c, uint32_t index)
{
    const uint32_t dot = c->dot, width = BOX_W * dot, height = BOX_H * dot;
    uint32_t *box = c->pixels + (size_t)index * width * height, n = fps.shown > 999 ? 999 : fps.shown;
    int text[7] = { n >= 100 ? (int)(n / 100) : BLANK, n >= 10 ? (int)(n / 10 % 10) : BLANK, (int)(n % 10), BLANK, LETTER_F, LETTER_P, LETTER_S };
    for (uint32_t i = 0; i < width * height; i++) box[i] = c->black;
    for (uint32_t k = 0; k < 7; k++)
        for (uint32_t y = 0; y < 7 * dot; y++)
            for (uint32_t x = 0; x < 5 * dot; x++)
                if (font[text[k]][y / dot] >> (4 - x / dot) & 1) box[(size_t)(y + 2 * dot) * width + (2 + k * 6) * dot + x] = 0xffffffffu;
}

/* Tells the title that its picture is there, or that there is none. */
static void shot_answer(int there)
{
    overlay->shot_width = there ? shot.width : 0; overlay->shot_height = there ? shot.height : 0;
    __atomic_store_n(&overlay->shot_pixels, there ? (uint64_t)(uintptr_t)shot.pixels : 0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&overlay->shot_done, shot.number, __ATOMIC_RELEASE);
    shot.pending = 0;
}

static void drop_counter(struct chain *c)
{
    if (shot.pending == c) shot_answer(!vk.WaitForFences(c->device, 1, &c->done[shot.index], VK_TRUE, 1000000000ull));
    for (uint32_t i = 0; i < c->count; i++) {
        if (c->submitted[i]) vk.WaitForFences(c->device, 1, &c->done[i], VK_TRUE, 1000000000ull);
        if (c->done[i]) vk.DestroyFence(c->device, c->done[i], 0);
        if (c->drawn[i]) vk.DestroySemaphore(c->device, c->drawn[i], 0);
    }
    if (c->pool) vk.DestroyCommandPool(c->device, c->pool, 0);
    if (c->buffer) vk.DestroyBuffer(c->device, c->buffer, 0);
    if (c->memory) vk.FreeMemory(c->device, c->memory, 0);
    if (c->panel) vk.DestroyBuffer(c->device, c->panel, 0);
    if (c->panel_memory) vk.FreeMemory(c->device, c->panel_memory, 0);
    c->panel = 0; c->panel_memory = 0;
    c->counter = 0; c->pool = 0; c->buffer = 0; c->memory = 0;
    memset(c->done, 0, sizeof(c->done)); memset(c->drawn, 0, sizeof(c->drawn)); memset(c->submitted, 0, sizeof(c->submitted));
}

static int allocate(struct chain *c, const VkMemoryRequirements *need, VkMemoryPropertyFlags wanted, VkDeviceMemory *made)
{
    VkPhysicalDeviceMemoryProperties memory;
    PFN_vkGetPhysicalDeviceMemoryProperties properties =
        (PFN_vkGetPhysicalDeviceMemoryProperties)GetProcAddress(driver, "vkGetPhysicalDeviceMemoryProperties");
    uint32_t type = 0;

    if (!properties) return 0;
    properties(physical, &memory);
    while (type < memory.memoryTypeCount && !((need->memoryTypeBits >> type & 1) && (memory.memoryTypes[type].propertyFlags & wanted) == wanted)) type++;
    if (type == memory.memoryTypeCount) return 0;
    VkMemoryAllocateInfo info = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = need->size, .memoryTypeIndex = type };
    return !vk.AllocateMemory(c->device, &info, 0, made);
}

static int make_buffer(struct chain *c, VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *made, VkDeviceMemory *memory_made, uint32_t **pixels)
{
    VkBufferCreateInfo buffer = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = usage };
    VkMemoryRequirements need;
    const VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

    if (vk.CreateBuffer(c->device, &buffer, 0, made)) return 0;
    vk.GetBufferMemoryRequirements(c->device, *made, &need);
    /* What the title reads back is best in cached memory. */
    return ((usage == VK_BUFFER_USAGE_TRANSFER_DST_BIT && allocate(c, &need, wanted | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, memory_made)) ||
            allocate(c, &need, wanted, memory_made)) && !vk.BindBufferMemory(c->device, *made, *memory_made, 0) &&
           !vk.MapMemory(c->device, *memory_made, 0, VK_WHOLE_SIZE, 0, (void **)pixels);
}

static int make_counter(struct chain *c, uint32_t family)
{
    VkCommandPoolCreateInfo pool = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                     .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = family };
    if (vk.CreateCommandPool(c->device, &pool, 0, &c->pool)) return 0;
    VkCommandBufferAllocateInfo commands = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = c->pool,
                                             .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = c->count };
    if (vk.AllocateCommandBuffers(c->device, &commands, c->command) ||
        !make_buffer(c, (VkDeviceSize)IMAGES * BOX_W * BOX_H * c->dot * c->dot * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &c->buffer, &c->memory, &c->pixels)) return 0;
    for (uint32_t i = 0; i < c->count; i++) {
        VkSemaphoreCreateInfo semaphore = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        VkFenceCreateInfo fence = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        if (vk.CreateSemaphore(c->device, &semaphore, 0, &c->drawn[i]) || vk.CreateFence(c->device, &fence, 0, &c->done[i])) return 0;
    }
    return 1;
}

static uint32_t colour(VkFormat format, uint32_t p)         /* from 0xRRGGBB */
{
    const uint32_t r = p >> 16 & 255, g = p >> 8 & 255, b = p & 255;
    switch (format) {
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB: case VK_FORMAT_A8B8G8R8_UNORM_PACK32: case VK_FORMAT_A8B8G8R8_SRGB_PACK32:
        return 0xff000000u | b << 16 | g << 8 | r;
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return 0xc0000000u | (b << 2 | b >> 6) << 20 | (g << 2 | g >> 6) << 10 | (r << 2 | r >> 6);
    case VK_FORMAT_A2R10G10B10_UNORM_PACK32: return 0xc0000000u | (r << 2 | r >> 6) << 20 | (g << 2 | g >> 6) << 10 | (b << 2 | b >> 6);
    default: return p | 0xff000000u;
    }
}

/* Takes the title's newest picture when there is one. 1 when there is something to show on this frame. */
static int take_panel(struct chain *c)
{
    const uint32_t show = overlay ? __atomic_load_n(&overlay->show, __ATOMIC_ACQUIRE) : 0;
    const VkDeviceSize room = (VkDeviceSize)KOC_PANEL_WIDTH * KOC_PANEL_HEIGHT * 4 * c->scale * c->scale;
    if (!show || c->panel_failed) return 0;
    const uint32_t sequence = __atomic_load_n(&overlay->sequence, __ATOMIC_ACQUIRE);
    if (!(sequence & 1) && (sequence != c->panel_sequence || !c->panel)) {
        const uint32_t w = overlay->width, h = overlay->height, s = c->scale, slot = !c->panel_slot;
        const uint32_t *from = (const uint32_t *)(uintptr_t)overlay->pixels;
        if (!from || !w || !h || w > KOC_PANEL_WIDTH || h > KOC_PANEL_HEIGHT || w * s > c->width || h * s > c->height) return 0;
        if (!c->panel && !make_buffer(c, 2 * room, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &c->panel, &c->panel_memory, &c->panel_pixels)) { c->panel_failed = 1; return 0; }
        for (uint32_t i = 0; i < c->count; i++)
            if (c->submitted[i] && c->panel_used[i] == slot + 1 && vk.WaitForFences(c->device, 1, &c->done[i], VK_TRUE, 1000000000ull)) return 0;
        uint32_t *to = c->panel_pixels + (size_t)slot * (room / 4);
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t row = 0; row < s; row++, to += w * s)
                for (uint32_t x = 0; x < w; x++) { const uint32_t p = colour(c->format, from[y * w + x]); for (uint32_t i = 0; i < s; i++) to[x * s + i] = p; }
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&overlay->sequence, __ATOMIC_ACQUIRE) == sequence) {     /* else it changed meanwhile: next frame */
            c->panel_slot = slot; c->panel_sequence = sequence; c->panel_width = w * s; c->panel_height = h * s;
        }
    }
    c->panel_show = show;
    return c->panel_width != 0;
}

/* --- The picture of the game ------------------------------------------------------------------------- */
static void shot_drop(void)
{
    if (shot.buffer) vk.DestroyBuffer(shot.device, shot.buffer, 0);
    if (shot.memory) vk.FreeMemory(shot.device, shot.memory, 0);
    if (shot.image) vk.DestroyImage(shot.device, shot.image, 0);
    if (shot.image_memory) vk.FreeMemory(shot.device, shot.image_memory, 0);
    shot.buffer = 0; shot.memory = 0; shot.image = 0; shot.image_memory = 0; shot.pixels = 0;
}

static int shot_make(struct chain *c)
{
    PFN_vkGetPhysicalDeviceFormatProperties formats =
        (PFN_vkGetPhysicalDeviceFormatProperties)GetProcAddress(driver, "vkGetPhysicalDeviceFormatProperties");
    PFN_vkGetPhysicalDeviceQueueFamilyProperties families =
        (PFN_vkGetPhysicalDeviceQueueFamilyProperties)GetProcAddress(driver, "vkGetPhysicalDeviceQueueFamilyProperties");
    /* Of the same kind, so that the colours come out as they are on the screen. */
    const int srgb = c->format == VK_FORMAT_B8G8R8A8_SRGB || c->format == VK_FORMAT_R8G8B8A8_SRGB || c->format == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
    VkImageCreateInfo image = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = srgb ? VK_FORMAT_B8G8R8A8_SRGB : VK_FORMAT_B8G8R8A8_UNORM, .extent = { KOC_SHOT_WIDTH, KOC_SHOT_HEIGHT, 1 },
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT };
    const VkFormatFeatureFlags from = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    VkQueueFamilyProperties family[8];
    VkFormatProperties screen, small;
    VkMemoryRequirements need;
    uint32_t count = 8;

    if (!formats || !families) return 0;
    formats(physical, c->format, &screen); formats(physical, image.format, &small);
    families(physical, &count, family);
    if ((screen.optimalTilingFeatures & from) != from || !(small.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) ||
        queues[0].family >= count || !(family[queues[0].family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) return 0;
    if (vk.CreateImage(c->device, &image, 0, &shot.image)) return 0;
    vk.GetImageMemoryRequirements(c->device, shot.image, &need);
    return allocate(c, &need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &shot.image_memory) &&
           !vk.BindImageMemory(c->device, shot.image, shot.image_memory, 0) &&
           make_buffer(c, (VkDeviceSize)KOC_SHOT_WIDTH * KOC_SHOT_HEIGHT * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &shot.buffer, &shot.memory, &shot.pixels);
}

static int shot_wanted(const struct chain *c)
{
    return overlay && c->readable && !shot.pending &&
           __atomic_load_n(&overlay->shot_want, __ATOMIC_ACQUIRE) != __atomic_load_n(&overlay->shot_done, __ATOMIC_RELAXED);
}

/* 1 when this frame can be copied; otherwise the title is told that there is no picture. */
static int shot_ready(struct chain *c)
{
    shot.number = __atomic_load_n(&overlay->shot_want, __ATOMIC_ACQUIRE);
    if (shot.device != c->device) {
        memset(&shot, 0, sizeof(shot)); shot.number = overlay->shot_want; shot.device = c->device;
        shot.failed = !shot_make(c);
        if (shot.failed) shot_drop();
        struct text t = { .n = 0 };
        put(&t, shot.failed ? "koc-layer: no pictures for the reports" : "koc-layer: pictures for the reports are ready"); say(&t);
    }
    if (shot.failed) { shot_answer(0); return 0; }
    shot.width = KOC_SHOT_WIDTH; shot.height = (uint32_t)((uint64_t)KOC_SHOT_WIDTH * c->height / c->width);
    if (shot.height > KOC_SHOT_HEIGHT) { shot.height = KOC_SHOT_HEIGHT; shot.width = (uint32_t)((uint64_t)KOC_SHOT_HEIGHT * c->width / c->height); }
    if (shot.width > c->width || shot.height > c->height) { shot.width = c->width; shot.height = c->height; }
    if (!shot.width || !shot.height) { shot_answer(0); return 0; }
    return 1;
}

/* The game's frame, before the counter and the menu are on it. It is left as it was found. */
static void shot_copy(struct chain *c, VkCommandBuffer command, VkImage frame)
{
    VkImageMemoryBarrier barrier[2] = {
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
          .oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = frame,
          .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } },
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
          .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = shot.image,
          .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } } };
    VkImageBlit blit = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets = { { 0, 0, 0 }, { (int32_t)c->width, (int32_t)c->height, 1 } }, .dstOffsets = { { 0, 0, 0 }, { (int32_t)shot.width, (int32_t)shot.height, 1 } } };
    VkBufferImageCopy copy = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { shot.width, shot.height, 1 } };
    VkBufferMemoryBarrier readable = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_HOST_READ_BIT, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = shot.buffer, .size = VK_WHOLE_SIZE };

    vk.CmdPipelineBarrier(command, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, 0, 0, 0, 2, barrier);
    vk.CmdBlitImage(command, frame, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, shot.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    barrier[0].srcAccessMask = 0; barrier[0].dstAccessMask = 0;
    barrier[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; barrier[0].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barrier[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; barrier[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    vk.CmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, 0, 0, 0, 2, barrier);
    vk.CmdCopyImageToBuffer(command, shot.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, shot.buffer, 1, &copy);
    vk.CmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, 0, 1, &readable, 0, 0);
}

/* Copies the counter and the menu onto the image after the game's own work; 1 when the present must wait for it. */
static int add_counter(struct chain *c, VkQueue queue, const VkPresentInfoKHR *info, uint32_t index, int counter)
{
    VkPipelineStageFlags stages[8];
    VkCommandBuffer command = c->command[index];
    VkCommandBufferBeginInfo begin = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    VkImageMemoryBarrier barrier = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = c->image[index],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    const uint32_t dot = c->dot;
    VkBufferImageCopy copy = { .bufferOffset = (VkDeviceSize)index * BOX_W * BOX_H * dot * dot * 4, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                               .imageOffset = { (int32_t)(BOX_X * dot), (int32_t)(BOX_Y * dot), 0 }, .imageExtent = { BOX_W * dot, BOX_H * dot, 1 } };
    VkSubmitInfo submit = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = info->waitSemaphoreCount,
        .pWaitSemaphores = info->pWaitSemaphores, .pWaitDstStageMask = stages, .commandBufferCount = 1, .pCommandBuffers = &command,
        .signalSemaphoreCount = 1, .pSignalSemaphores = &c->drawn[index] };

    if (info->waitSemaphoreCount > 8) return 0;
    if (c->submitted[index]) {
        if (vk.WaitForFences(c->device, 1, &c->done[index], VK_TRUE, 1000000000ull)) return 0;
        vk.ResetFences(c->device, 1, &c->done[index]);
        c->submitted[index] = 0;
        if (shot.pending == c && shot.index == index) shot_answer(1);
    }
    const int panel = take_panel(c);
    c->panel_used[index] = panel ? c->panel_slot + 1 : 0;
    const int picture = shot_wanted(c) && shot_ready(c);
    if (!panel && !counter && !picture) return 0;
    if (counter) draw_counter(c, index);
    if (vk.BeginCommandBuffer(command, &begin)) return 0;
    if (picture) shot_copy(c, command, c->image[index]);
    if (panel || counter) vk.CmdPipelineBarrier(command, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, 0, 0, 0, 1, &barrier);
    if (panel) {
        VkBufferImageCopy menu = { .bufferOffset = (VkDeviceSize)c->panel_slot * KOC_PANEL_WIDTH * KOC_PANEL_HEIGHT * 4 * c->scale * c->scale,
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { c->panel_width, c->panel_height, 1 },
            .imageOffset = { (int32_t)((c->width - c->panel_width) / 2), (int32_t)(c->panel_show == 2 ? c->height / 20 : (c->height - c->panel_height) / 2), 0 } };
        vk.CmdCopyBufferToImage(command, c->panel, c->image[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &menu);
    }
    if (counter) vk.CmdCopyBufferToImage(command, c->buffer, c->image[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barrier.dstAccessMask = 0;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    if (panel || counter) vk.CmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, 0, 0, 0, 1, &barrier);
    if (vk.EndCommandBuffer(command)) return 0;
    for (int i = 0; i < 8; i++) stages[i] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    if (vk.QueueSubmit(queue, 1, &submit, c->done[index])) return 0;
    c->submitted[index] = 1;
    if (picture) { shot.pending = c; shot.index = index; }
    return 1;
}

/* --- Pacing ----------------------------------------------------------------------------------------- */
static void enter(enum pace mode, int trial)
{
    pace.mode = mode; pace.trial = trial; pace.frames = 0; pace.sum = 0;
}

/* After each present: stay in the mode with the better frame rate, and tight when they are equal.
 * The other mode is tried for a moment now and then, less often while it keeps losing. */
static void decide(int64_t time)
{
    double interval = ms(time - pace.last), average;
    pace.last = time;
    if (pace.mode == OFF) {
        if (pacing && pace.all >= warmup) { enter(TIGHT, 0); pace.backoff = 1; pace.next_trial = time + seconds(pace.backoff); }
        return;
    }
    if (++pace.frames <= SKIP) return;
    pace.sum += interval > 60 ? 60 : interval;           /* a loading pause says nothing about the mode */
    average = pace.sum / (pace.frames - SKIP);
    if (pace.trial) {
        /* Tight costs half the frames where it doesn't fit: a few show it. */
        int lost = pace.mode == TIGHT && pace.frames >= SKIP + 6 && average > pace.usual * 1.15;
        if (pace.frames < SKIP + TRIAL && !lost) return;
        /* Loose must be clearly faster to be worth its extra frame of delay. */
        double tight = pace.mode == TIGHT ? average : pace.usual, loose = pace.mode == LOOSE ? average : pace.usual;
        enum pace better = loose < tight * 0.97 ? LOOSE : TIGHT;
        if (better == pace.mode) { pace.backoff = better == LOOSE ? 12 : 5; pace.usual = average; }
        else pace.backoff = pace.backoff < 30 ? pace.backoff * 2 : 60;
        enter(better, 0);
        pace.next_trial = time + seconds(pace.backoff);
        return;
    }
    if (pace.frames - SKIP == 30) {
        /* Tight already gives every refresh of a 120 Hz screen: nothing to gain. A sudden drop is tried at once. */
        int slower = pace.mode == TIGHT && pace.usual > 0 && average > pace.usual * 1.12;
        pace.usual = average;
        enter(pace.mode, 0); pace.frames = SKIP;
        if (pace.mode == TIGHT && average < 8.8) pace.next_trial = time + seconds(5);
        else if (slower && pace.next_trial > time + seconds(1)) pace.next_trial = time;
        if (time >= pace.next_trial) { line.trials++; enter(pace.mode == TIGHT ? LOOSE : TIGHT, 1); }
    }
}

/* Acquires one image ahead of the game. */
static VkResult take(struct chain *c)
{
    uint32_t index = 0;
    VkResult result = vk.AcquireNextImageKHR(c->device, c->handle, 100000000ull, 0, c->acquired, &index);
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) return result;
    vk.WaitForFences(c->device, 1, &c->acquired, VK_TRUE, 1000000000ull);
    vk.ResetFences(c->device, 1, &c->acquired);
    c->held[c->held_count++] = index;
    if (result == VK_SUBOPTIMAL_KHR) c->held_result = result;
    return VK_SUCCESS;
}

static void wait_for_screen(struct chain *c)
{
    /* All images but the one on the screen are free once nothing waits in line. */
    int want = (int)c->count - 1 - (int)c->game_holds - (pace.mode == LOOSE);
    int64_t before = now();
    int first = pace.mode == TIGHT && !line.tight && !pace.trial && pace.all <= warmup + 1;
    while (pace.mode != OFF && !c->broken && (int)c->held_count < want) {
        VkResult result = take(c);
        if (result == VK_TIMEOUT || result == VK_NOT_READY) break;
        if (result != VK_SUCCESS) c->broken = 1;
    }
    double waited = ms(now() - before);
    line.waited += waited;
    if (first && pacing) {
        struct text t = { .n = 0 };
        put(&t, "koc-layer: without pacing, a finished frame waited up to "); tenths(&t, waited); put(&t, " ms for the screen (");
        number(&t, c->count); put(&t, " images)"); say(&t);
    }
}

static void report(int64_t time)
{
    if (!line.from) line.from = fps.from = time;
    fps.frames++; line.frames++; line.tight += pace.mode == TIGHT;
    if (time - fps.from >= seconds(0.5)) {
        fps.shown = (uint32_t)(fps.frames * 1000.0 / ms(time - fps.from) + 0.5); fps.frames = 0; fps.from = time;
    }
    if (time - line.from < seconds(5)) return;
    struct text t = { .n = 0 };
    put(&t, "koc-layer: fps="); tenths(&t, line.frames * 1000.0 / ms(time - line.from));
    put(&t, " mode="); put(&t, pace.mode == TIGHT ? "tight" : pace.mode == LOOSE ? "loose" : "off");
    put(&t, " tight_frames="); number(&t, line.tight * 100ull / line.frames); put(&t, "% spare_ms="); tenths(&t, line.waited / line.frames);
    put(&t, " longest_ms="); tenths(&t, line.longest); put(&t, " trials="); number(&t, line.trials); say(&t);
    memset(&line, 0, sizeof(line)); line.from = time;
}

/* --- The calls the game makes ------------------------------------------------------------------------- */
static VkResult next_image(VkDevice device, const VkAcquireNextImageInfoKHR *info, uint32_t *index, int second)
{
    struct chain *c;
    AcquireSRWLockExclusive(&lock);
    c = find(info->swapchain);
    if (c && c->held_count && present_queue) {
        VkSubmitInfo signal = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .signalSemaphoreCount = info->semaphore != 0, .pSignalSemaphores = &info->semaphore };
        VkResult result = info->semaphore || info->fence ? vk.QueueSubmit(present_queue, 1, &signal, info->fence) : VK_SUCCESS;
        if (result == VK_SUCCESS) {
            *index = c->held[0]; c->held_count--; c->game_holds++;
            for (uint32_t i = 0; i < c->held_count; i++) c->held[i] = c->held[i + 1];
            result = c->held_result;
        }
        ReleaseSRWLockExclusive(&lock);
        return result;
    }
    ReleaseSRWLockExclusive(&lock);
    VkResult result = second ? vk.AcquireNextImage2KHR(device, info, index)
                             : vk.AcquireNextImageKHR(device, info->swapchain, info->timeout, info->semaphore, info->fence, index);
    AcquireSRWLockExclusive(&lock);
    if (c && (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)) c->game_holds++;
    ReleaseSRWLockExclusive(&lock);
    return result;
}

EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkAcquireNextImageKHR(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t *index)
{
    VkAcquireNextImageInfoKHR info = { VK_STRUCTURE_TYPE_ACQUIRE_NEXT_IMAGE_INFO_KHR, 0, swapchain, timeout, semaphore, fence, 1 };
    return next_image(device, &info, index, 0);
}
EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkAcquireNextImage2KHR(VkDevice device, const VkAcquireNextImageInfoKHR *info, uint32_t *index)
{
    return next_image(device, info, index, 1);
}

EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR *info)
{
    VkPresentInfoKHR present = *info;
    AcquireSRWLockExclusive(&lock);
    struct chain *c = info->swapchainCount == 1 ? find(info->pSwapchains[0]) : 0;
    present_queue = queue;
    const int counter = overlay ? (int)__atomic_load_n(&overlay->show_fps, __ATOMIC_ACQUIRE) : show_counter;
    if (shot.pending && !vk.WaitForFences(shot.device, 1, &shot.pending->done[shot.index], VK_TRUE, 0)) shot_answer(1);
    if (c && c->counter && (counter || shot_wanted(c) || (overlay && __atomic_load_n(&overlay->show, __ATOMIC_ACQUIRE))) &&
        add_counter(c, queue, info, info->pImageIndices[0], counter)) {
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &c->drawn[info->pImageIndices[0]];
    }
    VkResult result = vk.QueuePresentKHR(queue, &present);
    if (c && c->game_holds) c->game_holds--;
    if (c && (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)) {
        pace.all++;
        wait_for_screen(c);
        int64_t time = now();
        if (pace.last && ms(time - pace.last) > line.longest) line.longest = ms(time - pace.last);
        report(time);
        if (overlay) { __atomic_store_n(&overlay->fps, fps.shown, __ATOMIC_RELAXED); __atomic_store_n(&overlay->frames, pace.all, __ATOMIC_RELEASE); }
        decide(time);
    }
    ReleaseSRWLockExclusive(&lock);
    return result;
}

static uint32_t black_of(VkFormat format)
{
    switch (format) {
    case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_B8G8R8A8_SRGB: case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_A8B8G8R8_UNORM_PACK32: case VK_FORMAT_A8B8G8R8_SRGB_PACK32: return 0xff000000u;
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_A2R10G10B10_UNORM_PACK32: return 0xc0000000u;
    default: return 0;                                   /* the counter is not drawn in others */
    }
}

EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkCreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR *info, const VkAllocationCallbacks *allocator, VkSwapchainKHR *swapchain)
{
    VkSwapchainCreateInfoKHR changed = *info;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR capabilities =
        (PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)GetProcAddress(driver, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    VkSurfaceCapabilitiesKHR can;
    uint32_t dot = (info->imageExtent.height * 4 + 540) / 1080;
    if (dot < 2) dot = 2;
    if (dot > 16) dot = 16;
    int counter = (show_counter || overlay) && physical && queue_count && black_of(info->imageFormat) && capabilities &&
                  info->imageExtent.width >= (BOX_X + BOX_W) * dot && info->imageExtent.height >= (BOX_Y + BOX_H) * dot &&
                  !capabilities(physical, info->surface, &can) && (can.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    if (counter) changed.imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const int readable = counter && overlay && (can.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    if (readable) changed.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

    AcquireSRWLockExclusive(&lock);
    VkResult result = vk.CreateSwapchainKHR(device, &changed, allocator, swapchain);
    if (result == VK_SUCCESS) {
        struct chain *c = 0;
        VkFenceCreateInfo fence = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        for (int i = 0; i < 4 && !c; i++) if (!chains[i].handle) c = &chains[i];
        if (c) {
            memset(c, 0, sizeof(*c));
            c->device = device; c->count = IMAGES;
            if (vk.GetSwapchainImagesKHR(device, *swapchain, &c->count, c->image) == VK_SUCCESS && c->count >= 2 &&
                vk.CreateFence(device, &fence, 0, &c->acquired) == VK_SUCCESS) {
                c->handle = *swapchain;
                c->black = black_of(info->imageFormat);
                c->counter = counter; c->readable = readable;
                c->dot = dot;
                c->format = info->imageFormat; c->width = info->imageExtent.width; c->height = info->imageExtent.height;
                c->scale = koc_overlay_scale(c->height);
                if (overlay) { __atomic_store_n(&overlay->screen_width, c->width, __ATOMIC_RELEASE); __atomic_store_n(&overlay->screen_height, c->height, __ATOMIC_RELEASE); }
                if (counter && !make_counter(c, queues[0].family)) drop_counter(c);
            }
        }
        struct text t = { .n = 0 };
        put(&t, "koc-layer: swapchain "); number(&t, info->imageExtent.width); put(&t, "x"); number(&t, info->imageExtent.height);
        put(&t, " asked="); number(&t, info->minImageCount); put(&t, " images="); number(&t, c && c->handle ? c->count : 0);
        put(&t, " present_mode="); number(&t, info->presentMode); put(&t, " format="); number(&t, info->imageFormat);
        put(&t, " pacing="); number(&t, (uint64_t)pacing); put(&t, " counter="); number(&t, c && c->counter);
        put(&t, " readable="); number(&t, c && c->readable); say(&t);
    }
    ReleaseSRWLockExclusive(&lock);
    return result;
}

EXPORT VKAPI_ATTR void VKAPI_CALL vkDestroySwapchainKHR(VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks *allocator)
{
    AcquireSRWLockExclusive(&lock);
    struct chain *c = find(swapchain);
    if (c) {
        drop_counter(c);
        vk.DestroyFence(c->device, c->acquired, 0);
        c->handle = 0;
    }
    ReleaseSRWLockExclusive(&lock);
    vk.DestroySwapchainKHR(device, swapchain, allocator);
}

EXPORT VKAPI_ATTR void VKAPI_CALL vkDestroyDevice(VkDevice device, const VkAllocationCallbacks *allocator)
{
    AcquireSRWLockExclusive(&lock);
    if (device && shot.device == device) {
        shot_answer(0);
        /* The title may be in the middle of a picture: a moment at most. */
        for (const int64_t from = now(); __atomic_load_n(&overlay->shot_reading, __ATOMIC_SEQ_CST) && now() - from < seconds(0.2);) __builtin_ia32_pause();
        shot_drop(); memset(&shot, 0, sizeof(shot));
    }
    ReleaseSRWLockExclusive(&lock);
    if (vk.DestroyDevice) vk.DestroyDevice(device, allocator);
}

static void remember(VkQueue queue, uint32_t family)
{
    AcquireSRWLockExclusive(&lock);
    for (uint32_t i = 0; i < queue_count; i++) if (queues[i].queue == queue) queue = 0;
    if (queue && queue_count < 16) { queues[queue_count].queue = queue; queues[queue_count++].family = family; }
    ReleaseSRWLockExclusive(&lock);
}
EXPORT VKAPI_ATTR void VKAPI_CALL vkGetDeviceQueue(VkDevice device, uint32_t family, uint32_t index, VkQueue *queue)
{
    vk.GetDeviceQueue(device, family, index, queue); remember(*queue, family);
}
EXPORT VKAPI_ATTR void VKAPI_CALL vkGetDeviceQueue2(VkDevice device, const VkDeviceQueueInfo2 *info, VkQueue *queue)
{
    vk.GetDeviceQueue2(device, info, queue); remember(*queue, info->queueFamilyIndex);
}

EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice device, const VkDeviceCreateInfo *info, const VkAllocationCallbacks *allocator, VkDevice *made)
{
    PFN_vkCreateDevice create = (PFN_vkCreateDevice)GetProcAddress(driver, "vkCreateDevice");
    VkResult result = create ? create(device, info, allocator, made) : VK_ERROR_INITIALIZATION_FAILED;
    if (result == VK_SUCCESS) {
        AcquireSRWLockExclusive(&lock);
        physical = device; queue_count = 0; present_queue = 0;
#define F(name) vk.name = (PFN_vk##name)real_device_proc(*made, "vk" #name);
        DEVICE_FUNCTIONS(F)
#undef F
        ReleaseSRWLockExclusive(&lock);
    }
    return result;
}

static PFN_vkVoidFunction mine(const char *name)
{
    static const struct { const char *name; void *function; } list[] = {
        { "vkCreateDevice", (void *)vkCreateDevice }, { "vkDestroyDevice", (void *)vkDestroyDevice },
        { "vkGetDeviceQueue", (void *)vkGetDeviceQueue },
        { "vkGetDeviceQueue2", (void *)vkGetDeviceQueue2 }, { "vkCreateSwapchainKHR", (void *)vkCreateSwapchainKHR },
        { "vkDestroySwapchainKHR", (void *)vkDestroySwapchainKHR }, { "vkAcquireNextImageKHR", (void *)vkAcquireNextImageKHR },
        { "vkAcquireNextImage2KHR", (void *)vkAcquireNextImage2KHR }, { "vkQueuePresentKHR", (void *)vkQueuePresentKHR } };
    for (unsigned i = 0; i < sizeof(list) / sizeof(list[0]); i++) if (same(name, list[i].name)) return (PFN_vkVoidFunction)list[i].function;
    return 0;
}
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char *name)
{
    PFN_vkVoidFunction real = real_device_proc(device, name);
    if (same(name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    PFN_vkVoidFunction own = real ? mine(name) : 0;
    return own ? own : real;
}
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char *name)
{
    PFN_vkVoidFunction real = real_instance_proc(instance, name);
    if (same(name, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    if (real && same(name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    PFN_vkVoidFunction own = real ? mine(name) : 0;
    return own ? own : real;
}

int WINAPI entry(void *module, uint32_t reason, void *reserved)
{
    char value[64];
    (void)module; (void)reserved;
    if (reason != 1) return 1;                           /* DLL_PROCESS_ATTACH */
    QueryPerformanceFrequency(&frequency);
    /* winevulkan.dll is an import of this DLL through its forwards on Wine; loading it here is the same module. */
    if (!(driver = LoadLibraryA("winevulkan.dll"))) return 0;
    real_instance_proc = (PFN_vkGetInstanceProcAddr)GetProcAddress(driver, "vkGetInstanceProcAddr");
    real_device_proc = (PFN_vkGetDeviceProcAddr)GetProcAddress(driver, "vkGetDeviceProcAddr");
    if (!real_instance_proc || !real_device_proc) return 0;
    /* The profile's show_fps reaches the game as DXVK's own switch, which a Vulkan game ignores. */
    if (environment("DXVK_HUD", value, sizeof(value)))
        for (char *p = value; *p; p++) if (p[0] == 'f' && p[1] == 'p' && p[2] == 's') show_counter = 1;
    if (environment("PW_KOC_OVERLAY", value, sizeof(value))) {
        uint64_t at = 0;
        for (char *p = value; *p; p++) at = at << 4 | (uint64_t)(*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10);
        overlay = (KocOverlay *)(uintptr_t)at;
        if (overlay && overlay->magic != KOC_OVERLAY_MAGIC) overlay = 0;
    }
    if (environment("PW_KOC_PACE", value, sizeof(value))) pacing = value[0] != '0';
    if (environment("PW_KOC_WARMUP", value, sizeof(value)))
        for (warmup = 0, reason = 0; value[reason] >= '0' && value[reason] <= '9'; reason++) warmup = warmup * 10 + (uint32_t)(value[reason] - '0');
    return 1;
}
