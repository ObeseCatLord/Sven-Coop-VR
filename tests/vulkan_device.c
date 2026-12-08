#include "vulkan_device.h"
#include <string.h>

static const XrInstance xr = (XrInstance)(uintptr_t)1;
static const VkInstance vk = (VkInstance)(uintptr_t)2;
static const VkPhysicalDevice physical = (VkPhysicalDevice)(uintptr_t)3;
static const VkDevice logical = (VkDevice)(uintptr_t)4;
static const VkQueue graphics = (VkQueue)(uintptr_t)5;
static bool have_extension, have_non_subsampled, fail_device, expect_density;
static bool have_density_format = true;
static XrResult device_result = XR_SUCCESS;
static bool lost_proc;
static unsigned instance_destroyed, device_destroyed, created, queues;

static XrResult XRAPI_CALL requirements(XrInstance instance, XrSystemId system,
    XrGraphicsRequirementsVulkan2KHR *out)
{
    if (instance != xr || system != 1 || out->type != XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR)
        return XR_ERROR_VALIDATION_FAILURE;
    out->minApiVersionSupported = XR_MAKE_VERSION(1, 2, 0);
    out->maxApiVersionSupported = XR_MAKE_VERSION(1, 3, 0);
    return XR_SUCCESS;
}

static XrResult XRAPI_CALL create_instance(XrInstance instance, const XrVulkanInstanceCreateInfoKHR *info,
    VkInstance *out, VkResult *result)
{
    if (instance != xr || info->systemId != 1 ||
        info->vulkanCreateInfo->pApplicationInfo->apiVersion != VK_API_VERSION_1_2)
        return XR_ERROR_VALIDATION_FAILURE;
    *out = vk;
    ++created;
    *result = VK_SUCCESS;
    return XR_SUCCESS;
}

static XrResult XRAPI_CALL get_physical(XrInstance instance, const XrVulkanGraphicsDeviceGetInfoKHR *info,
    VkPhysicalDevice *out)
{
    if (instance != xr || info->systemId != 1 || info->vulkanInstance != vk)
        return XR_ERROR_VALIDATION_FAILURE;
    *out = physical;
    return XR_SUCCESS;
}

static XrResult XRAPI_CALL create_device(XrInstance instance, const XrVulkanDeviceCreateInfoKHR *info,
    VkDevice *out, VkResult *result)
{
    const VkDeviceCreateInfo *create = info->vulkanCreateInfo;
    if (instance != xr || info->vulkanPhysicalDevice != physical ||
        create->queueCreateInfoCount != 1 || create->pQueueCreateInfos->queueFamilyIndex != 1)
        return XR_ERROR_VALIDATION_FAILURE;
    if (expect_density) {
        const VkPhysicalDeviceFragmentDensityMapFeaturesEXT *feature = create->pNext;
        if (create->enabledExtensionCount != 1 || !feature || !feature->fragmentDensityMap ||
            !feature->fragmentDensityMapDynamic ||
            feature->fragmentDensityMapNonSubsampledImages != have_non_subsampled ||
            strcmp(create->ppEnabledExtensionNames[0], VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME))
            return XR_ERROR_VALIDATION_FAILURE;
    } else if (create->enabledExtensionCount || create->pNext) {
        return XR_ERROR_VALIDATION_FAILURE;
    }
    *result = fail_device ? VK_ERROR_INITIALIZATION_FAILED : VK_SUCCESS;
    *out = fail_device ? VK_NULL_HANDLE : logical;
    return device_result;
}

XRAPI_ATTR XrResult XRAPI_CALL xrGetInstanceProcAddr(XrInstance instance, const char *name,
    PFN_xrVoidFunction *out)
{
    if (instance != xr) return XR_ERROR_HANDLE_INVALID;
    if (lost_proc && !strcmp(name, "xrGetVulkanGraphicsDevice2KHR")) return XR_ERROR_INSTANCE_LOST;
    if (!strcmp(name, "xrGetVulkanGraphicsRequirements2KHR")) *out = (PFN_xrVoidFunction)requirements;
    else if (!strcmp(name, "xrCreateVulkanInstanceKHR")) *out = (PFN_xrVoidFunction)create_instance;
    else if (!strcmp(name, "xrGetVulkanGraphicsDevice2KHR")) *out = (PFN_xrVoidFunction)get_physical;
    else if (!strcmp(name, "xrCreateVulkanDeviceKHR")) *out = (PFN_xrVoidFunction)create_device;
    else return XR_ERROR_FUNCTION_UNSUPPORTED;
    return XR_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice device,
    uint32_t *count, VkQueueFamilyProperties *out)
{
    *count = device == physical ? 2 : 0;
    if (*count && out) {
        out[0] = (VkQueueFamilyProperties){.queueFlags = VK_QUEUE_TRANSFER_BIT, .queueCount = 1};
        out[1] = (VkQueueFamilyProperties){.queueFlags = VK_QUEUE_GRAPHICS_BIT, .queueCount = 1};
    }
}

VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(VkPhysicalDevice device,
    const char *layer, uint32_t *count, VkExtensionProperties *out)
{
    if (device != physical || layer) return VK_ERROR_INITIALIZATION_FAILED;
    *count = have_extension ? 1 : 0;
    if (out && *count) strcpy(out[0].extensionName, VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFeatures2(VkPhysicalDevice device,
    VkPhysicalDeviceFeatures2 *features)
{
    VkPhysicalDeviceFragmentDensityMapFeaturesEXT *density = features->pNext;
    if (device != physical || !density || density->sType !=
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_FEATURES_EXT) return;
    density->fragmentDensityMap = VK_TRUE;
    density->fragmentDensityMapDynamic = VK_TRUE;
    density->fragmentDensityMapNonSubsampledImages = have_non_subsampled;
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice device,
    VkFormat format, VkFormatProperties *out)
{
    *out = (VkFormatProperties){0};
    if (device == physical && format == VR_VULKAN_DENSITY_FORMAT && have_density_format)
        out->optimalTilingFeatures = VK_FORMAT_FEATURE_FRAGMENT_DENSITY_MAP_BIT_EXT;
}

static void VKAPI_CALL properties2(VkPhysicalDevice device, VkPhysicalDeviceProperties2 *out)
{
    VkPhysicalDeviceFragmentDensityMapPropertiesEXT *density = out->pNext;
    if (device == physical && out->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 &&
        density && density->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_PROPERTIES_EXT)
        density->maxFragmentDensityTexelSize = (VkExtent2D){16, 8};
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char *name)
{
    if (instance == vk && !strcmp(name, "vkGetPhysicalDeviceProperties2"))
        return (PFN_vkVoidFunction)properties2;
    return NULL;
}

VKAPI_ATTR void VKAPI_CALL vkGetDeviceQueue(VkDevice device, uint32_t family, uint32_t index,
    VkQueue *out)
{
    ++queues;
    *out = device == logical && family == 1 && index == 0 ? graphics : VK_NULL_HANDLE;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyDevice(VkDevice device, const VkAllocationCallbacks *allocator)
{
    if (device == logical && !allocator) ++device_destroyed;
}

VKAPI_ATTR void VKAPI_CALL vkDestroyInstance(VkInstance instance, const VkAllocationCallbacks *allocator)
{
    if (instance == vk && !allocator) ++instance_destroyed;
}

int main(void)
{
    VrVulkanDevice device = {0};
    VkResult vk_result;
    if (XR_FAILED(vr_vulkan_device_create(&device, xr, 1, true, true, &vk_result)) ||
        device.density.fragmentDensityMap || device.allow_subsampled || device.queue != graphics ||
        device.binding.physicalDevice != physical ||
        device.binding.type != XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR)
        return 1;
    if (vr_vulkan_device_create(&device, xr, 1, true, true, NULL) != XR_ERROR_CALL_ORDER_INVALID)
        return 2;
    vr_vulkan_device_destroy(&device);

    have_extension = true;
    if (XR_FAILED(vr_vulkan_device_create(&device, xr, 1, true, false, NULL)) ||
        device.density.fragmentDensityMap || device.allow_subsampled) return 3;
    vr_vulkan_device_destroy(&device);

    expect_density = true;
    if (XR_FAILED(vr_vulkan_device_create(&device, xr, 1, true, true, NULL)) ||
        !device.density.fragmentDensityMap || !device.allow_subsampled ||
        device.max_density_texel.width != 16 || device.max_density_texel.height != 8) return 4;
    vr_vulkan_device_destroy(&device);

    have_non_subsampled = true;
    if (XR_FAILED(vr_vulkan_device_create(&device, xr, 1, true, false, NULL)) ||
        !device.density.fragmentDensityMap || device.allow_subsampled) return 5;
    vr_vulkan_device_destroy(&device);

    fail_device = true;
    if (vr_vulkan_device_create(&device, xr, 1, true, true, &vk_result) !=
        XR_ERROR_GRAPHICS_DEVICE_INVALID || vk_result != VK_ERROR_INITIALIZATION_FAILED ||
        device.binding.instance || device.binding.device || instance_destroyed != 5 ||
        device_destroyed != 4)
        return 6;

    fail_device = false;
    if (XR_FAILED(vr_vulkan_device_create(&device, xr, 1, true, true, NULL)) ||
        !device.density.fragmentDensityMapNonSubsampledImages || !device.allow_subsampled)
        return 12;
    vr_vulkan_device_destroy(&device);

    expect_density = fail_device = have_density_format = false;
    if (XR_FAILED(vr_vulkan_device_create(&device, xr, 1, true, true, NULL)) ||
        device.density.fragmentDensityMap || device.allow_subsampled || device.max_density_texel.width)
        return 7;
    vr_vulkan_device_destroy(&device);
    unsigned before = created, before_queues = queues;
    lost_proc = true;
    if (vr_vulkan_device_create(&device, xr, 1, true, true, &vk_result) != XR_ERROR_INSTANCE_LOST ||
        created != before || device.binding.instance || device.binding.device) return 8;
    lost_proc = false;
    device_result = XR_SESSION_LOSS_PENDING;
    unsigned prior_instances_destroyed = instance_destroyed, prior_devices_destroyed = device_destroyed;
    if (vr_vulkan_device_create(&device, xr, 1, true, true, &vk_result) != XR_SESSION_LOSS_PENDING ||
        queues != before_queues || instance_destroyed != prior_instances_destroyed + 1 ||
        device_destroyed != prior_devices_destroyed + 1 || device.binding.instance || device.binding.device)
        return 9;
    return 0;
}
