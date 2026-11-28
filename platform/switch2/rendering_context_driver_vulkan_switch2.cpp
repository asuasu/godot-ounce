#include "rendering_context_driver_vulkan_switch2.h"

#ifdef VULKAN_ENABLED

#include "drivers/vulkan/godot_vulkan.h"

const char *RenderingContextDriverVulkanSwitch2::_get_platform_surface_extension() const {
    return VK_NN_VI_SURFACE_EXTENSION_NAME;
}

bool RenderingContextDriverVulkanSwitch2::_use_validation_layers() const {
    return false;
}

RenderingContextDriver::SurfaceID RenderingContextDriverVulkanSwitch2::surface_create(const void *p_platform_data) {
    const WindowPlatformData *wpd = static_cast<const WindowPlatformData *>(p_platform_data);

    VkViSurfaceCreateInfoNN create_info = {};
    create_info.sType = VK_STRUCTURE_TYPE_VI_SURFACE_CREATE_INFO_NN;
    create_info.window = wpd->window;

    VkSurfaceKHR vk_surface = VK_NULL_HANDLE;
    const VkResult err = vkCreateViSurfaceNN(instance_get(), &create_info,
            get_allocation_callbacks(VK_OBJECT_TYPE_SURFACE_KHR), &vk_surface);
    ERR_FAIL_COND_V(err != VK_SUCCESS, SurfaceID());

    Surface *surface = memnew(Surface);
    surface->vk_surface = vk_surface;
    return SurfaceID(surface);
}

#endif
