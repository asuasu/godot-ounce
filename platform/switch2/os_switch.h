#pragma once

#include "audio_driver_audren.h"
#include "drivers/unix/os_unix.h"
#include "main/main.h"

class Panel;

class OS_Switch : public OS_Unix {
    MainLoop *main_loop = nullptr;
    Panel *loading_panel = nullptr;
    String executable_path;
    AudioDriverAudren driver_audren;

protected:
    void initialize() override;
    void finalize() override;
    void initialize_joypads() override {}
    void set_main_loop(MainLoop *p_main_loop) override;

public:
    OS_Switch();
    ~OS_Switch() override;

    String get_identifier() const override { return "switch2"; }
    String get_name() const override { return "Switch2"; }
    String get_distribution_name() const override { return "kaiHEN"; }
    String get_version() const override { return "1.0"; }
    String get_unique_id() const override { return String(); }
    String get_processor_name() const override { return "Cortex-A78C"; }
    int get_processor_count() const override { return 4; }
    Vector<String> get_video_adapter_driver_info() const override;
    Vector<String> get_system_fonts() const override { return Vector<String>(); }
    String get_system_font_path(const String &p_font_name, int p_weight = 400, int p_stretch = 100, bool p_italic = false) const override { return String(); }
    Vector<String> get_system_font_path_for_text(const String &p_font_name, const String &p_text, const String &p_locale = String(), const String &p_script = String(), int p_weight = 400, int p_stretch = 100, bool p_italic = false) const override { return Vector<String>(); }

    String get_config_path() const override { return "sdmc:/switch/sts2"; }
    String get_data_path() const override { return "sdmc:/switch/sts2"; }
    String get_cache_path() const override { return "sdmc:/switch/sts2/cache"; }
    String get_temp_path() const override { return "sdmc:/switch/sts2/tmp"; }
    String get_system_dir(SystemDir p_dir, bool p_shared_storage = true) const override { return get_data_path(); }
    String get_user_data_dir(const String &p_user_dir) const override;
    String get_executable_path() const override { return executable_path; }
    void set_executable_path(const char *p_path) { executable_path = String::utf8(p_path); }
    uint64_t get_embedded_pck_offset() const override { return 0; }

    Error shell_open(const String &p_uri) override { return ERR_UNAVAILABLE; }
    void alert(const String &p_alert, const String &p_title = "ALERT!") override;
    bool _check_internal_feature_support(const String &p_feature) override;
    void initialize_debugging() override {}

    Error open_dynamic_library(const String &p_path, void *&p_library_handle, GDExtensionData *p_data = nullptr) override;
    Error close_dynamic_library(void *p_library_handle) override;
    Error get_dynamic_library_symbol_handle(void *p_library_handle, const String &p_name, void *&p_symbol_handle, bool p_optional = false) override;

    MainLoop *get_main_loop() const override { return main_loop; }
    void delete_main_loop() override;
    void show_loading_status();
    void hide_loading_status();
    void run();
};
