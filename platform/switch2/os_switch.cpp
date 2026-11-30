#include "os_switch.h"
#include "crash_trail.h"
#include "static_extensions.h"
#include "loading_screen.h"

#include "display_server_switch2.h"
#include "servers/display_server.h"
#include "scene/gui/label.h"
#include "scene/gui/panel.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

void update_loading_boost();
void update_pipeline_cache_save();

OS_Switch::OS_Switch() {
    AudioDriverManager::add_driver(&driver_audren);
    DisplayServerSwitch2::register_switch2_driver();
}

OS_Switch::~OS_Switch() {
}

void OS_Switch::initialize() {
    OS_Unix::initialize_core();
}

void OS_Switch::finalize() {
    if (main_loop) {
        memdelete(main_loop);
        main_loop = nullptr;
    }
}

void OS_Switch::set_main_loop(MainLoop *p_main_loop) {
    main_loop = p_main_loop;
}

void OS_Switch::delete_main_loop() {
    if (main_loop) {
        memdelete(main_loop);
        main_loop = nullptr;
    }
}

Vector<String> OS_Switch::get_video_adapter_driver_info() const {
    Vector<String> info;
    info.push_back("NVK");
    info.push_back("Switch 2 GPU");
    return info;
}

Error OS_Switch::open_dynamic_library(const String &p_path, void *&p_library_handle, GDExtensionData *p_data) {
    p_library_handle = (void *)1;
    return OK;
}

Error OS_Switch::close_dynamic_library(void *p_library_handle) {
    return OK;
}

Error OS_Switch::get_dynamic_library_symbol_handle(void *p_library_handle, const String &p_name, void *&p_symbol_handle, bool p_optional) {
    if (p_name == "fmod_library_init") {
        p_symbol_handle = (void *)fmod_library_init;
        return OK;
    }
    if (p_name == "sentry_gdextension_init") {
        p_symbol_handle = (void *)sentry_gdextension_init;
        return OK;
    }
#ifdef STS2_SPINE_ENABLED
    if (p_name == "spine_godot_library_init") {
        p_symbol_handle = (void *)spine_godot_library_init;
        return OK;
    }
#endif
    p_symbol_handle = nullptr;
    return p_optional ? OK : ERR_CANT_RESOLVE;
}

String OS_Switch::get_user_data_dir(const String &p_user_dir) const {
    if (p_user_dir.is_absolute_path())
        return p_user_dir;
    return "/switch/sts2/user";
}

void OS_Switch::alert(const String &p_alert, const String &p_title) {
    fprintf(stderr, "%s: %s\n", p_title.utf8().get_data(), p_alert.utf8().get_data());
}

bool OS_Switch::_check_internal_feature_support(const String &p_feature) {
    return p_feature == "mobile" || p_feature == "arm64" ||
            p_feature == "arm64-v8a" || p_feature == "switch2";
}

void OS_Switch::show_loading_status() {
    if (loading_panel || loading_is_common_complete() || !main_loop)
        return;
    SceneTree *tree = Object::cast_to<SceneTree>(main_loop);
    if (!tree)
        return;
    loading_panel = memnew(Panel);
    loading_panel->set_position(Vector2(560, 450));
    loading_panel->set_size(Vector2(800, 180));
    Label *label = memnew(Label("Loading game assets...\nPlease wait."));
    label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    label->set_position(Vector2(20, 20));
    label->set_size(Vector2(760, 140));
    loading_panel->add_child(label);
    tree->get_root()->add_child(loading_panel);
}

void OS_Switch::hide_loading_status() {
    if (!loading_panel)
        return;
    loading_panel->get_parent()->remove_child(loading_panel);
    memdelete(loading_panel);
    loading_panel = nullptr;
}

void OS_Switch::run() {
    if (!main_loop)
        return;

    main_loop->initialize();
    show_loading_status();
    SceneTree *tree = Object::cast_to<SceneTree>(main_loop);
    // Searching the whole tree every frame is expensive; remember the button and search
    // again only after it is gone (the main menu can be rebuilt).
    ObjectID multiplayer_button_id;
    uint64_t frame = 0;
    while (appletMainLoop()) {
        switch2_trail_frame();
        update_loading_boost();
        update_pipeline_cache_save();
        if (tree) {
            Node *multiplayer_button = ObjectDB::get_instance<Node>(multiplayer_button_id);
            if (!multiplayer_button && (frame % 30) == 0) {
                multiplayer_button = tree->get_root()->find_child("MultiplayerButton", true, false);
                multiplayer_button_id = multiplayer_button ? multiplayer_button->get_instance_id() : ObjectID();
            }
            if (multiplayer_button && (multiplayer_button->get("visible").booleanize() || !multiplayer_button->get("disabled").booleanize())) {
                multiplayer_button->set("disabled", true);
                multiplayer_button->set("visible", false);
            }
        }
        frame++;
        if (loading_is_common_complete())
            hide_loading_status();
        DisplayServer::get_singleton()->process_events();
        if (Main::iteration())
            break;
    }
    main_loop->finalize();
}
