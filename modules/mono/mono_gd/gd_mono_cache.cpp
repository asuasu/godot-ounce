/**************************************************************************/
/*  gd_mono_cache.cpp                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "gd_mono_cache.h"

#include "core/error/error_macros.h"

#ifdef SWITCH2_ENABLED
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "platform/switch2/crash_trail.h"
#include "platform/switch2/crash_trail_format.h"
#include "platform/switch2/logging_config.h"
#endif

namespace GDMonoCache {

ManagedCallbacks managed_callbacks;

#ifdef SWITCH2_ENABLED
// Switch 2 profiling for the pipeline stall log: time spent in C# when Godot calls into it on
// the main thread, counted at the outermost call only (time in nested native-to-C# calls is part
// of the outer call). Every managed callback is wrapped; CSharpInstanceBridge_Call (script method
// calls and notifications) is attributed to the script class and method, the other callbacks to
// their own name. Ticks are the CPU system counter (cntpct_el0). The same wrappers feed the crash
// trail. They are installed only when the stall log or the trail is on, and the timing runs only
// with the stall log (cs_profiling, fixed at installation).
namespace {
inline uint64_t switch2_tick() {
	uint64_t tick;
	__asm__ __volatile__("mrs %0, cntpct_el0" : "=r"(tick));
	return tick;
}

struct CsKey {
	const void *klass = nullptr;
	const void *method = nullptr;
	bool operator==(const CsKey &p_other) const { return klass == p_other.klass && method == p_other.method; }
};

struct CsKeyHasher {
	static _FORCE_INLINE_ uint32_t hash(const CsKey &p_key) {
		uint32_t h = hash_murmur3_one_64((uint64_t)p_key.klass);
		return hash_fmix32(hash_murmur3_one_64((uint64_t)p_key.method, h));
	}
};

struct CsEntry {
	String label; // set for entries named by Switch2Compat (slow delegates, awaits)
	String klass;
	StringName method;
	uint64_t frame_ticks = 0;
	uint64_t frame_calls = 0;
	bool touched = false;
};

HashMap<CsKey, CsEntry, CsKeyHasher> cs_entries;
HashMap<String, CsEntry> cs_named;
// Switch2Compat callback that names a delegate (kind 0) or a SignalAwaiter's continuation
// (kind 1) from its GCHandle; called only for calls over cs_slow_ticks.
typedef int (*CsDescriber)(void *p_handle, int p_kind, char *r_buf, int p_len);
CsDescriber cs_describer = nullptr;
uint64_t cs_slow_ticks = 0;
String cs_override;
bool cs_override_set = false;
LocalVector<CsEntry *> cs_touched;
bool cs_profiling = false;
int cs_depth = 0; // Main-thread Godot-to-C# calls open now (CsScope).
uint64_t cs_start = 0;
CsKey cs_key;
const String *cs_key_class = nullptr;
StringName cs_key_method;
uint64_t cs_total_ticks = 0;
uint64_t cs_total_calls = 0;
uint64_t delete_flushes = 0;
uint64_t delete_objects = 0;
uint64_t delete_ticks = 0;
uint64_t delete_cs_ticks = 0;
uint64_t delete_start = 0;
uint64_t delete_cs_start = 0;
StringName cs_callback_names[64];
const String cs_no_class;

// Called by CsScope with cs_depth already counting this call.
void cs_enter(const String *p_class, const StringName &p_method) {
	if (cs_depth != 1) {
		return;
	}
	cs_key_class = p_class ? p_class : &cs_no_class;
	cs_key_method = p_method;
	cs_key.klass = p_class ? (const void *)p_class->ptr() : nullptr;
	cs_key.method = p_method.data_unique_pointer();
	cs_start = switch2_tick();
}

// Called by CsScope before cs_depth drops this call.
void cs_leave() {
	if (cs_depth != 1) {
		return;
	}
	const uint64_t ticks = switch2_tick() - cs_start;
	cs_total_ticks += ticks;
	cs_total_calls++;
	CsEntry *entry;
	if (cs_override_set) {
		cs_override_set = false;
		entry = cs_named.getptr(cs_override);
		if (!entry) {
			CsEntry created;
			created.label = cs_override;
			entry = &cs_named.insert(cs_override, created)->value;
		}
	} else {
		entry = cs_entries.getptr(cs_key);
		if (!entry) {
			CsEntry created;
			created.klass = *cs_key_class;
			created.method = cs_key_method;
			entry = &cs_entries.insert(cs_key, created)->value;
		}
	}
	entry->frame_ticks += ticks;
	entry->frame_calls++;
	if (!entry->touched) {
		entry->touched = true;
		cs_touched.push_back(entry);
	}
}

// Crash trail (platform/switch2/crash_trail.h): every outermost Godot-to-C# call, and every
// delegate and await resume at any depth, named. Godot calls are named natively, once per
// class and method; delegates and awaits by Switch2Compat's namer, from the GCHandle.
typedef uint32_t (*TrailNamer)(void *p_handle, int p_kind);
TrailNamer trail_namer = nullptr;
HashMap<CsKey, uint32_t, CsKeyHasher> trail_ids;
uint32_t trail_fallback_delegate = 0;
uint32_t trail_fallback_await = 0;

uint32_t trail_call_name(const String *p_class, const StringName &p_method) {
	CsKey key;
	key.klass = p_class ? (const void *)p_class->ptr() : nullptr;
	key.method = p_method.data_unique_pointer();
	if (const uint32_t *id = trail_ids.getptr(key)) {
		return *id;
	}
	const String name = p_class ? *p_class + "." + String(p_method) : String(p_method);
	const CharString utf8 = name.utf8();
	const uint32_t id = switch2_trail_intern(utf8.get_data(), utf8.length());
	trail_ids.insert(key, id);
	return id;
}

uint32_t trail_handle_name(void *p_handle, int p_kind) {
	uint32_t id = trail_namer && p_handle ? trail_namer(p_handle, p_kind) : 0;
	if (id == 0) {
		uint32_t &fallback = p_kind == 0 ? trail_fallback_delegate : trail_fallback_await;
		if (fallback == 0) {
			const char *text = p_kind == 0 ? "(delegate)" : "(await resume)";
			fallback = switch2_trail_intern(text, strlen(text));
		}
		id = fallback;
	}
	return id;
}

struct CsScope {
	bool active;
	uint32_t trail = 0;
	CsScope(const String *p_class, const StringName &p_method, void *p_handle = nullptr, int p_handle_kind = -1) :
			active(Thread::is_main_thread()) {
		if (active) {
			cs_depth++;
			if (cs_profiling) {
				cs_enter(p_class, p_method);
			}
			if (switch2_trail_active()) {
				if (p_handle_kind >= 0) {
					trail = switch2_trail_enter(p_handle_kind == 0 ? TrailKind_Delegate : TrailKind_AwaitResume,
							trail_handle_name(p_handle, p_handle_kind));
				} else if (cs_depth == 1) {
					trail = switch2_trail_enter(TrailKind_GodotCall, trail_call_name(p_class, p_method));
				}
			}
		}
	}
	~CsScope() {
		if (active) {
			switch2_trail_leave(trail);
			if (cs_profiling) {
				cs_leave();
			}
			cs_depth--;
		}
	}
};

template <typename F, int N>
struct CsTimed;

template <typename R, typename... A, int N>
struct CsTimed<R(GD_CLR_STDCALL *)(A...), N> {
	static inline R(GD_CLR_STDCALL *orig)(A...) = nullptr;
	static R GD_CLR_STDCALL call(A... p_args) {
		CsScope scope(nullptr, cs_callback_names[N]);
		return orig(p_args...);
	}
};

template <typename F, int N>
void switch2_wrap(F &r_callback, const char *p_name) {
	static_assert(N < 64, "too many managed callbacks");
	cs_callback_names[N] = StringName(p_name);
	CsTimed<F, N>::orig = r_callback;
	r_callback = &CsTimed<F, N>::call;
}

// Names the outermost call when it was slow; the name replaces the callback's own at cs_leave.
void cs_describe_if_slow(const CsScope &p_scope, void *p_handle, int p_kind, const char *p_prefix) {
	if (!cs_profiling || !p_scope.active || cs_depth != 1 || !cs_describer || switch2_tick() - cs_start < cs_slow_ticks) {
		return;
	}
	char buf[256];
	const int n = cs_describer(p_handle, p_kind, buf, sizeof(buf));
	if (n > 0) {
		cs_override = String(p_prefix) + String::utf8(buf, MIN(n, (int)sizeof(buf)));
		cs_override_set = true;
	}
}

ManagedCallbacks::FuncDelegateUtils_InvokeWithVariantArgs cs_invoke_orig = nullptr;
ManagedCallbacks::FuncSignalAwaiter_SignalCallback cs_signal_orig = nullptr;
StringName cs_invoke_name;
StringName cs_signal_name;

void GD_CLR_STDCALL cs_invoke(GCHandleIntPtr p_handle, void *p_trampoline, const Variant **p_args, int32_t p_count, const Variant *r_ret) {
	CsScope scope(nullptr, cs_invoke_name, p_handle.value, 0);
	cs_invoke_orig(p_handle, p_trampoline, p_args, p_count, r_ret);
	cs_describe_if_slow(scope, p_handle.value, 0, "delegate ");
}

void GD_CLR_STDCALL cs_signal(GCHandleIntPtr p_handle, const Variant **p_args, int32_t p_count, bool *r_awaiter_is_null) {
	CsScope scope(nullptr, cs_signal_name, p_handle.value, 1);
	cs_signal_orig(p_handle, p_args, p_count, r_awaiter_is_null);
	cs_describe_if_slow(scope, p_handle.value, 1, "await ");
}

ManagedCallbacks::FuncCSharpInstanceBridge_Call cs_call_orig = nullptr;

bool GD_CLR_STDCALL cs_call(GCHandleIntPtr p_handle, const StringName *p_method, const Variant **p_args, int32_t p_count, Callable::CallError *r_error, Variant *r_ret) {
	const String *klass = switch2_cs_pending_class;
	switch2_cs_pending_class = nullptr;
	CsScope scope(klass, *p_method);
	return cs_call_orig(p_handle, p_method, p_args, p_count, r_error, r_ret);
}
} // namespace

const String *switch2_cs_pending_class = nullptr;

void switch2_wrap_managed_callbacks() {
	// The trail is opened (or found unavailable) before the runtime starts.
	cs_profiling = switch2_config_flag("logging", "pipeline_stalls", false);
	if (!cs_profiling && !switch2_trail_active()) {
		return;
	}
#define SWITCH2_WRAP(m_index, m_class, m_method) switch2_wrap<decltype(managed_callbacks.m_class##_##m_method), m_index>(managed_callbacks.m_class##_##m_method, #m_class "." #m_method)
	SWITCH2_WRAP(2, DelegateUtils, DelegateEquals);
	SWITCH2_WRAP(3, DelegateUtils, DelegateHash);
	SWITCH2_WRAP(4, DelegateUtils, GetArgumentCount);
	SWITCH2_WRAP(5, DelegateUtils, TrySerializeDelegateWithGCHandle);
	SWITCH2_WRAP(6, DelegateUtils, TryDeserializeDelegateWithGCHandle);
	SWITCH2_WRAP(7, ScriptManagerBridge, FrameCallback);
	SWITCH2_WRAP(8, ScriptManagerBridge, CreateManagedForGodotObjectBinding);
	SWITCH2_WRAP(9, ScriptManagerBridge, CreateManagedForGodotObjectScriptInstance);
	SWITCH2_WRAP(10, ScriptManagerBridge, GetScriptNativeName);
	SWITCH2_WRAP(11, ScriptManagerBridge, GetGlobalClassName);
	SWITCH2_WRAP(12, ScriptManagerBridge, SetGodotObjectPtr);
	SWITCH2_WRAP(13, ScriptManagerBridge, RaiseEventSignal);
	SWITCH2_WRAP(14, ScriptManagerBridge, ScriptIsOrInherits);
	SWITCH2_WRAP(15, ScriptManagerBridge, AddScriptBridge);
	SWITCH2_WRAP(16, ScriptManagerBridge, GetOrCreateScriptBridgeForPath);
	SWITCH2_WRAP(17, ScriptManagerBridge, RemoveScriptBridge);
	SWITCH2_WRAP(18, ScriptManagerBridge, TryReloadRegisteredScriptWithClass);
	SWITCH2_WRAP(19, ScriptManagerBridge, UpdateScriptClassInfo);
	SWITCH2_WRAP(20, ScriptManagerBridge, SwapGCHandleForType);
	SWITCH2_WRAP(21, ScriptManagerBridge, GetPropertyInfoList);
	SWITCH2_WRAP(22, ScriptManagerBridge, GetPropertyDefaultValues);
	SWITCH2_WRAP(23, ScriptManagerBridge, CallStatic);
	SWITCH2_WRAP(24, CSharpInstanceBridge, Set);
	SWITCH2_WRAP(25, CSharpInstanceBridge, Get);
	SWITCH2_WRAP(26, CSharpInstanceBridge, CallDispose);
	SWITCH2_WRAP(27, CSharpInstanceBridge, CallToString);
	SWITCH2_WRAP(28, CSharpInstanceBridge, HasMethodUnknownParams);
	SWITCH2_WRAP(29, CSharpInstanceBridge, SerializeState);
	SWITCH2_WRAP(30, CSharpInstanceBridge, DeserializeState);
	SWITCH2_WRAP(31, GCHandleBridge, FreeGCHandle);
	SWITCH2_WRAP(32, GCHandleBridge, GCHandleIsTargetCollectible);
	SWITCH2_WRAP(33, DebuggingUtils, GetCurrentStackInfo);
	SWITCH2_WRAP(34, DisposablesTracker, OnGodotShuttingDown);
	SWITCH2_WRAP(35, GD, OnCoreApiAssemblyLoaded);
#undef SWITCH2_WRAP
	cs_call_orig = managed_callbacks.CSharpInstanceBridge_Call;
	managed_callbacks.CSharpInstanceBridge_Call = &cs_call;
	cs_invoke_name = StringName("DelegateUtils.InvokeWithVariantArgs");
	cs_invoke_orig = managed_callbacks.DelegateUtils_InvokeWithVariantArgs;
	managed_callbacks.DelegateUtils_InvokeWithVariantArgs = &cs_invoke;
	cs_signal_name = StringName("SignalAwaiter.SignalCallback");
	cs_signal_orig = managed_callbacks.SignalAwaiter_SignalCallback;
	managed_callbacks.SignalAwaiter_SignalCallback = &cs_signal;
}

void switch2_delete_flush_begin() {
	delete_start = switch2_tick();
	delete_cs_start = cs_total_ticks;
}

void switch2_delete_flush_end(uint64_t p_objects) {
	delete_flushes++;
	delete_objects += p_objects;
	delete_ticks += switch2_tick() - delete_start;
	delete_cs_ticks += cs_total_ticks - delete_cs_start;
}

// out: 0 tick frequency, 1 C# ticks, 2 C# calls (outermost, main thread), 3 delete-queue
// flushes with objects, 4 objects deleted, 5 flush ticks, 6 C# ticks inside flushes.
extern "C" int switch2_cs_stats(uint64_t *out, int count) {
	uint64_t frequency;
	__asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(frequency));
	const uint64_t values[] = { frequency, cs_total_ticks, cs_total_calls, delete_flushes, delete_objects, delete_ticks, delete_cs_ticks };
	int written = 0;
	for (; out && written < count && written < (int)(sizeof(values) / sizeof(values[0])); written++) {
		out[written] = values[written];
	}
	return written;
}

// Writes the C# entries with the most time since the last switch2_cs_frame_mark, as
// "Class.Method=ms/calls" separated by spaces (callbacks other than script calls have no class).
// Returns the length written, without the terminating zero.
extern "C" int switch2_cs_frame_top(char *buf, int len, int max_entries) {
	if (!buf || len <= 0) {
		return 0;
	}
	uint64_t frequency;
	__asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(frequency));
	LocalVector<CsEntry *> order = cs_touched;
	struct ByTicks {
		_FORCE_INLINE_ bool operator()(const CsEntry *a, const CsEntry *b) const { return a->frame_ticks > b->frame_ticks; }
	};
	order.sort_custom<ByTicks>();
	String text;
	for (uint32_t i = 0; i < order.size() && (int)i < max_entries; i++) {
		const CsEntry *e = order[i];
		if (!text.is_empty()) {
			text += " ";
		}
		const String name = !e->label.is_empty() ? e->label : (e->klass.is_empty() ? String() : e->klass + ".") + String(e->method);
		text += name + "=" +
				String::num(e->frame_ticks * 1000.0 / frequency, 1) + "/" + itos(e->frame_calls);
	}
	const CharString utf8 = text.utf8();
	const int n = MIN(len - 1, utf8.length());
	memcpy(buf, utf8.get_data(), n);
	buf[n] = 0;
	return n;
}

// Switch2Compat registers its describer; slow_usec is the threshold for naming a call.
// Switch2Compat's crash trail namer: returns a trail name ID for a delegate (kind 0) or a
// SignalAwaiter (kind 1) GCHandle, or 0.
extern "C" void switch2_trail_set_namer(void *p_namer) {
	trail_namer = (TrailNamer)p_namer;
}

extern "C" void switch2_cs_set_describer(void *p_describer, uint64_t p_slow_usec) {
	uint64_t frequency;
	__asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(frequency));
	cs_slow_ticks = p_slow_usec * frequency / 1000000;
	cs_describer = (CsDescriber)p_describer;
}

// A slow piece of work inside the current outermost call, named by Switch2Compat (async
// continuations run by the frame callback). Shown with the frame's entries; totals unchanged.
extern "C" void switch2_cs_note(const char *p_name, uint64_t p_usec) {
	if (!Thread::is_main_thread() || !p_name) {
		return;
	}
	uint64_t frequency;
	__asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(frequency));
	const String label = String("async ") + String::utf8(p_name);
	CsEntry *entry = cs_named.getptr(label);
	if (!entry) {
		CsEntry created;
		created.label = label;
		entry = &cs_named.insert(label, created)->value;
	}
	entry->frame_ticks += p_usec * frequency / 1000000;
	entry->frame_calls++;
	if (!entry->touched) {
		entry->touched = true;
		cs_touched.push_back(entry);
	}
}

extern "C" void switch2_cs_frame_mark() {
	for (CsEntry *e : cs_touched) {
		e->frame_ticks = 0;
		e->frame_calls = 0;
		e->touched = false;
	}
	cs_touched.clear();
}
#endif // SWITCH2_ENABLED

bool godot_api_cache_updated = false;

void update_godot_api_cache(const ManagedCallbacks &p_managed_callbacks) {
	int checked_count = 0;

#define CHECK_CALLBACK_NOT_NULL_IMPL(m_var, m_class, m_method)                             \
	{                                                                                      \
		ERR_FAIL_NULL_MSG(m_var,                                                           \
				"Mono Cache: Managed callback for '" #m_class "_" #m_method "' is null."); \
		checked_count += 1;                                                                \
	}

#define CHECK_CALLBACK_NOT_NULL(m_class, m_method) CHECK_CALLBACK_NOT_NULL_IMPL(p_managed_callbacks.m_class##_##m_method, m_class, m_method)

	CHECK_CALLBACK_NOT_NULL(SignalAwaiter, SignalCallback);
	CHECK_CALLBACK_NOT_NULL(DelegateUtils, InvokeWithVariantArgs);
	CHECK_CALLBACK_NOT_NULL(DelegateUtils, DelegateEquals);
	CHECK_CALLBACK_NOT_NULL(DelegateUtils, DelegateHash);
	CHECK_CALLBACK_NOT_NULL(DelegateUtils, GetArgumentCount);
	CHECK_CALLBACK_NOT_NULL(DelegateUtils, TrySerializeDelegateWithGCHandle);
	CHECK_CALLBACK_NOT_NULL(DelegateUtils, TryDeserializeDelegateWithGCHandle);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, FrameCallback);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, CreateManagedForGodotObjectBinding);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, CreateManagedForGodotObjectScriptInstance);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, GetScriptNativeName);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, GetGlobalClassName);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, SetGodotObjectPtr);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, RaiseEventSignal);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, ScriptIsOrInherits);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, AddScriptBridge);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, GetOrCreateScriptBridgeForPath);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, RemoveScriptBridge);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, TryReloadRegisteredScriptWithClass);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, UpdateScriptClassInfo);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, SwapGCHandleForType);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, GetPropertyInfoList);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, GetPropertyDefaultValues);
	CHECK_CALLBACK_NOT_NULL(ScriptManagerBridge, CallStatic);
	CHECK_CALLBACK_NOT_NULL(CSharpInstanceBridge, Call);
	CHECK_CALLBACK_NOT_NULL(CSharpInstanceBridge, Set);
	CHECK_CALLBACK_NOT_NULL(CSharpInstanceBridge, Get);
	CHECK_CALLBACK_NOT_NULL(CSharpInstanceBridge, CallDispose);
	CHECK_CALLBACK_NOT_NULL(CSharpInstanceBridge, CallToString);
	CHECK_CALLBACK_NOT_NULL(CSharpInstanceBridge, HasMethodUnknownParams);
	CHECK_CALLBACK_NOT_NULL(CSharpInstanceBridge, SerializeState);
	CHECK_CALLBACK_NOT_NULL(CSharpInstanceBridge, DeserializeState);
	CHECK_CALLBACK_NOT_NULL(GCHandleBridge, FreeGCHandle);
	CHECK_CALLBACK_NOT_NULL(GCHandleBridge, GCHandleIsTargetCollectible);
	CHECK_CALLBACK_NOT_NULL(DebuggingUtils, GetCurrentStackInfo);
	CHECK_CALLBACK_NOT_NULL(DisposablesTracker, OnGodotShuttingDown);
	CHECK_CALLBACK_NOT_NULL(GD, OnCoreApiAssemblyLoaded);

	managed_callbacks = p_managed_callbacks;
#ifdef SWITCH2_ENABLED
	switch2_wrap_managed_callbacks();
#endif

	// It's easy to forget to add new callbacks here, so this should help
	if (checked_count * sizeof(void *) != sizeof(ManagedCallbacks)) {
		int missing_count = (sizeof(ManagedCallbacks) / sizeof(void *)) - checked_count;
		WARN_PRINT("The presence of " + itos(missing_count) + " callback(s) was not validated");
	}

	godot_api_cache_updated = true;
}
} // namespace GDMonoCache
