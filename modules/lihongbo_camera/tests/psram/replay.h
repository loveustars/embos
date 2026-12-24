/* Host-only MMIO and NuttX primitives. */
#pragma once
#include <stdint.h>
typedef unsigned int irqstate_t;
irqstate_t enter_critical_section(void);
void leave_critical_section(irqstate_t flags);
void fence(void);
void up_udelay(unsigned int us);
uint32_t rd(uintptr_t addr);
void wr(uintptr_t addr, uint32_t value);
