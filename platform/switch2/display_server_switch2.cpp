#include "display_server_switch2.h"
#include "loading_screen.h"

#include "servers/rendering/renderer_rd/renderer_compositor_rd.h"
#include "servers/rendering/rendering_device.h"

Vector<String> DisplayServerSwitch2::get_rendering_drivers_func() {
    Vector<String> drivers;
    drivers.push_back("vulkan");
    drivers.push_back("dummy");
    return drivers;
}

DisplayServer *DisplayServerSwitch2::create_func(const String &p_rendering_driver,
        WindowMode p_mode, VSyncMode p_vsync_mode, uint32_t p_flags,
        const Vector2i *p_position, const Vector2i &p_resolution, int p_screen,
        Context p_context, int64_t p_parent_window, Error &r_error) {
    return memnew(DisplayServerSwitch2(p_rendering_driver, p_mode, p_vsync_mode,
            p_flags, p_position, p_resolution, p_screen, p_context,
            p_parent_window, r_error));
}

void DisplayServerSwitch2::register_switch2_driver() {
    register_create_function("switch2", create_func, get_rendering_drivers_func);
}

DisplayServerSwitch2::DisplayServerSwitch2(const String &p_rendering_driver,
        WindowMode p_mode, VSyncMode p_vsync_mode, uint32_t p_flags,
        const Vector2i *p_position, const Vector2i &p_resolution, int p_screen,
        Context p_context, int64_t p_parent_window, Error &r_error) {
    loading_screen_stop();
    r_error = OK;
    if (p_rendering_driver == "vulkan") {
        rendering_context = memnew(RenderingContextDriverVulkanSwitch2);
        if (rendering_context->initialize() != OK) {
            memdelete(rendering_context);
            rendering_context = nullptr;
            r_error = ERR_CANT_CREATE;
            return;
        }
    } else {
        RasterizerDummy::make_current();
    }

    joypad = memnew(JoypadSwitch(Input::get_singleton()));
    if (create_sub_window(p_mode, p_vsync_mode, p_flags,
                Rect2i(p_position ? *p_position : Point2i(), p_resolution)) == INVALID_WINDOW_ID) {
        r_error = ERR_CANT_CREATE;
        return;
    }

    if (rendering_context) {
        rendering_device = memnew(RenderingDevice);
        if (rendering_device->initialize(rendering_context, MAIN_WINDOW_ID) != OK) {
            memdelete(rendering_device);
            rendering_device = nullptr;
            r_error = ERR_UNAVAILABLE;
            return;
        }
        rendering_device->screen_create(MAIN_WINDOW_ID);
        RendererCompositorRD::make_current();
    }
}

DisplayServerSwitch2::~DisplayServerSwitch2() {
    if (rendering_device)
        memdelete(rendering_device);
    delete_sub_window(MAIN_WINDOW_ID);
    if (joypad)
        memdelete(joypad);
    if (rendering_context)
        memdelete(rendering_context);
}

Vector<DisplayServer::WindowID> DisplayServerSwitch2::get_window_list() const {
    Vector<WindowID> windows;
    windows.push_back(MAIN_WINDOW_ID);
    return windows;
}

DisplayServer::WindowID DisplayServerSwitch2::create_sub_window(WindowMode p_mode,
        VSyncMode p_vsync_mode, uint32_t p_flags, const Rect2i &p_rect,
        bool p_exclusive, WindowID p_transient_parent) {
    if (p_rect.size.width > 0 && p_rect.size.height > 0)
        window_size = p_rect.size;

    if (rendering_context) {
        RenderingContextDriverVulkanSwitch2::WindowPlatformData wpd = {};
        wpd.window = nwindowGetDefault();
        if (rendering_context->window_create(MAIN_WINDOW_ID, &wpd) != OK)
            return INVALID_WINDOW_ID;
        rendering_context->window_set_size(MAIN_WINDOW_ID, window_size.width, window_size.height);
        rendering_context->window_set_vsync_mode(MAIN_WINDOW_ID, p_vsync_mode);
    }
    vsync_mode = p_vsync_mode;
    nwindowSetModeDimensions(nwindowGetDefault(), window_size.width, window_size.height,
            window_size.width, window_size.height);
    return MAIN_WINDOW_ID;
}

void DisplayServerSwitch2::delete_sub_window(WindowID p_id) {
    if (rendering_context)
        rendering_context->window_destroy(p_id);
}

void DisplayServerSwitch2::window_set_size(const Size2i p_size, WindowID p_window) {
    window_size = p_size;
    nwindowSetModeDimensions(nwindowGetDefault(), p_size.width, p_size.height,
            p_size.width, p_size.height);
    if (rendering_context)
        rendering_context->window_set_size(p_window, p_size.width, p_size.height);
}

void DisplayServerSwitch2::window_set_vsync_mode(VSyncMode p_vsync_mode,
        WindowID p_window) {
    vsync_mode = p_vsync_mode;
    if (rendering_context)
        rendering_context->window_set_vsync_mode(p_window, p_vsync_mode);
}

int64_t DisplayServerSwitch2::window_get_native_handle(HandleType p_handle_type,
        WindowID p_window) const {
    return reinterpret_cast<int64_t>(nwindowGetDefault());
}

void DisplayServerSwitch2::process_events() {
    if (joypad)
        joypad->process();
    Input::get_singleton()->flush_buffered_events();
}
