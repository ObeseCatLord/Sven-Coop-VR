#include "vulkan_depth.h"

#include <stdlib.h>

static bool use_depth, dynamic_density, fail_second_framebuffer, msaa;
static unsigned passes, views, framebuffers, begun, masked;
static VkImageView attached_depth;
static VkRenderPass active_pass;
static VkFramebuffer active_framebuffer[4];
static unsigned external_depth_count, expected_framebuffer = 1;
static bool attachment_image, attachment_memory, attachment_view, fail_attachment_view;
static unsigned alloc_attempts, memory_type;
static VkResult lazy_failure;

#define CHECK(condition) do { if (!(condition)) abort(); } while (0)
#define HANDLE(type, index) ((type)(uintptr_t)(index))

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceImageFormatProperties(VkPhysicalDevice physical,
    VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage,
    VkImageCreateFlags flags, VkImageFormatProperties *limits)
{
    (void)physical;
    CHECK(format == VK_FORMAT_D32_SFLOAT && type == VK_IMAGE_TYPE_2D && tiling == VK_IMAGE_TILING_OPTIMAL);
    CHECK(usage == (VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT));
    CHECK(flags == VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT);
    *limits = (VkImageFormatProperties){.maxExtent = {1280, 720, 1}, .sampleCounts = VK_SAMPLE_COUNT_1_BIT};
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateImage(VkDevice device, const VkImageCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkImage *image)
{
    (void)device;
    (void)allocator;
    CHECK(!attachment_image && info->format == VK_FORMAT_D32_SFLOAT);
    CHECK(info->flags == VK_IMAGE_CREATE_SUBSAMPLED_BIT_EXT && (info->usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT));
    attachment_image = true;
    *image = HANDLE(VkImage, 50);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vkGetImageMemoryRequirements(VkDevice device, VkImage image,
    VkMemoryRequirements *requirements)
{
    (void)device;
    CHECK(attachment_image && image == HANDLE(VkImage, 50));
    *requirements = (VkMemoryRequirements){.size = 4096, .memoryTypeBits = 3};
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice physical,
    VkPhysicalDeviceMemoryProperties *properties)
{
    (void)physical;
    *properties = (VkPhysicalDeviceMemoryProperties){.memoryTypeCount = 2,
        .memoryTypes = {{VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0},
            {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT, 1}}};
}

VKAPI_ATTR VkResult VKAPI_CALL vkAllocateMemory(VkDevice device, const VkMemoryAllocateInfo *info,
    const VkAllocationCallbacks *allocator, VkDeviceMemory *memory)
{
    (void)device;
    (void)allocator;
    CHECK(attachment_image && !attachment_memory && info->allocationSize == 4096);
    CHECK(alloc_attempts < 2 && info->memoryTypeIndex == (alloc_attempts == 0 ? 1u : 0u));
    ++alloc_attempts;
    memory_type = info->memoryTypeIndex;
    if (memory_type == 1 && lazy_failure != VK_SUCCESS) {
        *memory = HANDLE(VkDeviceMemory, 90);
        return lazy_failure;
    }
    attachment_memory = true;
    *memory = HANDLE(VkDeviceMemory, 60);
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkBindImageMemory(VkDevice device, VkImage image, VkDeviceMemory memory,
    VkDeviceSize offset)
{
    (void)device;
    CHECK(attachment_image && attachment_memory && image == HANDLE(VkImage, 50) &&
        memory == HANDLE(VkDeviceMemory, 60) && !offset);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyImage(VkDevice device, VkImage image, const VkAllocationCallbacks *allocator)
{
    (void)device;
    (void)allocator;
    CHECK(attachment_image && !attachment_view && image == HANDLE(VkImage, 50));
    attachment_image = false;
}

VKAPI_ATTR void VKAPI_CALL vkFreeMemory(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks *allocator)
{
    (void)device;
    (void)allocator;
    CHECK(!attachment_image && attachment_memory && memory == HANDLE(VkDeviceMemory, 60));
    attachment_memory = false;
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateRenderPass(VkDevice device, const VkRenderPassCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkRenderPass *pass)
{
    (void)device;
    (void)allocator;
    const VkRenderPassFragmentDensityMapCreateInfoEXT *density = info->pNext;
    uint32_t resolve = 1u + use_depth;
    uint32_t index = resolve + msaa;
    CHECK(density && density->sType == VK_STRUCTURE_TYPE_RENDER_PASS_FRAGMENT_DENSITY_MAP_CREATE_INFO_EXT);
    CHECK(density->fragmentDensityMapAttachment.attachment == index);
    CHECK(density->fragmentDensityMapAttachment.layout == VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT);
    CHECK(info->attachmentCount == index + 1 && info->subpassCount == 1);
    CHECK(info->pAttachments[0].finalLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkSampleCountFlagBits samples = msaa ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
    CHECK(info->pAttachments[0].samples == samples);
    if (use_depth) {
        CHECK(info->pAttachments[1].samples == samples);
        CHECK(info->pAttachments[1].loadOp == VK_ATTACHMENT_LOAD_OP_CLEAR);
        CHECK(info->pAttachments[1].storeOp ==
            (external_depth_count ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE));
        CHECK(info->pAttachments[1].initialLayout ==
            (external_depth_count ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED));
    }
    CHECK((info->pSubpasses[0].pResolveAttachments != NULL) == msaa);
    if (msaa) {
        CHECK(info->pSubpasses[0].pResolveAttachments->attachment == resolve);
        CHECK(info->pAttachments[0].initialLayout == VK_IMAGE_LAYOUT_UNDEFINED);
        CHECK(info->pAttachments[0].storeOp == VK_ATTACHMENT_STORE_OP_DONT_CARE);
        CHECK(info->pAttachments[resolve].samples == VK_SAMPLE_COUNT_1_BIT);
        CHECK(info->pAttachments[resolve].storeOp == VK_ATTACHMENT_STORE_OP_STORE);
        CHECK(info->pAttachments[resolve].format == info->pAttachments[0].format);
    }
    CHECK(info->pAttachments[index].loadOp == VK_ATTACHMENT_LOAD_OP_LOAD);
    CHECK(info->pAttachments[index].storeOp == VK_ATTACHMENT_STORE_OP_DONT_CARE);
    CHECK(info->pAttachments[index].format == VK_FORMAT_R8G8_UNORM);
    CHECK((info->pSubpasses[0].pDepthStencilAttachment != NULL) == use_depth);
    if (use_depth) CHECK(info->pSubpasses[0].pDepthStencilAttachment->attachment == 1);
    ++passes;
    active_pass = *pass = HANDLE(VkRenderPass, 1);
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateImageView(VkDevice device, const VkImageViewCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkImageView *view)
{
    (void)device;
    (void)allocator;
    uintptr_t image = (uintptr_t)info->image;
    if (image == 50) {
        CHECK(attachment_image && attachment_memory && !attachment_view && info->format == VK_FORMAT_D32_SFLOAT);
        CHECK(info->subresourceRange.aspectMask == VK_IMAGE_ASPECT_DEPTH_BIT);
        if (fail_attachment_view) {
            *view = HANDLE(VkImageView, 91);
            return VK_ERROR_OUT_OF_DEVICE_MEMORY;
        }
        attachment_view = true;
        *view = attached_depth;
        return VK_SUCCESS;
    }
    bool density = (image & 1u) == 0;
    CHECK(info->format == (density ? VK_FORMAT_R8G8_UNORM : VK_FORMAT_R8G8B8A8_SRGB));
    CHECK(info->flags == (density && dynamic_density ? VK_IMAGE_VIEW_CREATE_FRAGMENT_DENSITY_MAP_DYNAMIC_BIT_EXT : 0));
    ++views;
    *view = HANDLE(VkImageView, image + 10u);
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateFramebuffer(VkDevice device, const VkFramebufferCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkFramebuffer *framebuffer)
{
    (void)device;
    (void)allocator;
    unsigned slot = framebuffers;
    unsigned color_index = external_depth_count ? slot / external_depth_count : slot;
    CHECK(color_index < 2 && info->renderPass == active_pass);
    CHECK(info->width == 1280 && info->height == 720 && info->layers == 1);
    CHECK(info->attachmentCount == 2u + use_depth + msaa);
    unsigned color = msaa ? 1u + use_depth : 0;
    CHECK(info->pAttachments[color] == HANDLE(VkImageView, 11u + 2u * color_index));
    if (msaa) CHECK(info->pAttachments[0] == HANDLE(VkImageView, 30));
    CHECK(info->pAttachments[info->attachmentCount - 1] == HANDLE(VkImageView, 12u + 2u * color_index));
    if (use_depth) CHECK(info->pAttachments[1] == (external_depth_count ?
        HANDLE(VkImageView, 40u + slot % external_depth_count) : attached_depth));
    if (fail_second_framebuffer && slot == 1) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    active_framebuffer[slot] = *framebuffer = HANDLE(VkFramebuffer, slot + 1u);
    ++framebuffers;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vkCmdBeginRenderPass(VkCommandBuffer commands,
    const VkRenderPassBeginInfo *begin, VkSubpassContents contents)
{
    CHECK(commands == HANDLE(VkCommandBuffer, 1) && contents == VK_SUBPASS_CONTENTS_INLINE);
    CHECK(begin->framebuffer == active_framebuffer[expected_framebuffer] && begin->renderPass == active_pass);
    CHECK(begin->renderArea.extent.width == 1280 && begin->renderArea.extent.height == 720);
    CHECK(begin->clearValueCount == (use_depth ? 2u : 1u));
    if (use_depth) CHECK(begin->pClearValues[1].depthStencil.depth == 1.0f);
    ++begun;
}

VKAPI_ATTR void VKAPI_CALL vkCmdClearAttachments(VkCommandBuffer commands,
    uint32_t attachment_count, const VkClearAttachment *attachments,
    uint32_t rect_count, const VkClearRect *rects)
{
    CHECK(commands == HANDLE(VkCommandBuffer, 1) && begun > masked);
    CHECK(attachment_count == 1 && rect_count == 4);
    const VkClearAttachment *color = &attachments[0];
    CHECK(color->aspectMask == VK_IMAGE_ASPECT_COLOR_BIT && color->colorAttachment == 0);
    CHECK(color->clearValue.color.float32[0] == 0 && color->clearValue.color.float32[1] == 0 &&
        color->clearValue.color.float32[2] == 0 && color->clearValue.color.float32[3] == 1);
    const VkRect2D expected[] = {
        {{0,0},{1280,180}}, {{0,540},{1280,180}},
        {{0,180},{320,360}}, {{960,180},{320,360}},
    };
    for (unsigned i = 0; i < rect_count; ++i) {
        CHECK(rects[i].baseArrayLayer == 0 && rects[i].layerCount == 1);
        CHECK(rects[i].rect.offset.x == expected[i].offset.x && rects[i].rect.offset.y == expected[i].offset.y);
        CHECK(rects[i].rect.extent.width == expected[i].extent.width &&
            rects[i].rect.extent.height == expected[i].extent.height);
    }
    ++masked;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyFramebuffer(VkDevice device, VkFramebuffer framebuffer,
    const VkAllocationCallbacks *allocator)
{
    (void)device;
    (void)allocator;
    unsigned slot = (unsigned)(uintptr_t)framebuffer - 1u;
    CHECK(slot < sizeof(active_framebuffer)/sizeof(*active_framebuffer) && active_framebuffer[slot] == framebuffer);
    active_framebuffer[slot] = VK_NULL_HANDLE;
    --framebuffers;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyImageView(VkDevice device, VkImageView view,
    const VkAllocationCallbacks *allocator)
{
    (void)device;
    (void)allocator;
    if (view == attached_depth) {
        CHECK(attachment_view && !framebuffers);
        attachment_view = false;
        return;
    }
    CHECK((uintptr_t)view >= 11 && (uintptr_t)view <= 14);
    --views;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyRenderPass(VkDevice device, VkRenderPass pass,
    const VkAllocationCallbacks *allocator)
{
    (void)device;
    (void)allocator;
    CHECK(pass == active_pass && !framebuffers && !views);
    active_pass = VK_NULL_HANDLE;
    --passes;
}

int main(void)
{
    VrVulkanEyeImage images[2] = {
        {HANDLE(VkImage, 1), HANDLE(VkImage, 2), {80, 45}},
        {HANDLE(VkImage, 3), HANDLE(VkImage, 4), {80, 45}},
    };
    VrVulkanEye eye = {.images = images, .count = 2, .color_format = VK_FORMAT_R8G8B8A8_SRGB,
        .extent = {1280, 720}};
    VrVulkanEyeTargets targets = {0};
    VrVulkanEyeTargetInfo info = {
        .density_features = {.fragmentDensityMap = VK_TRUE},
        .max_density_texel = {16, 16},
        .density_format = VK_FORMAT_R8G8_UNORM,
        .density_layout = VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT,
    };
    VkDevice device = HANDLE(VkDevice, 1);
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_ERROR_FEATURE_NOT_PRESENT);
    CHECK(!passes && !views && !framebuffers);

    info.density_features.fragmentDensityMapNonSubsampledImages = VK_TRUE;
    info.max_density_texel.width = 0;
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_ERROR_FEATURE_NOT_PRESENT);
    info.max_density_texel.width = 16;
    /* Reject one undersized map before touching Vulkan, even at a partial texel. */
    ++eye.extent.height;
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_ERROR_INITIALIZATION_FAILED);
    --eye.extent.height;
    --images[1].density_extent.width;
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_ERROR_INITIALIZATION_FAILED);
    ++images[1].density_extent.width;
    CHECK(!passes && !views && !framebuffers);
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_SUCCESS);
    CHECK(vr_vulkan_eye_begin(&targets, 1, HANDLE(VkCommandBuffer, 1), (VkClearColorValue){0}));
    vr_vulkan_eye_mask(HANDLE(VkCommandBuffer, 1), targets.extent, 0);
    CHECK(masked + 1 == begun);
    vr_vulkan_eye_mask(HANDLE(VkCommandBuffer, 1), targets.extent, .5f);
    CHECK(masked == begun);
    CHECK(!vr_vulkan_eye_begin(&targets, 2, HANDLE(VkCommandBuffer, 1), (VkClearColorValue){0}));
    vr_vulkan_eye_targets_destroy(&targets);
    CHECK(!targets.device && begun == 1 && !passes && !views && !framebuffers);

    attached_depth = HANDLE(VkImageView, 20);
    info.depth_view = attached_depth;
    info.depth_format = VK_FORMAT_D32_SFLOAT;
    info.density_features.fragmentDensityMapNonSubsampledImages = VK_FALSE;
    info.density_features.fragmentDensityMapDynamic = VK_TRUE;
    eye.subsampled = use_depth = dynamic_density = true;
    fail_second_framebuffer = true;
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_ERROR_OUT_OF_DEVICE_MEMORY);
    CHECK(!targets.device && !passes && !views && !framebuffers);

    fail_second_framebuffer = false;
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_SUCCESS);
    CHECK(vr_vulkan_eye_begin(&targets, 1, HANDLE(VkCommandBuffer, 1), (VkClearColorValue){0}));
    vr_vulkan_eye_mask(HANDLE(VkCommandBuffer, 1), targets.extent, 0);
    CHECK(masked + 1 == begun);
    vr_vulkan_eye_mask(HANDLE(VkCommandBuffer, 1), targets.extent, .5f);
    CHECK(masked == begun);
    vr_vulkan_eye_targets_destroy(&targets);
    CHECK(!targets.device && begun == 2 && !passes && !views && !framebuffers);

    msaa = true;
    info.samples = VK_SAMPLE_COUNT_4_BIT;
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_ERROR_INITIALIZATION_FAILED);
    info.multisampled_color = HANDLE(VkImageView, 30);
    fail_second_framebuffer = true;
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_ERROR_OUT_OF_DEVICE_MEMORY);
    CHECK(!targets.device && !passes && !views && !framebuffers);
    fail_second_framebuffer = false;
    CHECK(vr_vulkan_eye_targets_create(&targets, device, &eye, &info) == VK_SUCCESS);
    CHECK(targets.samples == VK_SAMPLE_COUNT_4_BIT);
    CHECK(vr_vulkan_eye_begin(&targets, 1, HANDLE(VkCommandBuffer, 1), (VkClearColorValue){0}));
    vr_vulkan_eye_mask(HANDLE(VkCommandBuffer, 1), targets.extent, .5f);
    CHECK(masked == begun);
    vr_vulkan_eye_targets_destroy(&targets);
    CHECK(!targets.device && begun == 3 && !passes && !views && !framebuffers);

    VrVulkanDevice renderer = {.binding.device = device,
        .max_density_texel = {16, 16}, .density.fragmentDensityMap = VK_TRUE};
    VrVulkanAttachments owned = {0};
    msaa = dynamic_density = false;
    const VkResult allocation_results[] = {VK_SUCCESS, VK_ERROR_OUT_OF_DEVICE_MEMORY, VK_ERROR_DEVICE_LOST};
    for (unsigned i = 0; i < sizeof(allocation_results)/sizeof(*allocation_results); ++i) {
        alloc_attempts = 0;
        lazy_failure = allocation_results[i];
        VkResult result = vr_vulkan_render_targets_create(&targets, &owned, &renderer, &eye, true, VK_SAMPLE_COUNT_1_BIT);
        if (lazy_failure == VK_ERROR_DEVICE_LOST) {
            CHECK(result == VK_ERROR_DEVICE_LOST && alloc_attempts == 1 && !owned.device && !targets.device);
        } else {
            bool used_fallback = lazy_failure != VK_SUCCESS;
            CHECK(result == VK_SUCCESS && alloc_attempts == (used_fallback ? 2u : 1u));
            CHECK(memory_type == (used_fallback ? 0u : 1u) && targets.depth && attachment_view);
            vr_vulkan_render_targets_destroy(&targets, &owned);
        }
        CHECK(!attachment_image && !attachment_memory && !attachment_view && !passes && !views && !framebuffers);
    }
    alloc_attempts = 0;
    lazy_failure = VK_SUCCESS;
    fail_attachment_view = true;
    CHECK(vr_vulkan_render_targets_create(&targets, &owned, &renderer, &eye, true, VK_SAMPLE_COUNT_1_BIT) ==
        VK_ERROR_OUT_OF_DEVICE_MEMORY);
    CHECK(alloc_attempts == 1 && !owned.device && !targets.device);
    CHECK(!attachment_image && !attachment_memory && !attachment_view && !passes && !views && !framebuffers);

    VkImageView depth_views[] = {HANDLE(VkImageView, 40), HANDLE(VkImageView, 41)};
    VrVulkanDepthSwapchain swapchain = {.format = VK_FORMAT_D32_SFLOAT, .views = depth_views, .count = 2};
    external_depth_count = 2;
    CHECK(vr_vulkan_render_targets_with_depth(&targets, &renderer, &eye, true, &swapchain) == VK_SUCCESS);
    CHECK(framebuffers == 4);
    CHECK(!vr_vulkan_eye_begin(&targets, 1, HANDLE(VkCommandBuffer, 1), (VkClearColorValue){0}));
    CHECK(!vr_vulkan_eye_begin_depth(&targets, 1, 2, HANDLE(VkCommandBuffer, 1), (VkClearColorValue){0}));
    expected_framebuffer = 2;
    CHECK(vr_vulkan_eye_begin_depth(&targets, 1, 0, HANDLE(VkCommandBuffer, 1), (VkClearColorValue){0}));
    expected_framebuffer = 1;
    CHECK(vr_vulkan_eye_begin_depth(&targets, 0, 1, HANDLE(VkCommandBuffer, 1), (VkClearColorValue){0}));
    vr_vulkan_eye_targets_destroy(&targets);
    CHECK(!attachment_image && !attachment_memory && !attachment_view && !passes && !views && !framebuffers);
    return 0;
}
