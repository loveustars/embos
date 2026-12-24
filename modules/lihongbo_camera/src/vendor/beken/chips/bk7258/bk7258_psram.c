/* AI-assisted port of Beken's CP sequence (Apache-2.0).
 * Copyright 2020-2021 Beken. Changes: cold boot only, bounded waits,
 * strict detection, rollback, isolated destructive test, no RTOS heap.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Source key, bekencorp/bk_avdk_smp@398cab28b938e69ba2071a597daf00845dd080b6
 * A = cp/components/cmsis/CMSIS_5/CMSIS/Core/Include/core_star.h
 * B = cp/include/soc/bk7258/reg_base.h
 * S = cp/middleware/soc/bk7258/soc/sys_reg.h
 * L = cp/middleware/soc/bk7258/hal/sys_ll.h
 * Y = cp/middleware/soc/bk7258/hal/sys_hal.c
 * P = cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h
 * M = cp/middleware/soc/common/hal/include/psram_hal.h
 * H = cp/middleware/soc/common/hal/psram_hal.c
 * D = cp/middleware/driver/psram/psram_driver.c
 * G = bk_solution_ai@5e3ad9e818d3a3962eb45db23fd71b61238db5af
 *     projects/beken_genie/partitions/bk7258/ram_regions.csv
 */

#ifndef BK7258_PSRAM_HOST
#  include <nuttx/config.h>
#  ifdef CONFIG_SMP
#    error "BK7258 PSRAM requires a single secure CP owner"
#  endif
#  include <nuttx/arch.h>
#  include <nuttx/irq.h>
#  include <nuttx/spinlock.h>
#  include <arch/barriers.h>
#  include "arm_internal.h"
#endif
#include <errno.h>
#include "bk7258_psram.h"

#ifdef BK7258_PSRAM_HOST
#  include "replay.h"
#else
#  define rd(a)    getreg32(a)
#  define wr(a,v)  putreg32((v), (a))
#  define fence()  UP_DSB()
#endif

#define CPU_CCR      0xe000ed14u       /* cp/components/cmsis/CMSIS_5/CMSIS/Core/Include/core_star.h:517,2333,2347 */
#define DCACHE_ON    (1u << 16)        /* cp/components/cmsis/CMSIS_5/CMSIS/Core/Include/core_star.h:675-676 */
#define SYS          0x44010000u       /* cp/include/soc/bk7258/reg_base.h:19-28,51 secure CP */
#define CLK          (SYS + 0x24u)     /* cp/middleware/soc/bk7258/soc/sys_reg.h:242 */
#define DIV          (1u << 4)         /* cp/middleware/soc/bk7258/soc/sys_reg.h:250-251 cp/middleware/soc/common/hal/psram_hal.c:93-98 */
#define SEL          (1u << 5)         /* cp/middleware/soc/bk7258/soc/sys_reg.h:253-254 cp/middleware/soc/common/hal/psram_hal.c:93-98 */
#define GATE         (SYS + 0x30u)     /* cp/middleware/soc/bk7258/soc/sys_reg.h:344 */
#define ENABLE       (1u << 19)        /* cp/middleware/soc/bk7258/soc/sys_reg.h:403-404 cp/middleware/soc/common/hal/psram_hal.c:435 */
#define POWER        (SYS + 0x40u)     /* cp/middleware/soc/bk7258/soc/sys_reg.h:673 */
#define AHBP_DOWN    (1u << 5)         /* cp/middleware/soc/bk7258/soc/sys_reg.h:690-691 cp/middleware/soc/bk7258/hal/sys_hal.c:135-147 */
#define SPI_STATE    (SYS + 0xe8u)     /* cp/middleware/soc/bk7258/hal/sys_ll.h:36-44 cp/middleware/soc/bk7258/bk7258.defconfig:236 */
#define BUSY13       (1u << 13)        /* cp/middleware/soc/bk7258/hal/sys_ll.h:40-44,51-58 cp/middleware/soc/bk7258/soc/sys_reg.h:2066,2674 */
#define ANA5         (SYS + 0x114u)    /* cp/middleware/soc/bk7258/soc/sys_reg.h:2307 */
#define DPLL_EN      (1u << 5)         /* cp/middleware/soc/bk7258/soc/sys_reg.h:2324-2325 cp/middleware/soc/bk7258/hal/sys_hal.c:2444-2447 */
#define ANA13        (SYS + 0x134u)    /* cp/middleware/soc/bk7258/soc/sys_reg.h:2674 cp/middleware/soc/bk7258/hal/sys_ll.h:7892-7912 */
#define SWB          (1u << 28)        /* cp/middleware/soc/bk7258/soc/sys_reg.h:2706-2707 cp/middleware/soc/common/hal/psram_hal.c:140-142 */
#define VSEL         (3u << 29)        /* cp/middleware/soc/bk7258/soc/sys_reg.h:2709-2710 */
#define VCODE        0u                /* cp/middleware/soc/common/hal/psram_hal.c:140-142 cp/middleware/soc/bk7258/hal/sys_hal.c:2464-2473 */
#define LDO          (1u << 31)        /* cp/middleware/soc/bk7258/soc/sys_reg.h:2712-2713 cp/middleware/soc/bk7258/hal/sys_hal.c:2434-2437 */

#define CTRL         0x46080000u       /* cp/include/soc/bk7258/reg_base.h:76 cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h:25 */
#define GLOBAL       (CTRL + 0x08u)    /* cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h:44 */
#define RESET_N      (1u << 0)         /* cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h:45-46,66-72 cp/middleware/soc/common/hal/psram_hal.c:368 */
#define BYPASS       (1u << 1)         /* cp/middleware/soc/common/hal/psram_hal.c:370-373 */
#define MODE         (CTRL + 0x10u)    /* cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h:84-94 */
#define APS64_MODE   0xd8054041u       /* cp/middleware/soc/common/hal/include/psram_hal.h:33 cp/middleware/soc/common/hal/psram_hal.c:221 */
#define APS128_MODE  0xd8054049u       /* cp/middleware/soc/common/hal/include/psram_hal.h:34 cp/middleware/soc/common/hal/psram_hal.c:313 */
#define TIMING       (CTRL + 0x14u)    /* cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h:106-116 */
#define APS_TIMING   0x380u            /* cp/middleware/soc/common/hal/psram_hal.c:223,316 */
#define CMD          (CTRL + 0x20u)    /* cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h:119-129 */
#define RESET_CMD    4u                /* cp/middleware/soc/common/hal/psram_hal.c:33-36 */
#define WRITE_CMD    1u                /* cp/middleware/soc/common/hal/psram_hal.c:38-43 */
#define READ_CMD     2u                /* cp/middleware/soc/common/hal/psram_hal.c:52-57 */
#define ADDR         (CTRL + 0x24u)    /* cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h:132-142 */
#define WDATA        (CTRL + 0x28u)    /* cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h:145-155 */
#define RDATA        (CTRL + 0x2cu)    /* cp/middleware/soc/bk7258/hal/psram_ll_macro_def.h:158-163 */
#define APS64_ID     0x8d09u           /* cp/middleware/soc/common/hal/include/psram_hal.h:39 cp/middleware/driver/psram/psram_driver.c:333-336 */
#define APS128_ID    0x8d08u           /* cp/middleware/soc/common/hal/include/psram_hal.h:46 cp/middleware/driver/psram/psram_driver.c:337-340 */
#define MR0          0u                /* cp/middleware/soc/common/hal/psram_hal.c:230,322 */
#define MR0_FIELDS   0x1fu             /* cp/middleware/soc/common/hal/psram_hal.c:250,341 */
#define MR0_64       ((4u << 2) | 3u)  /* cp/middleware/soc/common/hal/psram_hal.c:250 */
#define MR0_128      ((6u << 2) | 2u)  /* cp/middleware/soc/common/hal/psram_hal.c:341 */
#define MR4          4u                /* cp/middleware/soc/common/hal/psram_hal.c:255,345 */
#define MR4_FIELDS   (7u << 5)         /* cp/middleware/soc/common/hal/psram_hal.c:261,350 */
#define MR4_VALUE    (6u << 5)         /* cp/middleware/soc/common/hal/psram_hal.c:261,350 */
#define MR8          8u                /* cp/middleware/soc/common/hal/psram_hal.c:354 */
#define MR8_SET      0x40u             /* cp/middleware/soc/common/hal/psram_hal.c:356 */
#define SHORT_SPIN   500u              /* cp/middleware/soc/common/hal/psram_hal.c:228,320,422 */
#define CLOCK_SPIN   3000u             /* cp/middleware/soc/common/hal/psram_hal.c:450 */
#define SETTLE_US    1000u             /* cp/middleware/soc/common/hal/psram_hal.c:425 cp/middleware/driver/psram/psram_driver.c:323 */
#define ATTEMPTS     5u                /* cp/middleware/soc/common/hal/psram_hal.c:48-50 */
#define POLLS        10u               /* cp/middleware/soc/common/hal/psram_hal.c:55-64 */
#define POLL_SPIN    5000u             /* cp/middleware/soc/common/hal/psram_hal.c:59 */
#define POOL_START   0x60190000u       /* cp/include/soc/bk7258/reg_base.h:43 G:12-15 */
#define POOL_END     0x60700000u       /* cp/include/soc/bk7258/reg_base.h:43 G:15-16, exclusive */

static bool g_busy;
static bool g_ready;

static void spin(volatile uint32_t n)
{
  while (n-- != 0)  /* H:23-26, iterations, not microseconds */
    {
    }
}

static void update(uintptr_t addr, uint32_t mask, uint32_t value)
{
  irqstate_t flags = enter_critical_section();
  wr(addr, (rd(addr) & ~mask) | (value & mask));
  leave_critical_section(flags);
}

/* Reuse H:55-64 read budget for write and analog completion too.
 * L:58 and H:43 otherwise wait forever. Never issue a second analog
 * write if the first is still pending. A stuck SPI requires cold reset.
 */

static int wait_clear(uintptr_t addr, uint32_t mask)
{
  for (unsigned int i = 0; i < POLLS; i++)
    {
      if ((rd(addr) & mask) == 0)
        {
          return 0;
        }

      spin(POLL_SPIN);
    }

  return -ETIMEDOUT;
}

static int analog(uint32_t mask, uint32_t value)
{
  if (wait_clear(SPI_STATE, BUSY13) < 0)
    {
      return -ETIMEDOUT;
    }

  update(ANA13, mask, value);
  if (wait_clear(SPI_STATE, BUSY13) < 0)
    {
      return -ETIMEDOUT;
    }

  return ((rd(ANA13) ^ value) & mask) ? -EIO : 0;
}

static int read_mr(uint32_t addr, uint32_t *value)
{
  wr(ADDR, addr);
  wr(CMD, READ_CMD);
  int ret = wait_clear(CMD, READ_CMD);
  if (ret == 0)
    {
      *value = rd(RDATA);
    }

  return ret;
}

static int write_mr(uint32_t addr, uint32_t value)
{
  wr(ADDR, addr);
  wr(WDATA, value);
  wr(CMD, WRITE_CMD);
  return wait_clear(CMD, WRITE_CMD);
}

/* H:209-265,310-359. Reset has a fixed delay, no documented busy poll.
 * On a read timeout restart the whole profile (H:72-75, MRs may be lost).
 * Do not retry an ambiguous write. A completed nonmatching ID is not a
 * timeout. No W955 fallback: H:285-307 never compares the returned ID.
 */

static int probe(bool large, bool recover, bool *matched)
{
  uint32_t value;
  for (unsigned int i = 0; i < ATTEMPTS; i++)
    {
      if (i != 0 || recover)
        {
          update(GLOBAL, RESET_N, 0);             /* H:72 */
          update(GLOBAL, RESET_N, RESET_N);       /* H:73 */
          update(GLOBAL, BYPASS, BYPASS);         /* H:370-373 */
        }

      wr(MODE, large ? APS128_MODE : APS64_MODE);
      wr(TIMING, APS_TIMING);
      wr(CMD, RESET_CMD);
      spin(SHORT_SPIN);

      if (read_mr(MR0, &value) < 0)
        {
          continue;
        }

      if (value != (large ? APS128_ID : APS64_ID))
        {
          return -ENODEV;
        }

      *matched = true;
      value = (value & ~MR0_FIELDS) | (large ? MR0_128 : MR0_64);
      if (write_mr(MR0, value) < 0)
        {
          return -ETIMEDOUT;
        }

      if (!large && read_mr(MR0, &value) < 0)    /* H:254 */
        {
          continue;
        }

      if (read_mr(MR4, &value) < 0)
        {
          continue;
        }

      if (write_mr(MR4, (value & ~MR4_FIELDS) | MR4_VALUE) < 0)
        {
          return -ETIMEDOUT;
        }

      if (!large)
        {
          return 0;
        }

      if (read_mr(MR8, &value) == 0)
        {
          return write_mr(MR8, value | MR8_SET);
        }
    }

  return -ETIMEDOUT;
}

/* Single cold-start owner, AP parked, no competing PM, QSPI or analog
 * writers. H:140-142 requests "1.95 V" but Y:2466 labels (1,0) 1.80 V.
 * Confirm rail and boot trims before use. D:173-181 has no training.
 * Do not guess OTP/BGCAL or DPLL trims (cp/components/bk_init/
 * components_init.c:97-129,238-251, Y:1938-1948). EN is not PLL lock.
 * The separate PM vote in cp/middleware/driver/pwr_clk/pwr_clk.c:
 * 727-737 may require VDDDIG ramp (Y:530-565). Board must qualify this
 * shared rail before calling. Never change core voltage in this driver.
 * Y:2820-2825,2877 brackets bulk ANA8..13 setup with ANA9.SPI_LATCH1V.
 * Y:2434-2437,2464-2473 does not toggle it for individual PSRAM fields.
 * Follow that narrower sequence. Register readback cannot prove voltage.
 * Y:2659-2709,2793-2814 is shared DPLL calibration, required upstream.
 * Do not retrigger while executing from flash. If boot setup is unknown,
 * keep this module disabled until P0 confirms the clock and rails.
 * If unstable, withhold the pool, restore P0 and compare vendor boot.
 */

static int bringup(void)
{
  if ((rd(ANA5) & DPLL_EN) == 0)
    {
      return -EAGAIN;
    }

  if (wait_clear(SPI_STATE, BUSY13) < 0)
    {
      return -ETIMEDOUT;
    }

  uint32_t old_ana = rd(ANA13);
  if ((old_ana & LDO) || (rd(GATE) & ENABLE))
    {
      return -EBUSY;
    }

  int ret = analog(SWB, SWB);
  if (ret == 0)
    {
      ret = analog(VSEL, VCODE);
    }

  if (ret == 0)
    {
      spin(SHORT_SPIN);
      ret = analog(LDO, LDO);
    }

  if (ret == 0)
    {
      up_udelay(SETTLE_US);
      uint32_t old_power = rd(POWER);
      uint32_t old_clk = rd(CLK);
      if (old_power & AHBP_DOWN)
        {
          update(POWER, AHBP_DOWN, 0);            /* Y:139-147 */
        }

      /* H:429-435. DISCKG is a no-op on this SoC (Y:2475-2478). */

      update(CLK, SEL, 0);                       /* H:97 */
      update(CLK, DIV, DIV);                     /* H:98 */
      update(GATE, ENABLE, ENABLE);              /* H:435 */
      spin(CLOCK_SPIN);
      fence();

      if ((rd(POWER) & AHBP_DOWN) || !(rd(GATE) & ENABLE) ||
          (rd(CLK) & (SEL | DIV)) != DIV)
        {
          ret = -EIO;
          goto restore_clocks;
        }

      uint32_t old_global = rd(GLOBAL);
      uint32_t old_mode = rd(MODE);
      uint32_t old_timing = rd(TIMING);
      update(GLOBAL, RESET_N, RESET_N);          /* H:368 */
      update(GLOBAL, BYPASS, BYPASS);            /* H:370-373 */
      bool matched = false;
      ret = probe(false, false, &matched);
      if (!matched)
        {
          /* A wrong profile may time out rather than returning zero.
           * Never change profiles after the first matching ID.
           */

          int first = ret;
          ret = probe(true, first == -ETIMEDOUT, &matched);
          if (!matched && first == -ETIMEDOUT)
            {
              ret = first;
            }
        }

      if (ret == 0)
        {
          up_udelay(SETTLE_US);
          update(CLK, SEL, SEL);                 /* H:93 */
          update(CLK, DIV, DIV);                 /* H:94 */
          fence();
          if ((rd(CLK) & (SEL | DIV)) == (SEL | DIV))
            {
              return 0;
            }

          ret = -EIO;
        }

      /* Abort before gate-off (H:442-447). Restore owned fields only,
       * keep reset asserted. Never replay a stale command or read data.
       */

      update(GLOBAL, RESET_N, 0);
      wr(MODE, old_mode);
      wr(TIMING, old_timing);
      update(GLOBAL, BYPASS, old_global);
      fence();
restore_clocks:
      update(GATE, ENABLE, 0);
      update(CLK, SEL | DIV, old_clk);
      if (old_power & AHBP_DOWN)
        {
          update(POWER, AHBP_DOWN, old_power);
        }
    }

  int restore = analog(LDO, 0);
  if (restore == 0)
    {
      restore = analog(SWB | VSEL, old_ana);
    }

  spin(CLOCK_SPIN);                              /* H:450 */
  return restore < 0 ? restore : ret;
}

int bk7258_psram_init(void)
{
  irqstate_t flags = enter_critical_section();
  if (g_ready || g_busy)
    {
      int ret = g_ready ? 0 : -EBUSY;
      leave_critical_section(flags);
      return ret;
    }

  g_busy = true;
  leave_critical_section(flags);

  int ret = bringup();
  flags = enter_critical_section();
  g_ready = ret == 0;
  g_busy = false;
  leave_critical_section(flags);
  return ret;
}

bool bk7258_psram_is_ready(void)
{
  irqstate_t flags = enter_critical_section();
  bool ready = g_ready;
  leave_critical_section(flags);
  return ready;
}

/* 32 bytes is the P2 buffer contract. Use an injective word pattern and
 * its complement so each bit sees both levels. Fill the whole range
 * before any verification: immediate readback hides address folding.
 */

#define BLOCK_BYTES 32u  /* cp/middleware/soc/common/hal/psram_hal.c:167-170 and P2 contract */

int bk7258_psram_selftest(uintptr_t base, size_t bytes)
{
  if (bytes == 0 || ((base | bytes) & (BLOCK_BYTES - 1u)) != 0 ||
      base < POOL_START || base >= POOL_END || bytes > POOL_END - base)
    {
      return -EINVAL;
    }

  if (!bk7258_psram_is_ready())
    {
      return -ENODEV;
    }

  /* Fail closed if P0's cache policy changed. A CPU cache hit would
   * not qualify the physical RAM for an independent DMA master.
   */

  if (rd(CPU_CCR) & DCACHE_ON)
    {
      return -EBUSY;
    }

  uintptr_t end = base + bytes;
  for (unsigned int pass = 0; pass < 2; pass++)
    {
      uint32_t invert = pass ? UINT32_MAX : 0;
      for (uintptr_t p = base; p < end; p += sizeof(uint32_t))
        {
          wr(p, (uint32_t)p ^ invert);
        }

      fence();
      for (uintptr_t p = base; p < end; p += sizeof(uint32_t))
        {
          if (rd(p) != ((uint32_t)p ^ invert))
            {
              return -EIO;
            }
        }

      /* Revisit both sides of each internal boundary in reverse order,
       * including the outermost words, without touching adjacent slabs.
       */

      fence();
      for (uintptr_t q = end; q > base; q -= BLOCK_BYTES)
        {
          uintptr_t last = q - sizeof(uint32_t);
          uintptr_t first = q - BLOCK_BYTES;
          if (rd(last) != ((uint32_t)last ^ invert) ||
              rd(first) != ((uint32_t)first ^ invert))
            {
              return -EIO;
            }
        }
    }

  return 0;
}
