#pragma once

#include "core/templates/safe_refcount.h"
#include "core/typedefs.h"

#include <new>
#include <pthread.h>

class String;

class Thread {
public:
    typedef void (*Callback)(void *p_userdata);
    typedef uint64_t ID;

    enum : ID {
        UNASSIGNED_ID = 0,
        MAIN_ID = 1
    };

    enum Priority {
        PRIORITY_LOW,
        PRIORITY_NORMAL,
        PRIORITY_HIGH
    };

    struct Settings {
        Priority priority;
        uint64_t stack_size = 2 * 1024 * 1024;
        Settings() { priority = PRIORITY_NORMAL; }
    };

    struct PlatformFunctions {
        Error (*set_name)(const String &) = nullptr;
        void (*set_priority)(Thread::Priority) = nullptr;
        void (*init)() = nullptr;
        void (*wrapper)(Thread::Callback, void *) = nullptr;
        void (*term)() = nullptr;
    };

#if defined(__cpp_lib_hardware_interference_size)
    GODOT_GCC_WARNING_PUSH_AND_IGNORE("-Winterference-size")
    static constexpr size_t CACHE_LINE_BYTES = std::hardware_destructive_interference_size;
    GODOT_GCC_WARNING_POP
#else
    static constexpr size_t CACHE_LINE_BYTES = 128;
#endif

private:
    friend class Main;

    struct ThreadData {
        ID caller_id;
        Settings settings;
        Callback callback;
        void *userdata;
    };

    static PlatformFunctions platform_functions;
    ID id = UNASSIGNED_ID;
    pthread_t pthread;

    static SafeNumeric<uint64_t> id_counter;
    static thread_local ID caller_id;

    static void *thread_callback(void *p_data);

    static void make_main_thread() { caller_id = MAIN_ID; }
    static void release_main_thread() { caller_id = id_counter.increment(); }

public:
    static void _set_platform_functions(const PlatformFunctions &p_functions);
    static void yield();

    _FORCE_INLINE_ ID get_id() const { return id; }
    _FORCE_INLINE_ static ID get_caller_id() { return caller_id; }
    _FORCE_INLINE_ static ID get_main_id() { return MAIN_ID; }
    _FORCE_INLINE_ static bool is_main_thread() { return caller_id == MAIN_ID; }

    static Error set_name(const String &p_name);

    ID start(Thread::Callback p_callback, void *p_user, const Settings &p_settings = Settings());
    bool is_started() const { return id != UNASSIGNED_ID; }
    void wait_to_finish();

    Thread() = default;
    ~Thread();
};
