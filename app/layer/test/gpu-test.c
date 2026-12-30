/* Runs the layer over this PC's real Vulkan driver (copied beside it as winevulkan.dll): a hidden window shows blue
 * frames for three seconds, then one image is read back and its corner, with the counter, saved as counter.bmp. */
#define VK_USE_PLATFORM_WIN32_KHR
#define VK_NO_PROTOTYPES
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <vulkan/vulkan.h>
#define CHECK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS && r_ != VK_SUBOPTIMAL_KHR) { printf("FAILED %d: %s\n", r_, #x); return 1; } } while (0)
#define I(n) PFN_##n n = (PFN_##n)gipa(instance, #n); if (!n) { puts("no " #n); return 1; }
static int W = 1920, H = 1080;                       /* or the height given */
static void barrier(PFN_vkCmdPipelineBarrier f, VkCommandBuffer c, VkImage image, VkImageLayout from, VkImageLayout to)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, ~0u, ~0u, image, { 1, 0, 1, 0, 1 } };
    f(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &b);
}
int main(int argc, char **argv)
{
    if (argc > 1) { H = atoi(argv[1]); W = H * 16 / 9; }
    int dot = (H * 4 + 540) / 1080, bw = 46 * dot, bh = 11 * dot, bx = 8 * dot, by = 6 * dot;
    HMODULE layer = LoadLibraryA("vulkan-1.dll"); if (!layer) { printf("not loaded %lu\n", GetLastError()); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)GetProcAddress(layer, "vkGetInstanceProcAddr");
    const char *ie[] = { "VK_KHR_surface", "VK_KHR_win32_surface" }, *de[] = { "VK_KHR_swapchain" };
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO }; app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ii = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO }; ii.pApplicationInfo = &app; ii.enabledExtensionCount = 2; ii.ppEnabledExtensionNames = ie;
    VkInstance instance; CHECK(((PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance"))(&ii, NULL, &instance));
    I(vkEnumeratePhysicalDevices); I(vkGetPhysicalDeviceProperties); I(vkCreateWin32SurfaceKHR); I(vkCreateDevice); I(vkGetDeviceProcAddr); I(vkGetPhysicalDeviceSurfaceSupportKHR); I(vkGetPhysicalDeviceMemoryProperties); I(vkGetPhysicalDeviceSurfaceCapabilitiesKHR);
    VkPhysicalDevice gpus[8]; uint32_t n = 8; CHECK(vkEnumeratePhysicalDevices(instance, &n, gpus)); VkPhysicalDeviceProperties props; vkGetPhysicalDeviceProperties(gpus[0], &props); printf("GPU: %s\n", props.deviceName);
    HWND window = CreateWindowExA(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "STATIC", "layer test", WS_POPUP, 0, 0, W, H, NULL, NULL, GetModuleHandle(NULL), NULL);
    VkWin32SurfaceCreateInfoKHR wi = { VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR, NULL, 0, GetModuleHandle(NULL), window };
    VkSurfaceKHR surface; CHECK(vkCreateWin32SurfaceKHR(instance, &wi, NULL, &surface)); VkBool32 can; CHECK(vkGetPhysicalDeviceSurfaceSupportKHR(gpus[0], 0, surface, &can));
    float one = 1; VkDeviceQueueCreateInfo qi = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, 0, 1, &one };
    VkDeviceCreateInfo di = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO }; di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi; di.enabledExtensionCount = 1; di.ppEnabledExtensionNames = de;
    VkDevice device; CHECK(vkCreateDevice(gpus[0], &di, NULL, &device));
#define D(n) PFN_##n n = (PFN_##n)vkGetDeviceProcAddr(device, #n); if (!n) { puts("no " #n); return 1; }
    D(vkGetDeviceQueue); D(vkCreateSwapchainKHR); D(vkGetSwapchainImagesKHR); D(vkAcquireNextImageKHR); D(vkQueuePresentKHR); D(vkQueueSubmit); D(vkCreateSemaphore); D(vkCreateFence); D(vkWaitForFences); D(vkResetFences); D(vkDeviceWaitIdle); D(vkDestroySwapchainKHR);
    D(vkCreateCommandPool); D(vkAllocateCommandBuffers); D(vkBeginCommandBuffer); D(vkEndCommandBuffer); D(vkCmdPipelineBarrier); D(vkCmdClearColorImage); D(vkCmdCopyImageToBuffer); D(vkCreateBuffer); D(vkGetBufferMemoryRequirements); D(vkAllocateMemory); D(vkBindBufferMemory); D(vkMapMemory);
    VkQueue queue; vkGetDeviceQueue(device, 0, 0, &queue);
    VkSurfaceCapabilitiesKHR caps; CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpus[0], surface, &caps));
    VkSwapchainCreateInfoKHR si = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR }; si.surface = surface; si.minImageCount = caps.minImageCount > 3 ? caps.minImageCount : 3; si.imageFormat = VK_FORMAT_B8G8R8A8_UNORM; si.imageExtent = caps.currentExtent; si.imageArrayLayers = 1;
    si.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT; si.preTransform = caps.currentTransform; si.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR; si.presentMode = VK_PRESENT_MODE_FIFO_KHR; si.clipped = VK_FALSE;
    VkSwapchainKHR chain; CHECK(vkCreateSwapchainKHR(device, &si, NULL, &chain)); VkImage images[8]; n = 8; CHECK(vkGetSwapchainImagesKHR(device, chain, &n, images));
    VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, 0 }; VkCommandPool pool; CHECK(vkCreateCommandPool(device, &pi, NULL, &pool));
    VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 8 }; VkCommandBuffer cmd[8]; CHECK(vkAllocateCommandBuffers(device, &ai, cmd));
    VkSemaphore got[8], drawn[8]; VkFence done[8]; VkSemaphoreCreateInfo sem = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }; VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT };
    for (int k = 0; k < 8; k++) { CHECK(vkCreateSemaphore(device, &sem, NULL, &got[k])); CHECK(vkCreateSemaphore(device, &sem, NULL, &drawn[k])); CHECK(vkCreateFence(device, &fi, NULL, &done[k])); }
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO }; bi.size = W * H * 4; bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT; VkBuffer buffer; CHECK(vkCreateBuffer(device, &bi, NULL, &buffer));
    VkMemoryRequirements need; vkGetBufferMemoryRequirements(device, buffer, &need); VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(gpus[0], &mp); uint32_t type = 0; while (!((need.memoryTypeBits >> type & 1) && (mp.memoryTypes[type].propertyFlags & 6) == 6)) type++;
    VkMemoryAllocateInfo ma = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, need.size, type }; VkDeviceMemory memory; CHECK(vkAllocateMemory(device, &ma, NULL, &memory)); CHECK(vkBindBufferMemory(device, buffer, memory, 0)); uint32_t *pixels; CHECK(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, (void **)&pixels));
    DWORD start = GetTickCount(); uint32_t frame = 0, seen = 0; int last = 0;
    for (; !last; frame++) {
        uint32_t k = frame % 4, index; last = GetTickCount() - start > 3000 && frame > 30;
        CHECK(vkWaitForFences(device, 1, &done[k], 1, ~0ull)); CHECK(vkResetFences(device, 1, &done[k])); CHECK(vkAcquireNextImageKHR(device, chain, ~0ull, got[k], VK_NULL_HANDLE, &index));
        VkCommandBufferBeginInfo cb = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; CHECK(vkBeginCommandBuffer(cmd[k], &cb));
        if (last && (seen >> index & 1)) { /* what was shown last time, with the counter on it */
            VkBufferImageCopy copy = { 0, 0, 0, { 1, 0, 0, 1 }, { 0, 0, 0 }, { si.imageExtent.width, si.imageExtent.height, 1 } };
            barrier(vkCmdPipelineBarrier, cmd[k], images[index], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            vkCmdCopyImageToBuffer(cmd[k], images[index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
            barrier(vkCmdPipelineBarrier, cmd[k], images[index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        } else {
            VkClearColorValue blue = { { 0.1f, 0.2f, 0.8f, 1 } }; VkImageSubresourceRange all = { 1, 0, 1, 0, 1 };
            barrier(vkCmdPipelineBarrier, cmd[k], images[index], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            vkCmdClearColorImage(cmd[k], images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &blue, 1, &all);
            barrier(vkCmdPipelineBarrier, cmd[k], images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        }
        seen |= 1u << index; CHECK(vkEndCommandBuffer(cmd[k])); VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 1, &got[k], &stage, 1, &cmd[k], 1, &drawn[index] }; CHECK(vkQueueSubmit(queue, 1, &submit, done[k]));
        VkPresentInfoKHR present = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, NULL, 1, &drawn[index], 1, &chain, &index, NULL }; CHECK(vkQueuePresentKHR(queue, &present));
        MSG m; while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
    }
    CHECK(vkDeviceWaitIdle(device)); uint32_t white = 0, black = 0, blue = 0, w = si.imageExtent.width, h = si.imageExtent.height;
    for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) { uint32_t p = pixels[y * w + x] & 0xffffff; int in = (int)x >= bx && (int)x < bx + bw && (int)y >= by && (int)y < by + bh; if (in) { white += p == 0xffffff; black += p == 0; } else blue += p != 0 && p != 0xffffff; }
    printf("%ux%u ", w, h); printf("RESULT frames=%u in 3 s, box white=%u black=%u of %u, outside untouched=%d\n", frame, white, black, bw * bh, blue == w * h - bw * bh);
    BITMAPFILEHEADER fh = { 0x4d42, 54 + w * h * 4, 0, 0, 54 }; BITMAPINFOHEADER ih = { 40, (LONG)w, -(LONG)h, 1, 32 }; FILE *f = fopen("counter.bmp", "wb"); fwrite(&fh, 14, 1, f); fwrite(&ih, 40, 1, f); fwrite(pixels, 4, w * h, f); fclose(f);
    vkDestroySwapchainKHR(device, chain, NULL); CHECK(vkDeviceWaitIdle(device)); puts("closed cleanly");
    return !(white + black == bw * bh && white > 300 && blue == w * h - bw * bh);
}
