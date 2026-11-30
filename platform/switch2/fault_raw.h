#pragma once

#include <switch.h>

extern "C" void switch2_fault_raw(u64 kind, const u64 *left, const u64 *frame);
void switch2_fault_loader();
int switch2_erpt_last(char *to, size_t size, s64 from, s64 to_time);
void switch2_check_previous_crash();
void switch2_mark_running();
void switch2_erpt_dump();
void switch2_fault_probe();
