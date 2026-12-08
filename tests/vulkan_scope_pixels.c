#include "vulkan_scope_pixels.h"
#include "view_axes.h"
#include "vulkan_scene.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    const VrImage *target;
    uint32_t index;
    unsigned span;
    bool ready;
} ViewPixels;

typedef struct {
    VrVulkanUpload commands;
    VkBuffer buffer;
    VkDeviceMemory memory;
    const unsigned char *pixels;
    ViewPixels views[3];
    bool failed;
} ScopeReadback;

static ScopeReadback *readback;

bool probe_scope_readback_requested(void)
{
    return getenv("SVENVR_PROBE_SCOPE_MAGNIFICATION") != NULL;
}

static ViewPixels *find_view(XrSwapchain swapchain)
{
    if (readback)
        for (unsigned i = 0; i < 3; ++i)
            if (swapchain == readback->views[i].target->swapchain) return &readback->views[i];
    return NULL;
}

void probe_scope_acquire(XrSwapchain swapchain, uint32_t index)
{
    ViewPixels *view = find_view(swapchain);
    if (view) view->index = index;
}

static bool make_readback(ScopeReadback *reader, VrSession *vr)
{
    unsigned width = 0, height = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const VrImage *target = i < 2 ? &vr->eyes[i] : &vr->scope;
        reader->views[i].target = target;
        if (!target->swapchain || !target->vk_images || target->width <= 0 || target->height <= 0)
            return false;
        if ((unsigned)target->width > width) width = target->width;
        if ((unsigned)target->height > height) height = target->height;
    }
    if (vr_vulkan_upload_create(&reader->commands, &vr->vulkan, width, height) != VK_SUCCESS) return false;
    VkDevice device = reader->commands.device;
    VkBufferCreateInfo buffer = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = (VkDeviceSize)width * height * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    if (vkCreateBuffer(device, &buffer, NULL, &reader->buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, reader->buffer, &requirements);
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(vr->vulkan.binding.physicalDevice, &properties);
    const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if (!(requirements.memoryTypeBits & (1u << i)) ||
            (properties.memoryTypes[i].propertyFlags & host) != host) continue;
        VkMemoryAllocateInfo info = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize = requirements.size, .memoryTypeIndex = i};
        void *pixels = NULL;
        if (vkAllocateMemory(device, &info, NULL, &reader->memory) != VK_SUCCESS ||
            vkBindBufferMemory(device, reader->buffer, reader->memory, 0) != VK_SUCCESS ||
            vkMapMemory(device, reader->memory, 0, VK_WHOLE_SIZE, 0, &pixels) != VK_SUCCESS) return false;
        reader->pixels = pixels;
        return true;
    }
    return false;
}

static bool read_view(ScopeReadback *reader, ViewPixels *view)
{
    const VrImage *target = view->target;
    VrVulkanUpload *commands = &reader->commands;
    VkCommandBuffer cmd = commands->commands;
    if (view->index >= target->count) return false;
    VkResult result = vkResetCommandBuffer(cmd, 0);
    if (result != VK_SUCCESS) {
        fprintf(stderr, "Readback command reset failed (%d).\n", (int)result);
        return false;
    }
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    result = vkBeginCommandBuffer(cmd, &begin);
    if (result != VK_SUCCESS) {
        fprintf(stderr, "Readback command recording failed (%d).\n", (int)result);
        return false;
    }
    VkImageMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = target->vk_images[view->index].image, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, NULL, 0, NULL, 1, &barrier);
    VkBufferImageCopy region = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {(uint32_t)target->width, (uint32_t)target->height, 1}};
    vkCmdCopyImageToBuffer(cmd, barrier.image, barrier.newLayout, reader->buffer, 1, &region);
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        0, 0, NULL, 0, NULL, 1, &barrier);
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd};
    result = vkEndCommandBuffer(cmd);
    if (result == VK_SUCCESS) result = vkResetFences(commands->device, 1, &commands->fence);
    if (result == VK_SUCCESS) result = vkQueueSubmit(commands->queue, 1, &submit, commands->fence);
    if (result != VK_SUCCESS) {
        fprintf(stderr, "Readback command submission failed (%d).\n", (int)result);
        return false;
    }
    commands->pending = true;
    /* The software driver may compile its first BSP and scope pipelines on this draw. */
    result = vr_vulkan_upload_begin(commands, UINT64_C(3000000000));
    if (result != VK_SUCCESS) {
        fprintf(stderr, "Readback fence wait failed (%d).\n", (int)result);
        return false;
    }

    const bool lens = view == &reader->views[2];
    unsigned low = target->width, high = 0;
    for (unsigned y = 0; y < (unsigned)target->height; ++y) {
        const unsigned char *row = reader->pixels + 4 * ((size_t)y * target->width);
        for (unsigned x = 0; x < (unsigned)target->width; ++x) {
            const unsigned char *p = row + 4*x;
            /* The small peripheral marker can share every pixel with the world at 4x MSAA. */
            bool marker = lens ? p[0] > 235 && p[1] < 12 && p[2] > 235
                : p[0] > p[1] + 100 && p[2] > p[1] + 100;
            if (marker && p[3] > 250) {
                if (x < low) low = x;
                if (x > high) high = x;
            }
        }
    }
    view->span = low <= high ? high - low + 1 : 0;
    if (lens) {
        const unsigned char *pixels = reader->pixels;
        size_t center = 4 * ((size_t)(target->height/2) * target->width + target->width/2);
        const unsigned char *ring = pixels + center + 4*(target->width*48/100);
        if (pixels[3] || pixels[center+3] != 255 || ring[3] != 255 || ring[0] || ring[1] || ring[2]) {
            fprintf(stderr, "Native scope alpha at corner, center, and ring: %u, %u, %u. Ring color: %u %u %u.\n",
                pixels[3], pixels[center+3], ring[3], ring[0], ring[1], ring[2]);
            return false;
        }
    }
    return true;
}

void probe_scope_release(XrSwapchain swapchain)
{
    ViewPixels *view = find_view(swapchain);
    if (view && !readback->failed) {
        view->ready = read_view(readback, view);
        readback->failed = !view->ready;
        if (!view->ready) fprintf(stderr, "Readback failed for view %td.\n", view - readback->views);
    }
}

bool probe_scope_magnification(VrSession *vr, const float origin[3], const float eyes[2][3],
    const float matrices[2][16], float pitch, float yaw, float far_plane)
{
    enum { Crossbow = 6 };
    const float depth = 24;
    const double stock_tangent = vr_scope_tangent(40, 90);
    float right[3], up[3], forward[3];
    vr_world_view_axes(pitch, yaw, 0, right, up, forward);
    const float corners[][2] = {{-.05f,.12f},{.29f,.12f},{.29f,.34f},{-.05f,.12f},{.29f,.34f},{-.05f,.34f}};
    VrWorldVertex marker[6] = {0};
    for (unsigned i = 0; i < 6; ++i) {
        marker[i].color[0] = marker[i].color[2] = 1;
        for (unsigned axis = 0; axis < 3; ++axis)
            marker[i].position[axis] = origin[axis] + depth * (forward[axis] +
                (float)stock_tangent * (corners[i][0]*right[axis] + corners[i][1]*up[axis]));
    }
    VrStudioFrame studio = {.vertices = marker, .count = 6};
    ScopeReadback reader = {0};
    unsigned spans[2][3];
    bool passed = false;
    if (!make_readback(&reader, vr)) goto done;
    readback = &reader;
    VrScopeStick zoom = {0};
    for (unsigned frame = 0; frame < 2; ++frame) {
        if (frame) {
            for (unsigned step = 0; step < 3; ++step) {
                vr_scope_stick(&zoom, Crossbow, true, true, (VrMoveAxes){0});
                vr_scope_stick(&zoom, Crossbow, true, true, (VrMoveAxes){.forward = 1});
            }
            if (!vr_begin_frame(vr) || !vr->render) goto done;
        }
        float scope[16];
        float tangent = (float)vr_scope_lens_tangent(&zoom, Crossbow, stock_tangent);
        if (!vr_world_scope_projection(scope, origin, pitch, yaw, tangent, far_plane)) goto done;
        for (unsigned i = 0; i < 3; ++i) reader.views[i].ready = false;
        bool stereo = vr_vulkan_scene_draw(vr, matrices, eyes, NULL, NULL, &studio, scope, origin, 2, 0, NULL, NULL, NULL);
        bool scoped = stereo && vr->scope_ready;
        bool submitted = vr_end_frame(vr, stereo, false);
        if (!submitted || !scoped || reader.failed) {
            fprintf(stderr, "Probe frame %u submitted %d, scope ready %d, readback failed %d.\n",
                frame, submitted, scoped, reader.failed);
            goto done;
        }
        for (unsigned i = 0; i < 3; ++i) {
            if (!reader.views[i].ready) {
                fprintf(stderr, "Probe frame %u did not read back view %u.\n", frame, i);
                goto done;
            }
            spans[frame][i] = reader.views[i].span;
        }
    }
    printf("Scope marker spans %u and %u pixels. Left-eye spans %u and %u. Right-eye spans %u and %u.\n",
        spans[0][2], spans[1][2], spans[0][0], spans[1][0], spans[0][1], spans[1][1]);
    passed = spans[0][0] && spans[0][0] < 10 && spans[0][1] && spans[0][1] < 10 && spans[0][2] > 30 &&
        spans[0][0] == spans[1][0] && spans[0][1] == spans[1][1] &&
        fabsf((float)spans[1][2] / spans[0][2] - 2) < .05f;
done:
    readback = NULL;
    VkDevice device = reader.commands.device;
    if (reader.commands.pending) vkDeviceWaitIdle(device);
    if (reader.pixels) vkUnmapMemory(device, reader.memory);
    if (reader.buffer) vkDestroyBuffer(device, reader.buffer, NULL);
    if (reader.memory) vkFreeMemory(device, reader.memory, NULL);
    vr_vulkan_upload_destroy(&reader.commands);
    if (!passed) fputs("Native scope magnification or surrounding view pixels were incorrect.\n", stderr);
    return passed;
}
