#include "vulkan_atlas.h"
#include "vulkan_world.h"
#include <string.h>

static VkResult make_image(VrVulkanAtlas *atlas, VkPhysicalDevice physical, VkExtent2D extent)
{
    const VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    VkFormatProperties properties;
    vkGetPhysicalDeviceFormatProperties(physical, format, &properties);
    const VkFormatFeatureFlags features = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if ((properties.optimalTilingFeatures & features) != features) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    VkDevice device = atlas->device;
    VkImageCreateInfo image = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .format = format,
        .imageType = VK_IMAGE_TYPE_2D, .extent = {extent.width, extent.height, 1},
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT};
    VkResult result = vkCreateImage(device, &image, NULL, &atlas->image);
    if (result != VK_SUCCESS) return result;
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(device, atlas->image, &requirements);
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    uint32_t index = 0;
    while (index < memory.memoryTypeCount && (!(requirements.memoryTypeBits & (1u << index)) ||
           !(memory.memoryTypes[index].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))) ++index;
    if (index == memory.memoryTypeCount) return VK_ERROR_FEATURE_NOT_PRESENT;
    VkMemoryAllocateInfo allocate = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = requirements.size, .memoryTypeIndex = index};
    result = vkAllocateMemory(device, &allocate, NULL, &atlas->memory);
    if (result != VK_SUCCESS) return result;
    result = vkBindImageMemory(device, atlas->image, atlas->memory, 0);
    if (result != VK_SUCCESS) return result;
    VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .viewType = VK_IMAGE_VIEW_TYPE_2D, .image = atlas->image, .format = format,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    return vkCreateImageView(device, &view, NULL, &atlas->view);
}

void vr_vulkan_atlas_set_sky(VrVulkanAtlas *world, const VrVulkanAtlas *sky)
{
    const VrVulkanAtlas *source = sky ? sky : world;
    VkDescriptorImageInfo image = {.sampler = source->sampler, .imageView = source->view,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = world->descriptor, .dstBinding = 2, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &image};
    vkUpdateDescriptorSets(world->device, 1, &write, 0, NULL);
}

static VkResult make_descriptor(VrVulkanAtlas *atlas, VkBuffer lighting)
{
    VkDevice device = atlas->device;
    VkSamplerCreateInfo sampler = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VkResult result = vkCreateSampler(device, &sampler, NULL, &atlas->sampler);
    if (result != VK_SUCCESS) return result;
    const VkDescriptorSetLayoutBinding bindings[] = {
        {.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
        {.binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT},
        {.binding = 2, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
    };
    VkDescriptorSetLayoutCreateInfo layout = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 3, .pBindings = bindings};
    result = vkCreateDescriptorSetLayout(device, &layout, NULL, &atlas->layout);
    if (result != VK_SUCCESS) return result;
    const VkDescriptorPoolSize sizes[] = {
        {.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 2},
        {.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1},
    };
    VkDescriptorPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1, .poolSizeCount = 2, .pPoolSizes = sizes};
    result = vkCreateDescriptorPool(device, &pool, NULL, &atlas->pool);
    if (result != VK_SUCCESS) return result;
    VkDescriptorSetAllocateInfo allocate = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = atlas->pool, .descriptorSetCount = 1, .pSetLayouts = &atlas->layout};
    result = vkAllocateDescriptorSets(device, &allocate, &atlas->descriptor);
    if (result != VK_SUCCESS) return result;
    VkDescriptorImageInfo image = {.sampler = atlas->sampler, .imageView = atlas->view,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorBufferInfo buffer = {.buffer = lighting, .range = sizeof(VrWorldLighting)};
    VkWriteDescriptorSet writes[] = {
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = atlas->descriptor,
         .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
         .pImageInfo = &image},
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = atlas->descriptor,
         .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
         .pBufferInfo = &buffer},
    };
    vkUpdateDescriptorSets(device, 2, writes, 0, NULL);
    vr_vulkan_atlas_set_sky(atlas, NULL);
    return VK_SUCCESS;
}

VkResult vr_vulkan_atlas_create(VrVulkanAtlas *atlas, const VrVulkanDevice *device,
    uint32_t width, uint32_t height, const unsigned char *rgba, VkBuffer lighting)
{
    if (atlas->device || !device->binding.device || !rgba || !width || !height ||
        (size_t)width > SIZE_MAX / height / 4) return VK_ERROR_INITIALIZATION_FAILED;
    VrVulkanAtlas pending = {.device = device->binding.device};
    VkResult result = make_image(&pending, device->binding.physicalDevice, (VkExtent2D){width, height});
    if (result == VK_SUCCESS) result = make_descriptor(&pending, lighting);
    if (result == VK_SUCCESS) result = vr_vulkan_upload_create(&pending.staging, device, width, height);
    if (result == VK_SUCCESS) result = vr_vulkan_upload_stage(&pending.staging, device->binding.physicalDevice);
    if (result == VK_SUCCESS) {
        memcpy(pending.staging.pixels, rgba, (size_t)width*height*4);
        result = vr_vulkan_upload_texture(&pending.staging, pending.image);
    }
    if (result == VK_SUCCESS) *atlas = pending;
    else vr_vulkan_atlas_destroy(&pending);
    return result;
}

void vr_vulkan_atlas_retire_upload(VrVulkanAtlas *atlas)
{
    VrVulkanUpload *staging = &atlas->staging;
    if (staging->pending && vkGetFenceStatus(atlas->device, staging->fence) == VK_SUCCESS)
        vr_vulkan_upload_destroy(staging);
}

VkResult vr_vulkan_atlas_refresh(VrVulkanAtlas *atlas, const unsigned char *rgba, uint32_t rows)
{
    VrVulkanUpload *staging = &atlas->staging;
    if (!rows || rows > staging->extent.height || !rgba) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult result = vr_vulkan_upload_begin(staging, VrVulkanUploadWaitNs);
    if (result != VK_SUCCESS) return result;
    memcpy(staging->pixels, rgba, (size_t)staging->extent.width*rows*4);
    return vr_vulkan_refresh_texture(staging, atlas->image, rows);
}

void vr_vulkan_atlas_destroy(VrVulkanAtlas *atlas)
{
    VkDevice device = atlas->device;
    vr_vulkan_upload_destroy(&atlas->staging);
    if (atlas->pool) vkDestroyDescriptorPool(device, atlas->pool, NULL);
    if (atlas->layout) vkDestroyDescriptorSetLayout(device, atlas->layout, NULL);
    if (atlas->sampler) vkDestroySampler(device, atlas->sampler, NULL);
    if (atlas->view) vkDestroyImageView(device, atlas->view, NULL);
    if (atlas->image) vkDestroyImage(device, atlas->image, NULL);
    if (atlas->memory) vkFreeMemory(device, atlas->memory, NULL);
    *atlas = (VrVulkanAtlas){0};
}
