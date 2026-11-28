#ifdef SWITCH2_ENABLED
#define VMA_USE_STL_SHARED_MUTEX 0
#endif
#define VMA_IMPLEMENTATION
#ifdef DEBUG_ENABLED
#ifndef _MSC_VER
#define _DEBUG
#endif
#endif
#include "vk_mem_alloc.h"
