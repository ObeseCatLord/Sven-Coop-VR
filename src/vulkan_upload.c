#include "vulkan_upload.h"

static uint32_t memory_type(VkPhysicalDevice physical, uint32_t allowed, bool *coherent)
{
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(physical, &properties);
    uint32_t fallback = UINT32_MAX, uncached = UINT32_MAX;
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        VkMemoryPropertyFlags flags = properties.memoryTypes[i].propertyFlags;
        if (!(allowed & (1u << i)) || !(flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) continue;
        if (flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) {
            /* OpenGL reads captured pixels into this memory and the CPU edits them. */
            if (flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) {
                *coherent = true;
                return i;
            }
            if (uncached == UINT32_MAX) uncached = i;
        } else fallback = i;
    }
    *coherent = uncached != UINT32_MAX;
    return *coherent ? uncached : fallback;
}

VkResult vr_vulkan_upload_create(VrVulkanUpload *upload, const VrVulkanDevice *device,
    uint32_t width, uint32_t height)
{
    if (upload->device || !device->binding.device || !width || !height ||
        (size_t)width > SIZE_MAX / 4 / height)
        return VK_ERROR_INITIALIZATION_FAILED;
    VrVulkanUpload pending = {.device = device->binding.device, .queue = device->queue,
        .extent = {width, height}};
    VkDevice logical = pending.device;
    VkCommandPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = device->binding.queueFamilyIndex};
    VkResult result = vkCreateCommandPool(logical, &pool, NULL, &pending.pool);
    if (result != VK_SUCCESS) goto fail;
    VkCommandBufferAllocateInfo commands = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = pending.pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
    result = vkAllocateCommandBuffers(logical, &commands, &pending.commands);
    if (result != VK_SUCCESS) goto fail;
    VkFenceCreateInfo fence = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    result = vkCreateFence(logical, &fence, NULL, &pending.fence);
    if (result != VK_SUCCESS) goto fail;
    *upload = pending;
    return VK_SUCCESS;

fail:
    vr_vulkan_upload_destroy(&pending);
    return result;
}

VkResult vr_vulkan_upload_stage(VrVulkanUpload *upload, VkPhysicalDevice physical)
{
    if (!upload->device || !physical) return VK_ERROR_INITIALIZATION_FAILED;
    if (upload->pixels) return VK_SUCCESS;

    VkDevice device = upload->device;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    bool coherent = false;
    void *pixels;
    VkBufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = (VkDeviceSize)upload->extent.width * upload->extent.height * 4,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    VkResult result = vkCreateBuffer(device, &info, NULL, &buffer);
    if (result != VK_SUCCESS) return result;
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, buffer, &requirements);
    uint32_t index = memory_type(physical, requirements.memoryTypeBits, &coherent);
    if (index == UINT32_MAX) {
        result = VK_ERROR_FEATURE_NOT_PRESENT;
        goto fail;
    }
    VkMemoryAllocateInfo allocate = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = requirements.size, .memoryTypeIndex = index};
    result = vkAllocateMemory(device, &allocate, NULL, &memory);
    if (result != VK_SUCCESS) goto fail;
    result = vkBindBufferMemory(device, buffer, memory, 0);
    if (result != VK_SUCCESS) goto fail;
    result = vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &pixels);
    if (result != VK_SUCCESS) goto fail;

    upload->buffer = buffer;
    upload->memory = memory;
    upload->coherent = coherent;
    upload->pixels = pixels;
    return VK_SUCCESS;
fail:
    vkDestroyBuffer(device, buffer, NULL);
    if (memory) vkFreeMemory(device, memory, NULL);
    return result;
}

VkResult vr_vulkan_upload_begin(VrVulkanUpload *upload, uint64_t timeout)
{
    if (!upload->fence) return VK_ERROR_INITIALIZATION_FAILED;
    if (!upload->pending) return VK_SUCCESS;
    VkResult result = vkWaitForFences(upload->device, 1, &upload->fence, VK_TRUE, timeout);
    if (result == VK_SUCCESS) upload->pending = false;
    return result;
}

static VkResult upload_image(VrVulkanUpload *upload, VkImage image, bool sampled, bool refresh, uint32_t rows)
{
    if (upload->pending || !image || !upload->pixels || !rows || rows > upload->extent.height)
        return VK_ERROR_INITIALIZATION_FAILED;
    if (!upload->coherent) {
        VkMappedMemoryRange range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory = upload->memory, .size = VK_WHOLE_SIZE};
        VkResult result = vkFlushMappedMemoryRanges(upload->device, 1, &range);
        if (result != VK_SUCCESS) return result;
    }
    VkCommandBuffer cmd = upload->commands;
    VkResult result = vkResetCommandBuffer(cmd, 0);
    if (result != VK_SUCCESS) return result;
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    result = vkBeginCommandBuffer(cmd, &begin);
    if (result != VK_SUCCESS) return result;

    VkImageMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = sampled ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkPipelineStageFlags source_stage = sampled ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT :
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (refresh) {
        barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        source_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    }
    vkCmdPipelineBarrier(cmd, source_stage,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
    VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {upload->extent.width, rows, 1}};
    vkCmdCopyBufferToImage(cmd, upload->buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = sampled ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = sampled ? VK_ACCESS_SHADER_READ_BIT :
        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
        sampled ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        0, 0, NULL, 0, NULL, 1, &barrier);
    result = vkEndCommandBuffer(cmd);
    if (result != VK_SUCCESS) return result;
    result = vkResetFences(upload->device, 1, &upload->fence);
    if (result != VK_SUCCESS) return result;
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &cmd};
    result = vkQueueSubmit(upload->queue, 1, &submit, upload->fence);
    upload->pending = result == VK_SUCCESS;
    return result;
}

VkResult vr_vulkan_upload_submit(VrVulkanUpload *upload, VkImage image)
{
    return upload_image(upload, image, false, false, upload->extent.height);
}

VkResult vr_vulkan_upload_texture(VrVulkanUpload *upload, VkImage image)
{
    return upload_image(upload, image, true, false, upload->extent.height);
}

VkResult vr_vulkan_refresh_texture(VrVulkanUpload *upload, VkImage image, uint32_t rows)
{
    return upload_image(upload, image, true, true, rows);
}

void vr_vulkan_upload_destroy(VrVulkanUpload *upload)
{
    VkDevice device = upload->device;
    if (upload->fence) vkDestroyFence(device, upload->fence, NULL);
    if (upload->pool) vkDestroyCommandPool(device, upload->pool, NULL);
    if (upload->pixels) vkUnmapMemory(device, upload->memory);
    if (upload->buffer) vkDestroyBuffer(device, upload->buffer, NULL);
    if (upload->memory) vkFreeMemory(device, upload->memory, NULL);
    *upload = (VrVulkanUpload){0};
}
