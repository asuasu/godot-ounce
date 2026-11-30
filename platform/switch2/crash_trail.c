/* STS2 crash trail (crash_trail.h). The block is ordinary memory in this
 * process; memkeeper maps the same pages, so it can write them out after a
 * crash. Writers use plain stores; a record's sequence field is stored last
 * (release), so the decoder can tell finished records from ones a crash cut.
 */
#include "crash_trail.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "crash_trail_format.h"
#include "memkeeper/memkeeper.h"

static TrailHeader *volatile g_trail;
static TransferMemory g_block;
static Service g_keeper;
static uint32_t g_main_thread;
static TrailSuspend *g_suspend_open;  // Record of the suspension in progress (suspender thread only).
#define JIT_NESTING 4
static __thread uint64_t t_jit_numbers[JIT_NESTING];  // Open JIT records of this thread.
static __thread int t_jit_depth;
static __thread uint32_t t_thread_id;

static inline uint64_t tick(void) {
    return armGetSystemTick();
}

static inline uint32_t thread_id(void) {
    if (t_thread_id == 0) {
        u64 id = 0;
        svcGetThreadId(&id, CUR_THREAD_HANDLE);
        t_thread_id = id ? (uint32_t)id : 0xFFFFFFFFu;
    }
    return t_thread_id;
}

static inline uint8_t *block(void) {
    return (uint8_t *)g_trail;
}

static inline TrailCall *main_ring(void) {
    return (TrailCall *)(block() + TRAIL_MAIN_OFFSET);
}

static inline TrailNote *note_ring(void) {
    return (TrailNote *)(block() + TRAIL_NOTE_OFFSET);
}

static inline TrailSuspend *suspend_ring(void) {
    return (TrailSuspend *)(block() + TRAIL_SUSPEND_OFFSET);
}

static inline TrailJit *jit_ring(void) {
    return (TrailJit *)(block() + TRAIL_JIT_OFFSET);
}

static void init_layout(TrailHeader *header) {
    memset(header, 0, TRAIL_BLOCK_SIZE);
    memcpy(header->magic, TRAIL_MAGIC, sizeof(header->magic));
    header->version = TRAIL_VERSION;
    header->header_size = TRAIL_HEADER_SIZE;
    header->block_size = TRAIL_BLOCK_SIZE;
    header->tick_frequency = armGetSystemTickFreq();
    header->open_tick = tick();
    header->state = TrailState_Running;
    header->main_count = TRAIL_MAIN_COUNT;
    header->note_count = TRAIL_NOTE_COUNT;
    header->main_offset = TRAIL_MAIN_OFFSET;
    header->note_offset = TRAIL_NOTE_OFFSET;
    header->names_offset = TRAIL_NAMES_OFFSET;
    header->names_size = TRAIL_NAMES_SIZE;
    header->main_thread = g_main_thread;
    header->suspend_offset = TRAIL_SUSPEND_OFFSET;
    header->suspend_ring = TRAIL_SUSPEND_COUNT;
    header->jit_offset = TRAIL_JIT_OFFSET;
    header->jit_ring = TRAIL_JIT_COUNT;
}

void switch2_trail_open(void) {
    if (g_trail)
        return;
    g_main_thread = thread_id();
    Result rc = tmemCreate(&g_block, TRAIL_BLOCK_SIZE, Perm_Rw);
    if (R_FAILED(rc)) {
        fprintf(stderr, "STS2 TRAIL: no block (tmemCreate rc=0x%x)\n", rc);
        return;
    }
    init_layout((TrailHeader *)g_block.src_addr);

    rc = memkeeperOpen(&g_keeper);
    if (R_SUCCEEDED(rc)) {
        rc = memkeeperRegister(&g_keeper, &g_block, TRAIL_TAG);
        if (R_FAILED(rc))
            serviceClose(&g_keeper);
    }
    if (R_FAILED(rc)) {
        // memkeeper is not installed or not reachable: run without a trail.
        fprintf(stderr, "STS2 TRAIL: off (memkeeper rc=0x%x)\n", rc);
        tmemClose(&g_block);
        memset(&g_block, 0, sizeof(g_block));
        return;
    }
    atomic_thread_fence(memory_order_release);
    g_trail = (TrailHeader *)g_block.src_addr;
    fprintf(stderr, "STS2 TRAIL: on, %u KiB kept by memkeeper\n", TRAIL_BLOCK_SIZE / 1024);
}

void switch2_trail_close(void) {
    TrailHeader *trail = g_trail;
    if (!trail)
        return;
    trail->state = TrailState_CleanExit;
    g_trail = NULL;
    memkeeperClose(&g_keeper);
    // Only the handle: runtime threads may still write here after this, so the
    // memory itself stays allocated until the process (or NRO heap) goes away.
    tmemCloseHandle(&g_block);
}

int switch2_trail_active(void) {
    return g_trail != NULL;
}

uint32_t switch2_trail_intern(const char *text, size_t length) {
    TrailHeader *trail = g_trail;
    if (!trail || !text)
        return 0;
    if (length > 1024)
        length = 1024;
    const uint32_t offset = (trail->names_used + 1u) & ~1u;  // 2-byte aligned length field
    if ((uint64_t)offset + 2 + length > trail->names_size)
        return 0;
    uint8_t *names = block() + TRAIL_NAMES_OFFSET;
    const uint16_t stored = (uint16_t)length;
    memcpy(names + offset, &stored, sizeof(stored));
    memcpy(names + offset + 2, text, length);
    trail->names_used = offset + 2 + (uint32_t)length;
    return offset + 1;
}

uint32_t switch2_trail_enter(uint32_t kind, uint32_t name) {
    TrailHeader *trail = g_trail;
    if (!trail || thread_id() != g_main_thread)
        return 0;
    const uint64_t number = trail->main_next;
    TrailCall *record = &main_ring()[number % TRAIL_MAIN_COUNT];
    record->sequence = 0;  // invalid while being rewritten
    atomic_signal_fence(memory_order_seq_cst);
    record->enter_tick = tick();
    record->leave_tick = 0;
    record->name = name;
    record->kind = (uint16_t)kind;
    record->depth = (uint16_t)trail->main_depth;
    record->frame = (uint32_t)trail->frame;
    atomic_thread_fence(memory_order_release);
    record->sequence = (uint32_t)number + 1;
    trail->main_next = number + 1;
    trail->main_depth++;
    // The token is the record's sequence, so a leave after the slot was reused does nothing.
    return (uint32_t)number + 1;
}

void switch2_trail_leave(uint32_t token) {
    TrailHeader *trail = g_trail;
    if (!trail || token == 0)
        return;
    TrailCall *record = &main_ring()[(token - 1) % TRAIL_MAIN_COUNT];
    if (record->sequence == token)
        record->leave_tick = tick();
    if (trail->main_depth)
        trail->main_depth--;
}

void switch2_trail_frame(void) {
    TrailHeader *trail = g_trail;
    if (!trail)
        return;
    trail->frame_tick = tick();
    trail->frame++;
}

void switch2_trail_note(const char *text) {
    TrailHeader *trail = g_trail;
    if (!trail || !text)
        return;
    const uint64_t number = __atomic_fetch_add(&trail->note_next, 1, __ATOMIC_RELAXED);
    TrailNote *note = &note_ring()[number % TRAIL_NOTE_COUNT];
    __atomic_store_n(&note->sequence, 0, __ATOMIC_RELAXED);
    note->tick = tick();
    note->thread = thread_id();
    strncpy(note->text, text, TRAIL_NOTE_TEXT - 1);
    note->text[TRAIL_NOTE_TEXT - 1] = '\0';
    __atomic_store_n(&note->sequence, (uint32_t)number + 1, __ATOMIC_RELEASE);
}

void switch2_trail_jit_begin(const char *type_name, const char *method_name, uint32_t tier) {
    TrailHeader *trail = g_trail;
    if (!trail)
        return;
    const uint64_t number = __atomic_fetch_add(&trail->jit_next, 1, __ATOMIC_RELAXED);
    if (t_jit_depth < JIT_NESTING)
        t_jit_numbers[t_jit_depth] = number;
    t_jit_depth++;
    TrailJit *record = &jit_ring()[number % TRAIL_JIT_COUNT];
    __atomic_store_n(&record->sequence, 0, __ATOMIC_RELAXED);
    record->begin_tick = tick();
    record->end_tick = 0;
    record->thread = thread_id();
    record->tier = (uint16_t)tier;
    record->failed = 0;
    snprintf(record->name, sizeof(record->name), "%s::%s", type_name ? type_name : "?",
             method_name ? method_name : "?");
    __atomic_store_n(&record->sequence, (uint32_t)number + 1, __ATOMIC_RELEASE);
}

void switch2_trail_jit_end(int failed) {
    TrailHeader *trail = g_trail;
    if (!trail || t_jit_depth <= 0)
        return;
    t_jit_depth--;
    if (t_jit_depth >= JIT_NESTING)
        return;
    const uint64_t number = t_jit_numbers[t_jit_depth];
    TrailJit *record = &jit_ring()[number % TRAIL_JIT_COUNT];
    // Another thread may have reused the slot after the ring wrapped.
    if (__atomic_load_n(&record->sequence, __ATOMIC_ACQUIRE) != (uint32_t)number + 1)
        return;
    record->failed = failed ? 1 : 0;
    __atomic_store_n(&record->end_tick, tick(), __ATOMIC_RELEASE);
}

// The runtime suspends and restarts under its thread store lock: one suspender at a time.
void switch2_trail_suspend(uint32_t reason, int for_gc) {
    TrailHeader *trail = g_trail;
    if (!trail)
        return;
    const uint64_t now = tick();
    const uint64_t number = trail->suspend_next;
    TrailSuspend *record = &suspend_ring()[number % TRAIL_SUSPEND_COUNT];
    __atomic_store_n(&record->sequence, 0, __ATOMIC_RELAXED);
    record->begin_tick = now;
    record->end_tick = 0;
    record->reason = reason;
    record->thread = thread_id();
    record->gc_gen = 0xFFFF;
    __atomic_store_n(&record->sequence, (uint32_t)number + 1, __ATOMIC_RELEASE);
    trail->suspend_next = number + 1;
    g_suspend_open = record;

    trail->suspend_reason = reason;
    trail->suspend_thread = record->thread;
    trail->suspend_count++;
    if (for_gc)
        trail->gc_count++;
    __atomic_store_n(&trail->suspend_tick, now, __ATOMIC_RELEASE);
}

void switch2_trail_gc_done(int generation) {
    TrailSuspend *record = g_suspend_open;
    if (g_trail && record)
        record->gc_gen = (uint16_t)generation;
}

void switch2_trail_resume(void) {
    TrailHeader *trail = g_trail;
    if (!trail)
        return;
    TrailSuspend *record = g_suspend_open;
    g_suspend_open = NULL;
    const uint64_t now = tick();
    if (record)
        __atomic_store_n(&record->end_tick, now, __ATOMIC_RELEASE);
    __atomic_store_n(&trail->suspend_tick, 0, __ATOMIC_RELEASE);
}

void switch2_trail_fatal(uint32_t code, uint64_t address, const char *text) {
    TrailHeader *trail = g_trail;
    if (!trail || trail->fatal_tick)
        return;  // Keep the first one.
    trail->fatal_code = code;
    trail->fatal_address = address;
    trail->fatal_thread = thread_id();
    if (text) {
        strncpy(trail->fatal_text, text, TRAIL_FATAL_TEXT - 1);
        trail->fatal_text[TRAIL_FATAL_TEXT - 1] = '\0';
    }
    __atomic_store_n(&trail->fatal_tick, tick(), __ATOMIC_RELEASE);
}
