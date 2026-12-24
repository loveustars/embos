// AI-assisted: arm_m/nvic.h, openVela dd92bcf4.
#pragma once
#define NVIC_IRQ_CLRPEND(n) (0xe000e280u + 4u * ((n) >> 5))
#define NVIC_INTCTRL 0xe000ed04u
#define NVIC_INTCTRL_PENDSTSET (1u << 26)
#define NVIC_SYSTICK_CURRENT 0xe000e018u
