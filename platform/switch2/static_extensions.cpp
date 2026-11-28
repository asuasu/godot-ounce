#include "static_extensions.h"

#include "fmod_compat.h"

static void initialize_fmod_module(void *p_userdata, GDExtensionInitializationLevel p_level) {
    if (p_level == GDEXTENSION_INITIALIZATION_SCENE) {
        initialize_fmod_compat();
    }
}

static void uninitialize_fmod_module(void *p_userdata, GDExtensionInitializationLevel p_level) {
    if (p_level == GDEXTENSION_INITIALIZATION_SCENE) {
        uninitialize_fmod_compat();
    }
}

extern "C" GDExtensionBool fmod_library_init(GDExtensionInterfaceGetProcAddress p_get_proc_address, GDExtensionClassLibraryPtr p_library, GDExtensionInitialization *r_initialization) {
    r_initialization->minimum_initialization_level = GDEXTENSION_INITIALIZATION_SCENE;
    r_initialization->userdata = nullptr;
    r_initialization->initialize = initialize_fmod_module;
    r_initialization->deinitialize = uninitialize_fmod_module;
    return true;
}

static void initialize_sentry_module(void *p_userdata, GDExtensionInitializationLevel p_level) {}

extern "C" GDExtensionBool sentry_gdextension_init(GDExtensionInterfaceGetProcAddress p_get_proc_address, GDExtensionClassLibraryPtr p_library, GDExtensionInitialization *r_initialization) {
    r_initialization->minimum_initialization_level = GDEXTENSION_INITIALIZATION_CORE;
    r_initialization->userdata = nullptr;
    r_initialization->initialize = initialize_sentry_module;
    r_initialization->deinitialize = initialize_sentry_module;
    return true;
}
