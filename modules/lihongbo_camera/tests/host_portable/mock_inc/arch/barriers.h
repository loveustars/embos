// AI-assisted: Count barriers in host MMIO model.
#pragma once
void host_dsb(void);
#define UP_DSB() host_dsb()
