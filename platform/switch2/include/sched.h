#pragma once

#include_next <sched.h>
#include <stdint.h>
#include <string.h>

#ifndef _SYS_CPUSET_H_
#define _SYS_CPUSET_H_

typedef struct {
    uint64_t bits[16];
} cpu_set_t;

#define CPU_ZERO(set) memset((set), 0, sizeof(cpu_set_t))
#define CPU_SET(index, set) ((set)->bits[(index) / 64] |= 1ULL << ((index) % 64))
#define CPU_COUNT(set) __builtin_popcountll((set)->bits[0]) + __builtin_popcountll((set)->bits[1]) + \
    __builtin_popcountll((set)->bits[2]) + __builtin_popcountll((set)->bits[3]) + \
    __builtin_popcountll((set)->bits[4]) + __builtin_popcountll((set)->bits[5]) + \
    __builtin_popcountll((set)->bits[6]) + __builtin_popcountll((set)->bits[7]) + \
    __builtin_popcountll((set)->bits[8]) + __builtin_popcountll((set)->bits[9]) + \
    __builtin_popcountll((set)->bits[10]) + __builtin_popcountll((set)->bits[11]) + \
    __builtin_popcountll((set)->bits[12]) + __builtin_popcountll((set)->bits[13]) + \
    __builtin_popcountll((set)->bits[14]) + __builtin_popcountll((set)->bits[15])

#ifdef __cplusplus
extern "C" {
#endif

int pthread_getaffinity_np(pthread_t thread, size_t size, cpu_set_t *set);

#ifdef __cplusplus
}
#endif

#endif
