/* STS2 crash trail: the game's recent activity in a block that the memkeeper
 * kaiHEN plugin keeps, so a crash leaves sdmc:/switch/memkeeper/sts2/crash-trail.bin
 * behind (layout: crash_trail_format.h).
 *
 * switch2_trail_open() tries to set it up and does nothing more when it cannot:
 * memkeeper not installed, an older kaiHEN, not started from hbloader. Every
 * other function is then a cheap no-op, so callers never check.
 *
 * The runtime (CoreCLR) calls the JIT and suspension functions through weak
 * references, and Switch2Compat calls the managed-facing ones through
 * P/Invoke (gd_mono.cpp's switch2_pinvoke_override).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Shares the block with memkeeper. Call once, early, on Godot's main thread.
void switch2_trail_open(void);
/// Clean exit: marks the trail clean and releases it, so nothing is written.
void switch2_trail_close(void);
int switch2_trail_active(void);

/// Main thread only. Returns a name ID for the UTF-8 text (0 when the trail
/// is off or the names heap is full). Callers cache it; the same text interned
/// twice gets two IDs.
uint32_t switch2_trail_intern(const char *text, size_t length);
/// Main thread only. Records a call; returns a token for switch2_trail_leave (0: nothing recorded).
uint32_t switch2_trail_enter(uint32_t kind, uint32_t name);
void switch2_trail_leave(uint32_t token);
/// Main thread only: a main loop iteration starts.
void switch2_trail_frame(void);

/// Any thread: a short text event (truncated to 47 bytes).
void switch2_trail_note(const char *text);

/// Any thread: JIT compile start (tier: TrailTier_*) and end (runtime, weak).
void switch2_trail_jit_begin(const char *type_name, const char *method_name, uint32_t tier);
void switch2_trail_jit_end(int failed);
/// The runtime (EE) is being suspended for `reason` / restarted, and the
/// condemned generation of a GC that ran in between (runtime, weak).
void switch2_trail_suspend(uint32_t reason, int for_gc);
void switch2_trail_gc_done(int generation);
void switch2_trail_resume(void);
/// Any thread: the runtime is about to kill the process (EEPolicy::HandleFatalError; runtime, weak).
void switch2_trail_fatal(uint32_t code, uint64_t address, const char *text);

#ifdef __cplusplus
}
#endif
