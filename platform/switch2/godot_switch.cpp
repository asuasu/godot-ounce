#include "os_switch.h"
#include "switch_wrapper.h"
#include "loading_screen.h"
#include "logging_config.h"
#include "fault_raw.h"
#include "core/io/logger.h"
#include "servers/rendering/rendering_device.h"

#include <malloc.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>

static int engine_result;
int exception_fd = -1;
// lifecycle.log stays open while running so fault paths need no open() (which can block
// on a lock the faulting thread already holds).
static int lifecycle_fd = -1;
// Changed by logger callbacks on any thread; applied by the main loop only.
static std::atomic<int> loading_sessions{0};
static int loading_boost_mode = -1;
extern "C" char _start[];

extern "C" alignas(16) u8 __nx_exception_stack[64 * 1024] = {};
extern "C" u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);
extern "C" u32 __nx_exception_ignoredebug = 1;

void write_status(const char *path, const char *status) {
    if (!switch2_logging_enabled())
        return;
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0777);
    if (fd >= 0) {
        write(fd, status, strlen(status));
        close(fd);
    }
}

void write_fault_status(const char *status) {
    if (lifecycle_fd < 0)
        return;
    lseek(lifecycle_fd, 0, SEEK_SET);
    write(lifecycle_fd, status, strlen(status));
}

// Called by Godot's SpinLock after a short spin. Yielding to any thread lets a
// lower-priority lock holder on this core run instead of waiting for a migration.
extern "C" void switch2_spin_lock_backoff() {
    svcSleepThread(YieldType_ToAnyThread);
}

// PSO cache saves wait for a safe point (see RenderingDevice::switch2_save_pipeline_cache).
// Any thread may ask for one; the main loop performs it.
static std::atomic<const char *> pipeline_cache_save_reason{nullptr};
static bool was_in_focus = true;

static void request_pipeline_cache_save(const char *reason) {
    pipeline_cache_save_reason.store(reason, std::memory_order_relaxed);
}

// Called by Switch2Compat (P/Invoke) when the static pipeline warm-up has finished.
extern "C" void switch2_request_pipeline_cache_save() {
    request_pipeline_cache_save("requested");
}

// Number of finished PSO cache saves, for Switch2Compat's pipeline stall log.
extern "C" uint32_t switch2_pipeline_cache_saves() {
    RenderingDevice *device = RenderingDevice::get_singleton();
    return device ? device->switch2_get_pipeline_cache_saves() : 0;
}

// Main thread only (OS_Switch::run), between frames.
void update_pipeline_cache_save() {
    const bool in_focus = appletGetFocusState() == AppletFocusState_InFocus;
    if (was_in_focus && !in_focus)
        request_pipeline_cache_save("focus-lost");
    was_in_focus = in_focus;

    const char *reason = pipeline_cache_save_reason.exchange(nullptr, std::memory_order_relaxed);
    RenderingDevice *device = RenderingDevice::get_singleton();
    if (reason && device)
        device->switch2_save_pipeline_cache(reason);
}

// Main thread only (OS_Switch::run): applet calls and loading_boost_mode stay on one thread.
void update_loading_boost() {
    int desired = loading_sessions.load(std::memory_order_relaxed) > 0 ? ApmCpuBoostMode_FastLoad : ApmCpuBoostMode_Normal;
    if (desired == loading_boost_mode)
        return;
    appletSetCpuBoostMode((ApmCpuBoostMode)desired);
    loading_boost_mode = desired;
}

class Switch2FileLogger : public Logger {
    int fd;
    pthread_mutex_t mutex;

public:
    Switch2FileLogger() {
        fd = switch2_logging_enabled() ? open("sdmc:/switch/sts2/native-game.log", O_WRONLY | O_CREAT | O_TRUNC, 0777) : -1;
        pthread_mutex_init(&mutex, nullptr);
    }

    void logv(const char *p_format, va_list p_list, bool p_err) override {
        pthread_mutex_lock(&mutex);
        char buffer[16384];
        int length = vsnprintf(buffer, sizeof(buffer), p_format, p_list);
        if (length < 0) {
            pthread_mutex_unlock(&mutex);
            return;
        }
        size_t size = (size_t)length < sizeof(buffer) ? (size_t)length : sizeof(buffer) - 1;
        if (fd >= 0)
            write(fd, buffer, size);
        if (strstr(buffer, "[INFO] Preloading '") && strstr(buffer, "' assets...")) {
            loading_sessions.fetch_add(1, std::memory_order_relaxed);
        } else if (strstr(buffer, "[INFO] Preloading '") && strstr(buffer, "' Complete:")) {
            int sessions = loading_sessions.load(std::memory_order_relaxed);
            while (sessions > 0 && !loading_sessions.compare_exchange_weak(sessions, sessions - 1, std::memory_order_relaxed)) {
            }
            request_pipeline_cache_save("loading-done");
        }
        if (strstr(buffer, "[INFO] Preloading 'Common' Complete:") != nullptr) {
            loading_mark_common_complete();
        }
        pthread_mutex_unlock(&mutex);
    }

    ~Switch2FileLogger() {
        if (fd >= 0)
            close(fd);
        pthread_mutex_destroy(&mutex);
    }
};

extern "C" void __libnx_exception_handler(ThreadExceptionDump *ctx) {
    if (exception_fd >= 0) {
        char buffer[256];
        int length = snprintf(buffer, sizeof(buffer),
                "error=0x%x pc=0x%llx far=0x%llx esr=0x%x sp=0x%llx lr=0x%llx fp=0x%llx\n",
                ctx->error_desc, (unsigned long long)ctx->pc.x,
                (unsigned long long)ctx->far.x, ctx->esr,
                (unsigned long long)ctx->sp.x, (unsigned long long)ctx->lr.x,
                (unsigned long long)ctx->fp.x);
        lseek(exception_fd, 0, SEEK_SET);
        write(exception_fd, buffer, length);
    }
    write_fault_status("native-exception\n");
}

extern "C" void abort() {
    if (switch2_logging_enabled()) {
        int fd = open("sdmc:/switch/sts2/abort.log", O_WRONLY | O_CREAT | O_TRUNC, 0777);
        if (fd >= 0) {
            void **frame = static_cast<void **>(__builtin_frame_address(0));
            for (int i = 0; i < 24 && frame != nullptr; i++) {
                char status[128];
                int length = snprintf(status, sizeof(status), "%s-offset=0x%llx\n",
                        i == 0 ? "native-abort caller" : "native-abort frame",
                        (unsigned long long)((char *)frame[1] - _start));
                write(fd, status, length);
                void **next = static_cast<void **>(frame[0]);
                if (next <= frame || (char *)next - (char *)frame > 32 * 1024 * 1024)
                    break;
                frame = next;
            }
            close(fd);
        }
    }
    write_fault_status("native-abort\n");
    svcBreak(BreakReason_Panic, 0, 0);
    __builtin_unreachable();
}

static int engine_main(int argc, char *argv[]) {
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/sts2", 0777);
    switch2_load_logging_config();
    if (switch2_logging_enabled() && access("sdmc:/switch/sts2/erptdump", F_OK) == 0) {
        unlink("sdmc:/switch/sts2/erptdump");
        switch2_erpt_dump();
    }
    switch2_check_previous_crash();
    switch2_mark_running();
    loading_screen_start();
    // exception.log is kept whatever the logging setting: it is small, written only on a fault,
    // and is the only record of where a crash happened. switch2_check_previous_crash has
    // already copied the previous one into crash.log.
    unlink("sdmc:/switch/sts2/exception.log");
    unlink("sdmc:/switch/sts2/abort.log");
    exception_fd = open("sdmc:/switch/sts2/exception.log", O_WRONLY | O_CREAT | O_TRUNC, 0777);
    if (switch2_logging_enabled()) {
        freopen("sdmc:/switch/sts2/godot-cleanup.log", "w", stdout);
    } else {
        unlink("sdmc:/switch/sts2/native-game.log");
        unlink("sdmc:/switch/sts2/godot-cleanup.log");
        unlink("sdmc:/switch/sts2/lifecycle.log");
        freopen("/dev/null", "w", stdout);
    }
    write_status("sdmc:/switch/sts2/lifecycle.log", "running\n");
    // Opened whatever the logging setting: the crash status must replace "running" either way.
    lifecycle_fd = open("sdmc:/switch/sts2/lifecycle.log", O_WRONLY);
    setvbuf(stdout, NULL, _IOLBF, 0);
    dup2(fileno(stdout), fileno(stderr));
    setvbuf(stderr, NULL, _IOLBF, 0);

    OS_Switch os;
    os.set_executable_path(argv[0]);

    char **engine_argv = static_cast<char **>(malloc(sizeof(char *) * (argc + 5)));
    engine_argv[0] = argv[0];
    int engine_argc = 1;
    if (switch2_logging_enabled())
        engine_argv[engine_argc++] = const_cast<char *>("--verbose");
    engine_argv[engine_argc++] = const_cast<char *>("--main-pack");
    engine_argv[engine_argc++] = const_cast<char *>("sdmc:/switch/sts2/Slay the Spire 2.pck");
    engine_argv[engine_argc++] = const_cast<char *>("--force-steam=off");
    for (int i = 1; i < argc; i++)
        engine_argv[engine_argc++] = argv[i];
    engine_argv[engine_argc] = nullptr;

    const Error err = Main::setup(argv[0], engine_argc, &engine_argv[1]);
    appletSetCpuBoostMode(ApmCpuBoostMode_FastLoad);
    if (err != OK) {
        loading_screen_stop();
        appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
        return err == ERR_HELP ? 0 : 1;
    }

    Switch2FileLogger *native_logger = memnew(Switch2FileLogger);
    os.add_logger(native_logger);
    if (Main::start() == EXIT_SUCCESS) {
        loading_screen_stop();
        switch2_fault_loader();
        switch2_fault_probe();
        os.run();
    } else {
        loading_screen_stop();
        os.set_exit_code(EXIT_FAILURE);
    }

    Main::cleanup();
    appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
    remove("sdmc:/switch/sts2/running");
    if (lifecycle_fd >= 0) {
        close(lifecycle_fd);
        lifecycle_fd = -1;
    }
    write_status("sdmc:/switch/sts2/lifecycle.log", "clean-exit\n");
    if (exception_fd >= 0) {
        close(exception_fd);
        exception_fd = -1;
    }
    // Nothing faulted, so with logging off leave no file behind.
    if (!switch2_logging_enabled())
        unlink("sdmc:/switch/sts2/exception.log");
    return os.get_exit_code();
}

static void engine_thread_main(void *argument) {
    intptr_t *args = static_cast<intptr_t *>(argument);
    engine_result = engine_main(args[0], reinterpret_cast<char **>(args[1]));
}

int main(int argc, char *argv[]) {
    constexpr size_t stack_size = 32 * 1024 * 1024;
    void *stack = memalign(4096, stack_size);
    if (!stack)
        return 1;

    intptr_t args[] = {argc, reinterpret_cast<intptr_t>(argv)};
    LibnxThread thread;
    Result rc = threadCreate(&thread, engine_thread_main, args, stack, stack_size, 0x2c, -2);
    if (R_FAILED(rc)) {
        free(stack);
        return 1;
    }
    rc = threadStart(&thread);
    if (R_FAILED(rc)) {
        threadClose(&thread);
        free(stack);
        return 1;
    }
    threadWaitForExit(&thread);
    threadClose(&thread);
    free(stack);
    return engine_result;
}
