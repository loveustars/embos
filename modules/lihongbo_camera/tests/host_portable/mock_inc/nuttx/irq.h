// AI-assisted: CP critical sections and normal IRQ attachment.
#pragma once
#include <arch/chip/irq.h>
typedef unsigned int irqstate_t;
typedef int (*xcpt_t)(int, void *, void *);
irqstate_t enter_critical_section(void);
void leave_critical_section(irqstate_t flags);
int irq_attach(int irq, xcpt_t handler, void *arg);
void irq_detach(int irq);
void up_disable_irq(int irq);
void up_enable_irq(int irq);
