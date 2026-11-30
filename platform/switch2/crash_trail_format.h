/* Layout of the STS2 crash trail: a block the game shares with the memkeeper
 * kaiHEN plugin, which writes it to sdmc:/switch/memkeeper/sts2/crash-trail.bin
 * when the game dies without releasing it. tools/crash_trail.py in the STS2
 * repository decodes it; keep the two in sync (bump TRAIL_VERSION on changes).
 *
 * All values little-endian. Ticks are the CPU system counter (cntpct_el0),
 * tick_frequency per second.
 */
#pragma once

#include <stdint.h>

#define TRAIL_MAGIC "STS2TRL1"
#define TRAIL_VERSION 2
#define TRAIL_TAG "sts2"

#define TRAIL_BLOCK_SIZE (1024u * 1024u)
#define TRAIL_HEADER_SIZE 0x1000u
#define TRAIL_MAIN_COUNT 8192u   /* TrailCall records */
#define TRAIL_NOTE_COUNT 1024u   /* TrailNote records */
#define TRAIL_SUSPEND_COUNT 128u /* TrailSuspend records */
#define TRAIL_JIT_COUNT 512u     /* TrailJit records */
#define TRAIL_NOTE_TEXT 48u
#define TRAIL_JIT_NAME 96u
#define TRAIL_FATAL_TEXT 256u

#define TRAIL_MAIN_OFFSET TRAIL_HEADER_SIZE
#define TRAIL_NOTE_OFFSET (TRAIL_MAIN_OFFSET + TRAIL_MAIN_COUNT * 32u)
#define TRAIL_SUSPEND_OFFSET (TRAIL_NOTE_OFFSET + TRAIL_NOTE_COUNT * 64u)
#define TRAIL_JIT_OFFSET (TRAIL_SUSPEND_OFFSET + TRAIL_SUSPEND_COUNT * 32u)
#define TRAIL_NAMES_OFFSET (TRAIL_JIT_OFFSET + TRAIL_JIT_COUNT * 128u)
#define TRAIL_NAMES_SIZE (TRAIL_BLOCK_SIZE - TRAIL_NAMES_OFFSET)

/// TrailHeader.state
enum {
    TrailState_Running = 1,
    TrailState_CleanExit = 2,
};

/// TrailCall.kind: what the main thread was running.
enum {
    TrailKind_GodotCall = 1,     ///< Godot called into C#: script method/notification or a managed callback
    TrailKind_Delegate = 2,      ///< a C# delegate connected to a signal or deferred call
    TrailKind_AwaitResume = 3,   ///< a SignalAwaiter resuming (await ToSignal)
    TrailKind_Continuation = 4,  ///< an async continuation run by GodotSynchronizationContext
    TrailKind_Mark = 5,          ///< a managed mark (TrailNote-like, but timed)
};

/// One main-thread call. leave_tick is 0 while the call runs: at a crash, the
/// newest records with leave_tick 0 are the calls in progress, outermost first.
typedef struct {
    uint64_t enter_tick;
    uint64_t leave_tick;
    uint32_t name;       ///< Names heap offset + 1; 0 when unnamed.
    uint16_t kind;
    uint16_t depth;      ///< 0 for the outermost call.
    uint32_t frame;      ///< Low 32 bits of TrailHeader.frame at entry.
    uint32_t sequence;   ///< Low 32 bits of the record's number; a torn record does not match.
} TrailCall;

/// A short text event from any thread.
typedef struct {
    uint64_t tick;
    uint32_t sequence;   ///< Low 32 bits of the note's number + 1, written last.
    uint32_t thread;     ///< Kernel thread ID (low 32 bits).
    char text[TRAIL_NOTE_TEXT];
} TrailNote;

/// TrailJit.tier
enum {
    TrailTier_Optimized = 0,   ///< Fully optimized, not tiered (methods with loops, tiering off).
    TrailTier_Tier0 = 1,
    TrailTier_Tier1 = 2,       ///< Optimized recompile of a hot tier-0 method (background thread).
    TrailTier_Osr = 3,         ///< On-stack replacement.
    TrailTier_Instrumented = 4,
};

/// One runtime (EE) suspension: a GC or another stop-the-world (call-counting
/// stub cleanup, rejit, ...). end_tick is 0 while the runtime is suspended.
typedef struct {
    uint64_t begin_tick;       ///< SuspendEE entered (includes waiting for threads to stop).
    uint64_t end_tick;         ///< RestartEE entered.
    uint32_t reason;           ///< CoreCLR SUSPEND_REASON.
    uint32_t thread;           ///< Thread that suspended the runtime.
    uint16_t gc_gen;           ///< Condemned generation of the GC that ran; 0xFFFF: none reported.
    uint16_t reserved;
    uint32_t sequence;         ///< Record number + 1, written last.
} TrailSuspend;

/// One JIT compile on any thread. end_tick is 0 while it compiles.
typedef struct {
    uint64_t begin_tick;
    uint64_t end_tick;
    uint32_t thread;
    uint16_t tier;             ///< TrailTier_*
    uint16_t failed;           ///< 1: the JIT returned an error.
    uint32_t sequence;         ///< Record number + 1, written last.
    uint32_t reserved;
    char name[TRAIL_JIT_NAME]; ///< Namespace.Type::Method
} TrailJit;

typedef struct {
    char magic[8];             ///< TRAIL_MAGIC
    uint32_t version;          ///< TRAIL_VERSION
    uint32_t header_size;      ///< TRAIL_HEADER_SIZE
    uint64_t block_size;       ///< TRAIL_BLOCK_SIZE
    uint64_t tick_frequency;
    uint64_t open_tick;
    uint32_t state;
    uint32_t main_count;       ///< TRAIL_MAIN_COUNT
    uint32_t note_count;       ///< TRAIL_NOTE_COUNT
    uint32_t main_offset;
    uint32_t note_offset;
    uint32_t names_offset;
    uint32_t names_size;
    uint32_t names_used;       ///< Bytes of the names heap in use.
    uint64_t main_next;        ///< Main records written so far; the next goes to main_next % main_count.
    uint64_t note_next;        ///< Notes reserved so far.
    uint32_t main_depth;       ///< Calls open on the main thread now.
    uint32_t main_thread;      ///< Kernel thread ID of Godot's main thread.
    uint64_t frame;            ///< Main loop iterations started.
    uint64_t frame_tick;       ///< When the current iteration started.
    uint64_t suspend_count;    ///< Runtime (EE) suspensions started: GCs and others.
    uint64_t suspend_tick;     ///< Start of the current suspension; 0 when the runtime runs.
    uint32_t suspend_reason;   ///< CoreCLR SUSPEND_REASON of the current or last suspension.
    uint32_t suspend_thread;   ///< Thread that suspended the runtime.
    uint64_t gc_count;         ///< Suspensions for GC (SUSPEND_FOR_GC*).
    uint32_t suspend_offset;   ///< TrailSuspend ring
    uint32_t suspend_ring;     ///< TRAIL_SUSPEND_COUNT
    uint32_t jit_offset;       ///< TrailJit ring
    uint32_t jit_ring;         ///< TRAIL_JIT_COUNT
    uint64_t suspend_next;     ///< Suspension records written so far.
    uint64_t jit_next;         ///< JIT records reserved so far.
    uint64_t reserved0;
    uint64_t fatal_tick;       ///< The runtime reported a fatal error (EEPolicy::HandleFatalError); 0: none.
    uint32_t fatal_code;       ///< Its exit code (HRESULT, e.g. 0x80131506 COR_E_EXECUTIONENGINE).
    uint32_t fatal_thread;
    uint64_t fatal_address;
    char fatal_text[TRAIL_FATAL_TEXT];   ///< Message, source and exception text, ASCII.
} TrailHeader;

#ifdef __cplusplus
static_assert(sizeof(TrailCall) == 32, "TrailCall layout");
static_assert(sizeof(TrailNote) == 64, "TrailNote layout");
static_assert(sizeof(TrailSuspend) == 32, "TrailSuspend layout");
static_assert(sizeof(TrailJit) == 128, "TrailJit layout");
static_assert(sizeof(TrailHeader) == 464, "TrailHeader size");
#else
_Static_assert(sizeof(TrailCall) == 32, "TrailCall layout");
_Static_assert(sizeof(TrailNote) == 64, "TrailNote layout");
_Static_assert(sizeof(TrailSuspend) == 32, "TrailSuspend layout");
_Static_assert(sizeof(TrailJit) == 128, "TrailJit layout");
_Static_assert(sizeof(TrailHeader) == 464, "TrailHeader size");
_Static_assert(__builtin_offsetof(TrailHeader, fatal_text) == 208, "TrailHeader fatal_text offset");
#endif
