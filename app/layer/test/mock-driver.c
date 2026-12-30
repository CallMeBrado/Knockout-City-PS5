/* A stand-in for winevulkan.dll that behaves like the console's frame queue: frames are shown in order, one a
 * refresh, and an image is free again only when another has replaced it on the screen. Times are real.
 * MOCK_IMAGES, MOCK_HZ and MOCK_GPU_US set it up. It counts misuse: waiting for a semaphore nobody signals,
 * signalling one twice, or holding more images than Vulkan allows. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#undef max
static double max(double a, double b) { return a > b ? a : b; } /* the macro would call await() twice */
#define OUT __declspec(dllexport)
typedef struct { int pending; double at; } Sync;
static struct { int held, used; double done, shown; } image[8];
static CRITICAL_SECTION lock; static LARGE_INTEGER hz; static int images, errors, commands_real; static double period, gpu_ms, gpu_free, last_shown, frame_start;
static double delays; static unsigned frames; static char memory[1 << 20];
static double now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * 1000.0 / hz.QuadPart; }
static int number(const char *n, int d) { const char *v = getenv(n); return v ? atoi(v) : d; }
static void bad(const char *what) { errors++; if (errors < 6) printf("  MISUSE: %s\n", what); }
OUT void mock_start(double t) { frame_start = t; }
OUT void mock_result(double *delay, unsigned *count, int *misuse) { EnterCriticalSection(&lock); *delay = frames ? delays / frames : 0; *count = frames; *misuse = errors; delays = 0; frames = 0; LeaveCriticalSection(&lock); }

static VkResult VKAPI_CALL CreateFence(VkDevice d, const VkFenceCreateInfo *i, const void *a, VkFence *f) { *f = (VkFence)calloc(1, sizeof(Sync)); return 0; }
static void VKAPI_CALL DestroyFence(VkDevice d, VkFence f, const void *a) { free((void *)f); }
static VkResult VKAPI_CALL CreateSemaphore_(VkDevice d, const VkSemaphoreCreateInfo *i, const void *a, VkSemaphore *f) { *f = (VkSemaphore)calloc(1, sizeof(Sync)); return 0; }
static void VKAPI_CALL DestroySemaphore(VkDevice d, VkSemaphore f, const void *a) { free((void *)f); }
static VkResult VKAPI_CALL WaitForFences(VkDevice d, uint32_t n, const VkFence *f, VkBool32 all, uint64_t timeout)
{
    double end = now() + timeout / 1e6; Sync *s = (Sync *)f[0];
    if (!s->pending) bad("waiting for a fence nobody signals");
    while (s->pending && now() < s->at) { if (now() > end) return VK_TIMEOUT; Sleep(0); }
    return s->pending ? 0 : VK_TIMEOUT;
}
static VkResult VKAPI_CALL ResetFences(VkDevice d, uint32_t n, const VkFence *f) { ((Sync *)f[0])->pending = 0; return 0; }
static void signal(void *h, double at, const char *what) { Sync *s = h; if (s->pending) bad(what); s->pending = 1; s->at = at; }
static double await(void *h, const char *what) { Sync *s = h; if (!s->pending) bad(what); s->pending = 0; return s->at; }

static VkResult VKAPI_CALL QueueSubmit(VkQueue q, uint32_t n, const VkSubmitInfo *i, VkFence f)
{
    EnterCriticalSection(&lock);
    double ready = max(now(), gpu_free);
    for (uint32_t k = 0; k < i->waitSemaphoreCount; k++) ready = max(ready, await((void *)i->pWaitSemaphores[k], "a submit waits for a semaphore nobody signals"));
    if (i->commandBufferCount) ready += i->pCommandBuffers[0] == (VkCommandBuffer)77 ? gpu_ms : 0.05;
    gpu_free = ready;
    for (uint32_t k = 0; k < i->signalSemaphoreCount; k++) signal((void *)i->pSignalSemaphores[k], ready, "a semaphore signalled twice");
    if (f) signal((void *)f, ready, "a fence signalled twice");
    LeaveCriticalSection(&lock); return 0;
}
static VkResult VKAPI_CALL Acquire(VkDevice d, VkSwapchainKHR c, uint64_t timeout, VkSemaphore s, VkFence f, uint32_t *index)
{
    double end = now() + timeout / 1e6;
    for (;;) {
        EnterCriticalSection(&lock);
        double t = now(); int screen = -1, held = 0, best = -1;
        for (int i = 0; i < images; i++) { held += image[i].held; if (image[i].used && image[i].shown <= t && (screen < 0 || image[i].shown > image[screen].shown)) screen = i; }
        for (int i = 0; i < images; i++) if (!image[i].held && i != screen && (!image[i].used || image[i].shown <= t) && (best < 0 || image[i].shown < image[best].shown)) best = i;
        if (best >= 0) {
            if (held + 1 > images - 1) bad("more images held than Vulkan allows");
            image[best].held = 1; *index = best;
            if (s) signal((void *)s, t, "an acquire signals a semaphore twice");
            if (f) signal((void *)f, t, "an acquire signals a fence twice");
            LeaveCriticalSection(&lock); return 0;
        }
        LeaveCriticalSection(&lock);
        if (now() >= end) return VK_TIMEOUT;
        Sleep(0);
    }
}
static VkResult VKAPI_CALL Acquire2(VkDevice d, const VkAcquireNextImageInfoKHR *i, uint32_t *index) { return Acquire(d, i->swapchain, i->timeout, i->semaphore, i->fence, index); }
static VkResult VKAPI_CALL Present(VkQueue q, const VkPresentInfoKHR *p)
{
    EnterCriticalSection(&lock);
    int i = p->pImageIndices[0]; double done = now();
    if (!image[i].held) bad("presenting an image nobody holds");
    for (uint32_t k = 0; k < p->waitSemaphoreCount; k++) done = max(done, await((void *)p->pWaitSemaphores[k], "a present waits for a semaphore nobody signals"));
    double after = max(done, last_shown + period * 0.5), shown = (floor(after / period) + 1) * period;
    image[i].held = 0; image[i].used = 1; image[i].done = done; image[i].shown = last_shown = shown;
    delays += shown - frame_start; frames++;
    LeaveCriticalSection(&lock); return 0;
}
static VkResult VKAPI_CALL CreateSwapchain(VkDevice d, const VkSwapchainCreateInfoKHR *i, const void *a, VkSwapchainKHR *c)
{ static uintptr_t next = 100; memset(image, 0, sizeof(image)); *c = (VkSwapchainKHR)++next; if (getenv("DXVK_HUD") && !(i->imageUsage & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) bad("no copy usage for the counter"); return 0; }
static void VKAPI_CALL DestroySwapchain(VkDevice d, VkSwapchainKHR c, const void *a) { }
static VkResult VKAPI_CALL Images(VkDevice d, VkSwapchainKHR c, uint32_t *n, VkImage *list) { if (list) for (int i = 0; i < images; i++) list[i] = (VkImage)(uintptr_t)(i + 1); *n = images; return 0; }
static void VKAPI_CALL GetQueue(VkDevice d, uint32_t f, uint32_t i, VkQueue *q) { *q = (VkQueue)5; }
static void VKAPI_CALL GetQueue2(VkDevice d, const VkDeviceQueueInfo2 *i, VkQueue *q) { *q = (VkQueue)5; }
static VkResult VKAPI_CALL CreatePool(VkDevice d, const void *i, const void *a, VkCommandPool *p) { *p = (VkCommandPool)6; return 0; }
static VkResult VKAPI_CALL Allocate(VkDevice d, const VkCommandBufferAllocateInfo *i, VkCommandBuffer *c) { for (uint32_t k = 0; k < i->commandBufferCount; k++) c[k] = (VkCommandBuffer)(uintptr_t)(k + 10); return 0; }
static VkResult VKAPI_CALL CreateBuffer(VkDevice d, const VkBufferCreateInfo *i, const void *a, VkBuffer *b) { if (i->size > sizeof(memory)) bad("buffer too big"); *b = (VkBuffer)8; return 0; }
static void VKAPI_CALL Requirements(VkDevice d, VkBuffer b, VkMemoryRequirements *r) { r->size = sizeof(memory); r->alignment = 16; r->memoryTypeBits = 2; }
static VkResult VKAPI_CALL AllocateMemory(VkDevice d, const VkMemoryAllocateInfo *i, const void *a, VkDeviceMemory *m) { if (i->memoryTypeIndex != 1) bad("wrong memory type"); *m = (VkDeviceMemory)9; return 0; }
static VkResult VKAPI_CALL Map(VkDevice d, VkDeviceMemory m, VkDeviceSize o, VkDeviceSize s, VkFlags f, void **p) { *p = memory; return 0; }
static VkResult VKAPI_CALL zero(void) { return 0; }

OUT VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice p, const VkDeviceCreateInfo *i, const VkAllocationCallbacks *a, VkDevice *d) { *d = (VkDevice)3; return 0; }
OUT void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice p, VkPhysicalDeviceMemoryProperties *m) { memset(m, 0, sizeof(*m)); m->memoryTypeCount = 2; m->memoryTypes[0].propertyFlags = 1; m->memoryTypes[1].propertyFlags = 6; }
OUT VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice p, VkSurfaceKHR s, VkSurfaceCapabilitiesKHR *c) { memset(c, 0, sizeof(*c)); c->supportedUsageFlags = 0x1f; return 0; }
OUT PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice d, const char *n)
{
    static const struct { const char *n; void *f; } list[] = { { "vkCreateFence", CreateFence }, { "vkDestroyFence", DestroyFence }, { "vkCreateSemaphore", CreateSemaphore_ },
        { "vkDestroySemaphore", DestroySemaphore }, { "vkWaitForFences", WaitForFences }, { "vkResetFences", ResetFences }, { "vkQueueSubmit", QueueSubmit }, { "vkAcquireNextImageKHR", Acquire },
        { "vkAcquireNextImage2KHR", Acquire2 }, { "vkQueuePresentKHR", Present }, { "vkCreateSwapchainKHR", CreateSwapchain }, { "vkDestroySwapchainKHR", DestroySwapchain },
        { "vkGetSwapchainImagesKHR", Images }, { "vkGetDeviceQueue", GetQueue }, { "vkGetDeviceQueue2", GetQueue2 }, { "vkCreateCommandPool", CreatePool }, { "vkAllocateCommandBuffers", Allocate },
        { "vkCreateBuffer", CreateBuffer }, { "vkGetBufferMemoryRequirements", Requirements }, { "vkAllocateMemory", AllocateMemory }, { "vkMapMemory", Map } };
    for (int i = 0; i < _countof(list); i++) if (!strcmp(n, list[i].n)) return (PFN_vkVoidFunction)list[i].f;
    return strncmp(n, "vkMissing", 9) ? (PFN_vkVoidFunction)zero : NULL;
}
OUT PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance i, const char *n) { return !strcmp(n, "vkCreateDevice") ? (PFN_vkVoidFunction)vkCreateDevice : vkGetDeviceProcAddr(0, n); }
OUT void VKAPI_CALL vkCmdDraw(VkCommandBuffer c, uint32_t a, uint32_t b, uint32_t d, uint32_t e) { }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void *r)
{
    if (reason == 1) { InitializeCriticalSection(&lock); QueryPerformanceFrequency(&hz); images = number("MOCK_IMAGES", 3); period = number("MOCK_HZ", 60) == 120 ? 1000 / 119.88 : 1000 / 59.94; gpu_ms = number("MOCK_GPU_US", 5000) / 1000.0; }
    return TRUE;
}
