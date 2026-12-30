/* Plays the game's part against mock-driver.c through the layer: reads the "controller" (the start of a frame),
 * works, acquires, submits, presents. Prints frame rate, controller-to-screen delay and misuse.
 *   pace-test CPU_US SECONDS [recreate|double] */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
static double now(void) { static LARGE_INTEGER hz; LARGE_INTEGER t; if (!hz.QuadPart) QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&t); return t.QuadPart * 1000.0 / hz.QuadPart; }
#define GET(name) PFN_##name name = (PFN_##name)vkGetDeviceProcAddr(device, #name)
int main(int argc, char **argv)
{
    double cpu = atoi(argv[1]) / 1000.0, seconds = atof(argv[2]); const char *extra = argc > 3 ? argv[3] : "";
    timeBeginPeriod(1);
    HMODULE layer = LoadLibraryA("vulkan-1.dll"), mock = GetModuleHandleA("winevulkan.dll");
    if (!layer || !mock) { printf("not loaded: %lu\n", GetLastError()); return 2; }
    void (*mock_start)(double) = (void *)GetProcAddress(mock, "mock_start"); void (*mock_result)(double *, unsigned *, int *) = (void *)GetProcAddress(mock, "mock_result");
    PFN_vkGetInstanceProcAddr gipa = (void *)GetProcAddress(layer, "vkGetInstanceProcAddr");
    if (GetProcAddress(layer, "vkCmdDraw") != GetProcAddress(mock, "vkCmdDraw")) { puts("forwards do not work"); return 2; }
    if (gipa((VkInstance)1, "vkMissing") || (void *)gipa((VkInstance)1, "vkQueuePresentKHR") != (void *)GetProcAddress(layer, "vkQueuePresentKHR")) { puts("lookup is wrong"); return 2; }
    VkDevice device; ((PFN_vkCreateDevice)gipa((VkInstance)1, "vkCreateDevice"))((VkPhysicalDevice)1, NULL, NULL, &device);
    PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)gipa((VkInstance)1, "vkGetDeviceProcAddr");
    GET(vkGetDeviceQueue); GET(vkCreateSwapchainKHR); GET(vkDestroySwapchainKHR); GET(vkAcquireNextImageKHR); GET(vkQueuePresentKHR); GET(vkQueueSubmit); GET(vkCreateSemaphore);
    VkQueue queue; vkGetDeviceQueue(device, 0, 0, &queue);
    VkSwapchainCreateInfoKHR info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR }; info.minImageCount = 2; info.imageExtent.width = 1920; info.imageExtent.height = 1080; info.imageFormat = VK_FORMAT_B8G8R8A8_UNORM; info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    VkSwapchainKHR chain; vkCreateSwapchainKHR(device, &info, NULL, &chain);
    VkSemaphore got[16], drawn[16]; VkSemaphoreCreateInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    for (int i = 0; i < 16; i++) { vkCreateSemaphore(device, &si, NULL, &got[i]); vkCreateSemaphore(device, &si, NULL, &drawn[i]); }
    double begin = now(), half = 0, delay; unsigned count = 0, frame = 0; int misuse = 0, recreated = 0, ahead = !strcmp(extra, "double"); uint32_t ready[2]; int have = 0;
    while (now() - begin < seconds * 1000) {
        double start = now(); mock_start(start);
        if (!half && start - begin > seconds * 500) { mock_result(&delay, &count, &misuse); half = start; }
        if (!strcmp(extra, "recreate") && !recreated && start - begin > seconds * 300) { vkDestroySwapchainKHR(device, chain, NULL); vkCreateSwapchainKHR(device, &info, NULL, &chain); recreated = 1; }
        while (now() - start < cpu) { }
        while (have < 1 + ahead) { VkResult r = vkAcquireNextImageKHR(device, chain, ~0ull, got[(frame + have) % 16], 0, &ready[have]); if (r) { printf("acquire %d\n", r); return 3; } have++; }
        VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT; VkCommandBuffer work = (VkCommandBuffer)77;
        VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 1, &got[frame % 16], &stage, 1, &work, 1, &drawn[frame % 16] };
        if (vkQueueSubmit(queue, 1, &submit, 0)) return 3;
        VkPresentInfoKHR present = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, NULL, 1, &drawn[frame % 16], 1, &chain, &ready[0], NULL };
        if (vkQueuePresentKHR(queue, &present)) return 3;
        ready[0] = ready[1]; have--; frame++;
    }
    mock_result(&delay, &count, &misuse); double fps = count * 1000.0 / (now() - half);
    printf("RESULT fps=%.1f delay_ms=%.1f misuse=%d frames=%u\n", fps, delay, misuse, frame);
    vkDestroySwapchainKHR(device, chain, NULL); return misuse != 0;
}
