#include "loading_screen.h"

#include <stdio.h>
#include <atomic>

extern "C" {
#include <switch/runtime/devices/console.h>
}

static bool loading_screen_active;
static std::atomic<bool> common_preload_complete{false};

bool loading_is_common_complete() {
    return common_preload_complete.load(std::memory_order_relaxed);
}

void loading_mark_common_complete() {
    common_preload_complete.store(true, std::memory_order_relaxed);
}

void loading_screen_start() {
    if (loading_screen_active)
        return;
    if (!consoleInit(nullptr))
        return;
    loading_screen_active = true;
    printf(CONSOLE_WHITE "Slay the Spire 2 - Switch 2\n\n");
    printf("Initializing Godot and the .NET runtime...\n");
    printf("Loading original game assets. Please wait...\n");
    consoleUpdate(nullptr);
}

void loading_screen_stop() {
    if (!loading_screen_active)
        return;
    consoleExit(nullptr);
    loading_screen_active = false;
}
