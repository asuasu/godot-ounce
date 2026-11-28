#include "platform_thread.h"

#include "core/error/error_macros.h"
#include "core/object/script_language.h"
#include "core/os/memory.h"

#include <sched.h>

SafeNumeric<uint64_t> Thread::id_counter(1);
thread_local Thread::ID Thread::caller_id = Thread::id_counter.increment();
Thread::PlatformFunctions Thread::platform_functions;

void Thread::_set_platform_functions(const PlatformFunctions &p_functions) {
    platform_functions = p_functions;
}

void Thread::yield() {
    sched_yield();
}

void *Thread::thread_callback(void *p_data) {
    ThreadData *data = static_cast<ThreadData *>(p_data);
    caller_id = data->caller_id;
    if (platform_functions.set_priority) {
        platform_functions.set_priority(data->settings.priority);
    }
    if (platform_functions.init) {
        platform_functions.init();
    }
    ScriptServer::thread_enter();
    if (platform_functions.wrapper) {
        platform_functions.wrapper(data->callback, data->userdata);
    } else {
        data->callback(data->userdata);
    }
    ScriptServer::thread_exit();
    if (platform_functions.term) {
        platform_functions.term();
    }
    memdelete(data);
    return nullptr;
}

Error Thread::set_name(const String &p_name) {
    if (platform_functions.set_name) {
        return platform_functions.set_name(p_name);
    }
    return ERR_UNAVAILABLE;
}

Thread::ID Thread::start(Thread::Callback p_callback, void *p_user, const Settings &p_settings) {
    ERR_FAIL_COND_V_MSG(id != UNASSIGNED_ID, UNASSIGNED_ID, "A Thread object has been re-started without wait_to_finish() having been called on it.");
    id = id_counter.increment();

    ThreadData *data = memnew(ThreadData);
    data->caller_id = id;
    data->settings = p_settings;
    data->callback = p_callback;
    data->userdata = p_user;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, p_settings.stack_size);
    int err = pthread_create(&pthread, &attr, thread_callback, data);
    pthread_attr_destroy(&attr);
    if (err != 0) {
        memdelete(data);
        id = UNASSIGNED_ID;
        ERR_FAIL_V_MSG(UNASSIGNED_ID, "Thread creation failed.");
    }
    return id;
}

void Thread::wait_to_finish() {
    ERR_FAIL_COND_MSG(id == UNASSIGNED_ID, "Attempt of waiting to finish on a thread that was never started.");
    ERR_FAIL_COND_MSG(id == get_caller_id(), "Threads can't wait to finish on themselves, another thread must wait.");
    int err = pthread_join(pthread, nullptr);
    if (err != 0) {
        ERR_FAIL_MSG("Thread::wait_to_finish() failed to join thread.");
    }
    pthread = pthread_t();
    id = UNASSIGNED_ID;
}

Thread::~Thread() {
    if (id != UNASSIGNED_ID) {
#ifdef DEBUG_ENABLED
        WARN_PRINT(
                "A Thread object is being destroyed without its completion having been realized.\n"
                "Please call wait_to_finish() on it to ensure correct cleanup.");
#endif
        pthread_detach(pthread);
    }
}
