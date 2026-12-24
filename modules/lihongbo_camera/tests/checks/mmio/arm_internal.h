// AI-assisted: Legacy Linux linker places .mockregs at the MMIO address.
#pragma once
#define getreg32(a) (*(volatile uint32_t *)(a))
#define putreg32(v,a) (*(volatile uint32_t *)(a) = (v))
