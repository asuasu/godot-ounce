#pragma once

#include "joypad_switch.h"
#include "rendering_context_driver_vulkan_switch2.h"
#include "servers/display_server_headless.h"

class RenderingDevice;

class DisplayServerSwitch2 : public DisplayServerHeadless {
    GDSOFTCLASS(DisplayServerSwitch2, DisplayServerHeadless);

    RenderingContextDriverVulkanSwitch2 *rendering_context = nullptr;
    RenderingDevice *rendering_device = nullptr;
    JoypadSwitch *joypad = nullptr;
    Size2i window_size = Size2i(1920, 1080);
    VSyncMode vsync_mode = VSYNC_ENABLED;

    static Vector<String> get_rendering_drivers_func();
    static DisplayServer *create_func(const String &p_rendering_driver, WindowMode p_mode,
            VSyncMode p_vsync_mode, uint32_t p_flags, const Vector2i *p_position,
            const Vector2i &p_resolution, int p_screen, Context p_context,
            int64_t p_parent_window, Error &r_error);

public:
    static void register_switch2_driver();

    DisplayServerSwitch2(const String &p_rendering_driver, WindowMode p_mode,
            VSyncMode p_vsync_mode, uint32_t p_flags, const Vector2i *p_position,
            const Vector2i &p_resolution, int p_screen, Context p_context,
            int64_t p_parent_window, Error &r_error);
    ~DisplayServerSwitch2() override;

    String get_name() const override { return "Switch2"; }

    int get_screen_count() const override { return 1; }
    int get_primary_screen() const override { return 0; }
    Point2i screen_get_position(int p_screen = SCREEN_OF_MAIN_WINDOW) const override { return Point2i(); }
    Size2i screen_get_size(int p_screen = SCREEN_OF_MAIN_WINDOW) const override { return window_size; }
    Rect2i screen_get_usable_rect(int p_screen = SCREEN_OF_MAIN_WINDOW) const override { return Rect2i(Point2i(), window_size); }
    int screen_get_dpi(int p_screen = SCREEN_OF_MAIN_WINDOW) const override { return 96; }
    float screen_get_scale(int p_screen = SCREEN_OF_MAIN_WINDOW) const override { return 1.0f; }
    float screen_get_max_scale() const override { return 1.0f; }
    float screen_get_refresh_rate(int p_screen = SCREEN_OF_MAIN_WINDOW) const override { return 60.0f; }

    Vector<WindowID> get_window_list() const override;
    WindowID create_sub_window(WindowMode p_mode, VSyncMode p_vsync_mode,
            uint32_t p_flags, const Rect2i &p_rect = Rect2i(), bool p_exclusive = false,
            WindowID p_transient_parent = INVALID_WINDOW_ID) override;
    void delete_sub_window(WindowID p_id) override;

    Point2i window_get_position(WindowID p_window = MAIN_WINDOW_ID) const override { return Point2i(); }
    Point2i window_get_position_with_decorations(WindowID p_window = MAIN_WINDOW_ID) const override { return Point2i(); }
    void window_set_size(const Size2i p_size, WindowID p_window = MAIN_WINDOW_ID) override;
    Size2i window_get_size(WindowID p_window = MAIN_WINDOW_ID) const override { return window_size; }
    Size2i window_get_size_with_decorations(WindowID p_window = MAIN_WINDOW_ID) const override { return window_size; }
    void window_set_mode(WindowMode p_mode, WindowID p_window = MAIN_WINDOW_ID) override {}
    WindowMode window_get_mode(WindowID p_window = MAIN_WINDOW_ID) const override { return WINDOW_MODE_FULLSCREEN; }
    void window_set_vsync_mode(VSyncMode p_vsync_mode, WindowID p_window = MAIN_WINDOW_ID) override;
    VSyncMode window_get_vsync_mode(WindowID p_window) const override { return vsync_mode; }
    bool window_can_draw(WindowID p_window = MAIN_WINDOW_ID) const override { return true; }
    bool can_any_window_draw() const override { return true; }
    int window_get_current_screen(WindowID p_window = MAIN_WINDOW_ID) const override { return 0; }
    int64_t window_get_native_handle(HandleType p_handle_type, WindowID p_window = MAIN_WINDOW_ID) const override;
    WindowID get_window_at_screen_position(const Point2i &p_position) const override { return MAIN_WINDOW_ID; }

    void process_events() override;
};
