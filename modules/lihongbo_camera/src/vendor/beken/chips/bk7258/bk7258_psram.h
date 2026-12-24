/* AI-assisted. BK7258 secure CPU0 only, cold boot, exclusive ownership.
 * No heap registration. See docs/BK7258_CP_PSRAM.md before enabling.
 */
#ifndef BK7258_PSRAM_H
#define BK7258_PSRAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Call after .bss init with AP parked. Never use across power loss.
 * Ready means controller initialized, not DMA or allocator permission.
 */

int bk7258_psram_init(void);
bool bk7258_psram_is_ready(void);

/* DESTRUCTIVE. Caller reserves the entire range, stops all bus masters
 * and keeps D-cache off. Both arguments must be multiples of 32 bytes.
 * Returns zero or negative errno. Never run over a live heap/frame.
 */

int bk7258_psram_selftest(uintptr_t base, size_t bytes);

#endif
