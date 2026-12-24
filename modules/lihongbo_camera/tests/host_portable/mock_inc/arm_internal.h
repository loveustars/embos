// AI-assisted: Redirect only NuttX primitives, including fail-stop.
#pragma once
#include <stdint.h>
uint32_t getreg32(uintptr_t addr);
void putreg32(uint32_t value, uintptr_t addr);
void modifyreg32(uintptr_t addr, uint32_t clearbits, uint32_t setbits);
_Noreturn void host_panic(void);
#define PANIC() host_panic()
