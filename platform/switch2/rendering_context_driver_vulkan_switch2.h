#pragma once

#ifdef VULKAN_ENABLED

#define VK_USE_PLATFORM_VI_NN 1
#include "drivers/vulkan/rendering_context_driver_vulkan.h"
#include "switch_wrapper.h"

class RenderingContextDriverVulkanSwitch2 : public RenderingContextDriverVulkan {
    const char *_get_platform_surface_extension() const override final;
    bool _use_validation_layers() const override final;

protected:
    SurfaceID surface_create(const void *p_platform_data) override final;

public:
    struct WindowPlatformData {
        NWindow *window;
    };
};

#endif
