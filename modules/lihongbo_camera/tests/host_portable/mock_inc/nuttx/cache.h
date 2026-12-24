// AI-assisted: Trace frame ownership transfers.
#pragma once
#include <stdint.h>
#define up_get_dcache_linesize() 32
void up_flush_dcache(uintptr_t start, uintptr_t end);
void up_invalidate_dcache(uintptr_t start, uintptr_t end);
