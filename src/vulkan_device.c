#include "vulkan_device.h"
#include "xr_proc.h"
#include <stdlib.h>
#include <string.h>

static VkResult graphics_queue(VkPhysicalDevice physical, uint32_t *index)
{
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, NULL);
    if (!count) return VK_ERROR_FEATURE_NOT_PRESENT;
    VkQueueFamilyProperties *families = calloc(count, sizeof(*families));
    if (!families) return VK_ERROR_OUT_OF_HOST_MEMORY;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families);
    uint32_t i = 0;
    while (i < count && (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !families[i].queueCount))
        ++i;
    free(families);
    if (i == count) return VK_ERROR_FEATURE_NOT_PRESENT;
    *index = i;
    return VK_SUCCESS;
}

static VkResult density_features(VkPhysicalDevice physical,
    VkPhysicalDeviceFragmentDensityMapFeaturesEXT *density)
{
    uint32_t count = 0;
    VkResult result = vkEnumerateDeviceExtensionProperties(physical, NULL, &count, NULL);
    if (result != VK_SUCCESS || !count) return result;
    VkExtensionProperties *extensions = calloc(count, sizeof(*extensions));
    if (!extensions) return VK_ERROR_OUT_OF_HOST_MEMORY;
    result = vkEnumerateDeviceExtensionProperties(physical, NULL, &count, extensions);
    bool available = false;
    if (result == VK_SUCCESS)
        for (uint32_t i = 0; i < count; ++i)
            if (!strcmp(extensions[i].extensionName, VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME))
                available = true;
    free(extensions);
    if (!available) return result;

    VkPhysicalDeviceFeatures2 features = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
        .pNext = density};
    vkGetPhysicalDeviceFeatures2(physical, &features);
    return VK_SUCCESS;
}

static VkExtent2D density_texel_limit(VkInstance instance, VkPhysicalDevice physical)
{
    VkFormatProperties format;
    vkGetPhysicalDeviceFormatProperties(physical, VR_VULKAN_DENSITY_FORMAT, &format);
    if (!((format.optimalTilingFeatures | format.linearTilingFeatures) &
        VK_FORMAT_FEATURE_FRAGMENT_DENSITY_MAP_BIT_EXT))
        return (VkExtent2D){0};

    PFN_vkGetPhysicalDeviceProperties2 query =
        (PFN_vkGetPhysicalDeviceProperties2)vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties2");
    if (!query) return (VkExtent2D){0};
    VkPhysicalDeviceFragmentDensityMapPropertiesEXT density = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_PROPERTIES_EXT,
    };
    VkPhysicalDeviceProperties2 properties = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &density,
    };
    query(physical, &properties);
    return density.maxFragmentDensityTexelSize;
}

XrResult vr_vulkan_device_create(VrVulkanDevice *device, XrInstance instance, XrSystemId system,
    bool request_density, bool allow_subsampled, VkResult *vulkan_result)
{
    if (vulkan_result) *vulkan_result = VK_SUCCESS;
    if (!device || !instance || system == XR_NULL_SYSTEM_ID) return XR_ERROR_VALIDATION_FAILURE;
    if (device->binding.instance || device->binding.device) return XR_ERROR_CALL_ORDER_INVALID;
    PFN_xrGetVulkanGraphicsRequirements2KHR requirements = NULL;
    PFN_xrCreateVulkanInstanceKHR create_instance = NULL;
    PFN_xrGetVulkanGraphicsDevice2KHR get_physical = NULL;
    PFN_xrCreateVulkanDeviceKHR create_device = NULL;
    XrResult result = vr_xr_get_proc(instance, "xrGetVulkanGraphicsRequirements2KHR",
        (PFN_xrVoidFunction *)&requirements);
    if (result != XR_SUCCESS) return result;
    result = vr_xr_get_proc(instance, "xrCreateVulkanInstanceKHR", (PFN_xrVoidFunction *)&create_instance);
    if (result != XR_SUCCESS) return result;
    result = vr_xr_get_proc(instance, "xrGetVulkanGraphicsDevice2KHR", (PFN_xrVoidFunction *)&get_physical);
    if (result != XR_SUCCESS) return result;
    result = vr_xr_get_proc(instance, "xrCreateVulkanDeviceKHR", (PFN_xrVoidFunction *)&create_device);
    if (result != XR_SUCCESS) return result;

    XrGraphicsRequirementsVulkan2KHR versions = {.type = XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR};
    result = requirements(instance, system, &versions);
    if (result != XR_SUCCESS) return result;
    XrVersion api = XR_MAKE_VERSION(1, 1, 0);
    if (api < versions.minApiVersionSupported) api = versions.minApiVersionSupported;
    if (api > versions.maxApiVersionSupported) return XR_ERROR_GRAPHICS_DEVICE_INVALID;

    VrVulkanDevice opened = {
        .binding = {.type = XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR},
        .density = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_FEATURES_EXT},
    };
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "Sven Co-op VR",
        .apiVersion = VK_MAKE_API_VERSION(0, XR_VERSION_MAJOR(api), XR_VERSION_MINOR(api),
                                         XR_VERSION_PATCH(api))};
    VkInstanceCreateInfo vk_instance = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app};
    XrVulkanInstanceCreateInfoKHR create = {.type = XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR,
        .systemId = system, .pfnGetInstanceProcAddr = vkGetInstanceProcAddr, .vulkanCreateInfo = &vk_instance};
    VkResult vk_result = VK_SUCCESS;
    VkInstance handle = VK_NULL_HANDLE;
    result = create_instance(instance, &create, &handle, &vk_result);
    if (XR_SUCCEEDED(result) && vk_result == VK_SUCCESS) opened.binding.instance = handle;
    if (result != XR_SUCCESS || vk_result != VK_SUCCESS || !handle) goto cleanup;

    XrVulkanGraphicsDeviceGetInfoKHR lookup = {.type = XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR,
        .systemId = system, .vulkanInstance = handle};
    result = get_physical(instance, &lookup, &opened.binding.physicalDevice);
    if (result != XR_SUCCESS || !opened.binding.physicalDevice) goto cleanup;

    VkPhysicalDevice physical = opened.binding.physicalDevice;
    vk_result = graphics_queue(physical, &opened.binding.queueFamilyIndex);
    if (vk_result != VK_SUCCESS) goto cleanup;
    if (request_density) {
        vk_result = density_features(physical, &opened.density);
        if (vk_result != VK_SUCCESS) goto cleanup;
    }
    if (opened.density.fragmentDensityMap)
        opened.max_density_texel = density_texel_limit(handle, physical);
    bool use_density = opened.max_density_texel.width && opened.max_density_texel.height &&
        (opened.density.fragmentDensityMapNonSubsampledImages || allow_subsampled);
    opened.subsampled = use_density && !opened.density.fragmentDensityMapNonSubsampledImages;
    if (!use_density)
        opened.density = (VkPhysicalDeviceFragmentDensityMapFeaturesEXT){
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_FEATURES_EXT};

    float priority = 1;
    VkDeviceQueueCreateInfo queue = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = opened.binding.queueFamilyIndex, .queueCount = 1, .pQueuePriorities = &priority};
    const char *extension = VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME;
    VkDeviceCreateInfo vk_device = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = use_density ? &opened.density : NULL, .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queue, .enabledExtensionCount = use_density ? 1 : 0,
        .ppEnabledExtensionNames = use_density ? &extension : NULL};
    XrVulkanDeviceCreateInfoKHR create_info = {.type = XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR,
        .systemId = system, .pfnGetInstanceProcAddr = vkGetInstanceProcAddr,
        .vulkanPhysicalDevice = physical, .vulkanCreateInfo = &vk_device};
    VkDevice logical = VK_NULL_HANDLE;
    result = create_device(instance, &create_info, &logical, &vk_result);
    if (XR_SUCCEEDED(result) && vk_result == VK_SUCCESS) opened.binding.device = logical;
    if (result != XR_SUCCESS || vk_result != VK_SUCCESS || !logical) goto cleanup;
    vkGetDeviceQueue(logical, opened.binding.queueFamilyIndex, 0, &opened.queue);
    if (!opened.queue) goto cleanup;
    *device = opened;
    return XR_SUCCESS;

cleanup:
    vr_vulkan_device_destroy(&opened);
    if (vulkan_result) *vulkan_result = vk_result;
    return result != XR_SUCCESS ? result : XR_ERROR_GRAPHICS_DEVICE_INVALID;
}

VkFormat vr_vulkan_color_format(const int64_t *formats, uint32_t count)
{
    const VkFormat preferred[] = {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_B8G8R8A8_UNORM};
    for (unsigned i = 0; i < sizeof(preferred)/sizeof(*preferred); ++i)
        for (uint32_t j = 0; j < count; ++j)
            if (formats[j] == preferred[i]) return preferred[i];
    return VK_FORMAT_UNDEFINED;
}

void vr_vulkan_device_destroy(VrVulkanDevice *device)
{
    if (device->binding.device) vkDestroyDevice(device->binding.device, NULL);
    if (device->binding.instance) vkDestroyInstance(device->binding.instance, NULL);
    *device = (VrVulkanDevice){0};
}
